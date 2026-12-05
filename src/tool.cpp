// SPDX-License-Identifier: MIT

#include "tool.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "xsflib/ascii.h"
#include "xsflib/binary.h"
#include "xsflib/cli/parallel.h"
#include "xsflib/elapsed.h"
#include "xsflib/files.h"
#include "xsflib/text.h"
#include "xsflib/wav.h"

#include "sppwav/script/clip_list.h"
#include "sppwav/script/file.h"
#include "sppwav/script/lines.h"
#include "sppwav/spp/lip_sync.h"
#include "sppwav/spp/pack.h"

namespace sppwav::tool
{

namespace
{

namespace fs = std::filesystem;

using Clock = std::chrono::steady_clock;

// The folder of an export is the pack's name with this after it, beside the pack.
constexpr std::string_view kExportSuffix = "_sppwav";

// The folder of an import's output is the input folder's name with this after it, beside the input folder.
constexpr std::string_view kImportSuffix = "_pack";

// The list of clips in the folder of an export with --scripts.
constexpr const char* kClipListName = "clips.tsv";

// The folder of the scripts that a list imports into is the list's name with this after it, beside the list.
constexpr std::string_view kListSuffix = "_scripts";

std::string Name(const fs::path& path)
{
    return xsflib::Utf8(path.filename());
}

// The extension of `path` with its ASCII letters in lower case, such as ".wav".
std::string Extension(const fs::path& path)
{
    return xsflib::AsciiLower(xsflib::Utf8(path.extension()));
}

// The folder that contains `path`: the current folder for a name alone.
fs::path FolderOf(const fs::path& path)
{
    return path.parent_path().empty() ? fs::path(".") : path.parent_path();
}

std::vector<uint8_t> ReadWhole(const fs::path& path)
{
    std::vector<uint8_t> bytes;
    if (!xsflib::ReadFile(path, bytes))
    {
        throw std::runtime_error("can't read " + xsflib::Utf8(path));
    }

    return bytes;
}

void Write(const fs::path& path, std::span<const uint8_t> bytes)
{
    if (const std::optional<std::string> error = xsflib::WriteFile(path, bytes))
    {
        throw std::runtime_error(*error);
    }
}

void MakeFolder(const fs::path& folder)
{
    std::error_code error;
    fs::create_directories(folder, error);
    if (error || !fs::is_directory(folder, error))
    {
        throw std::runtime_error("can't make the folder " + xsflib::Utf8(folder));
    }
}

// The files of `folder` whose extension is `extension` in any case of ASCII letters, in the order of their paths. With
// fs::recursive_directory_iterator as `Iterator`, the files of the folders below it too. Sets `error` when a folder
// can't be read.
template <typename Iterator = fs::directory_iterator>
std::vector<fs::path> FilesWithExtension(const fs::path& folder, std::string_view extension, std::error_code& error)
{
    std::vector<fs::path> files;
    for (Iterator entry(folder, error); !error && entry != Iterator(); entry.increment(error))
    {
        std::error_code no_file;
        if (entry->is_regular_file(no_file) && Extension(entry->path()) == extension)
        {
            files.push_back(entry->path());
        }
    }

    std::sort(files.begin(), files.end());

    return files;
}

// The file in `folder` with the name `stem` + `extension`, in any case of ASCII letters. On a case-sensitive file
// system, a file with the exact name comes first.
std::optional<fs::path> FindBeside(const fs::path& folder, const std::string& stem, const std::string& extension)
{
    std::error_code error;
    std::vector<fs::path> found = FilesWithExtension(folder, extension, error);
    const std::string wanted = xsflib::AsciiLower(stem);
    std::erase_if(found,
                  [&wanted](const fs::path& file) { return xsflib::AsciiLower(xsflib::Utf8(file.stem())) != wanted; });

    const auto exact = std::find(found.begin(), found.end(), folder / xsflib::PathFromUtf8(stem + extension));
    if (exact != found.end())
    {
        return *exact;
    }

    return found.empty() ? std::nullopt : std::optional<fs::path>(found.front());
}

std::string ClipFileName(std::size_t clip, std::size_t count)
{
    return spp::ClipName(clip, count) + ".wav";
}

// The output folder of `input`: --output, or the folder `name` beside the input.
fs::path OutputFolder(const fs::path& input, const std::string& name, const Options& options)
{
    return options.output.empty() ? input.parent_path() / xsflib::PathFromUtf8(name) : options.output;
}

// The errors of the clips or the files of one input, from any thread. Add prints the first kPrintedErrors and only
// counts the rest. Every file of a folder in a format that sppwav doesn't read has an error, and a pack can have tens
// of thousands of clips.
class Errors
{
public:
    explicit Errors(const fs::path& input) : input_(Name(input))
    {
    }

    // Records the error `message` of `item`, a clip or a file of the input.
    void Add(const std::string& item, const std::string& message)
    {
        Add(item + ": " + message);
    }

    // Records the error `message` of the input. The message names what failed.
    void Add(const std::string& message)
    {
        const std::lock_guard lock(mutex_);
        if (count_++ < kPrintedErrors)
        {
            std::fprintf(stderr, "error: %s: %s\n", input_.c_str(), message.c_str());
        }
    }

    // Prints the count of the errors that Add didn't print, once every thread has finished. Returns the count of all
    // the errors.
    std::size_t Finish()
    {
        const std::lock_guard lock(mutex_);
        if (count_ > kPrintedErrors)
        {
            std::fprintf(stderr, "error: %s: errors not shown: %zu\n", input_.c_str(), count_ - kPrintedErrors);
        }

        return count_;
    }

private:
    static constexpr std::size_t kPrintedErrors = 20;

    std::string input_;
    std::mutex mutex_;
    std::size_t count_ = 0;
};

// The files beside `pack` with the pack's name, in any case of ASCII letters: the index of a DS pack (.vtb), or the
// index (.bin) and the settings (.dpb) of a 3DS pack. A .vtb with only one of the two files of a 3DS pack is the index
// of a DS pack. Throws std::runtime_error when the files of neither form are there, when those of both are, and when
// the extension of `pack` is that of another file of a pack or of a WAV file.
PackFiles FindPackFiles(const fs::path& pack)
{
    static constexpr std::pair<std::string_view, std::string_view> kOtherFiles[] = {
        {".bin", "index"}, {".vtb", "index"}, {".dpb", "settings file"}, {".lip", "lip-sync file"}};
    const std::string extension = Extension(pack);
    for (const auto& [other, what] : kOtherFiles)
    {
        if (extension == other)
        {
            throw std::runtime_error("this is the " + std::string(what) + " of a pack. Give the pack itself (.spp).");
        }
    }

    if (extension == ".wav")
    {
        throw std::runtime_error("this is a WAV file. Give the folder of WAV files to import them.");
    }

    const fs::path folder = FolderOf(pack);
    const std::string stem = xsflib::Utf8(pack.stem());
    const std::optional<fs::path> ds_index = FindBeside(folder, stem, ".vtb");
    const std::optional<fs::path> index = FindBeside(folder, stem, ".bin");
    const std::optional<fs::path> settings = FindBeside(folder, stem, ".dpb");
    if (ds_index && index && settings)
    {
        throw std::runtime_error(Name(*ds_index) + ", the index of a DS pack, and " + Name(*index) +
                                 ", the index of a 3DS pack, are both beside the pack. Keep only the pack's index.");
    }

    if (ds_index)
    {
        return {.pack = pack, .index = *ds_index};
    }

    if (!index || !settings)
    {
        throw std::runtime_error("the pack's " + std::string(!index ? "index (" + stem + ".bin)" : "") +
                                 (!index && !settings ? " and " : "") +
                                 (!settings ? "settings (" + stem + ".dpb)" : "") +
                                 (!index && !settings ? ", or the index of a DS pack (" + stem + ".vtb)," : "") +
                                 " must be beside it, with its name.");
    }

    return {.pack = pack, .index = *index, .settings = *settings};
}

} // namespace

Pack ReadPack(const fs::path& path)
{
    Pack pack;
    pack.files = FindPackFiles(path);
    pack.bytes = ReadWhole(pack.files.pack);
    pack.form = spp::kDsForm;
    if (pack.files.settings)
    {
        pack.settings_file = ReadWhole(*pack.files.settings);
        pack.form = spp::FormOf(spp::ReadSettings(pack.settings_file));
    }

    pack.index = spp::ReadIndex(ReadWhole(pack.files.index), pack.bytes.size(), pack.form);

    return pack;
}

std::map<std::string, fs::path> FindScripts(const fs::path& folder)
{
    std::map<std::string, fs::path> scripts;
    std::error_code error;
    for (const fs::path& file : FilesWithExtension<fs::recursive_directory_iterator>(folder, ".dbin2", error))
    {
        if (Name(file).starts_with('.'))
        {
            continue;
        }

        std::string path;
        for (const fs::path& part : file.lexically_relative(folder))
        {
            path += (path.empty() ? "" : "/") + xsflib::Utf8(part);
        }

        scripts.emplace(std::move(path), file);
    }

    if (error)
    {
        throw std::runtime_error("can't read the folder " + xsflib::Utf8(folder));
    }

    if (scripts.empty())
    {
        throw std::runtime_error("no script (.dbin2) in " + xsflib::Utf8(folder));
    }

    return scripts;
}

bool IsList(const fs::path& path)
{
    return Extension(path) == ".tsv";
}

fs::path ExportFolder(const fs::path& pack, const Options& options)
{
    return OutputFolder(pack, xsflib::Utf8(pack.stem()) + std::string(kExportSuffix), options);
}

namespace
{

// The scripts of --scripts for the export of `pack`, or none without it. Throws std::runtime_error for a DS pack, and
// when FindScripts does.
std::map<std::string, fs::path> ScriptsOf(const Pack& pack, const Options& options)
{
    if (options.scripts.empty())
    {
        return {};
    }

    if (!pack.files.settings)
    {
        throw std::runtime_error("--scripts reads the scripts of New Love Plus+. This is a DS pack.");
    }

    return FindScripts(options.scripts);
}

// Reads `scripts` and writes the list of the clips of `pack` into `folder`, as part of the export of `path`. Removes
// the list of an earlier export first, and writes none when a script can't be read: a clip without a line in the list
// is one that no line plays. Reports each script that fails, and a list that can't be written, as an error of `path`
// (Errors). Returns whether the list was written.
bool WriteClipList(const fs::path& path, const Pack& pack, const std::map<std::string, fs::path>& scripts,
                   const fs::path& folder)
{
    const fs::path file = folder / kClipListName;
    std::error_code error;
    if (fs::remove(file, error); error)
    {
        std::fprintf(stderr, "error: %s: can't write %s\n", Name(path).c_str(), xsflib::Utf8(file).c_str());
        return false;
    }

    Errors errors(path);
    std::vector<script::Script> read;
    for (const auto& [name, script_file] : scripts)
    {
        try
        {
            read.push_back({.path = name, .lines = script::ReadLines(ReadWhole(script_file))});
        }
        catch (const std::runtime_error& e)
        {
            errors.Add(name, e.what());
        }
    }

    if (errors.Finish() > 0)
    {
        std::fprintf(stderr, "error: %s: %s not written\n", Name(path).c_str(), kClipListName);
        return false;
    }

    const std::size_t count = pack.index.clips.size();
    const script::ClipList list = script::ListClips(read, count);
    if (const std::optional<std::string> message =
            xsflib::WriteFile(file, std::vector<uint8_t>(list.text.begin(), list.text.end())))
    {
        std::fprintf(stderr, "error: %s: %s\n", Name(path).c_str(), message->c_str());
        return false;
    }

    std::printf("%s: %zu of %zu clips have a line in %zu script%s\n", kClipListName, list.clips_with_line, count,
                read.size(), read.size() == 1 ? "" : "s");

    return true;
}

} // namespace

int ExportPack(const fs::path& path, const Options& options)
{
    const Clock::time_point start = Clock::now();
    const Pack pack = ReadPack(path);
    const std::vector<spp::Clip>& clips = pack.index.clips;
    const std::map<std::string, fs::path> scripts = ScriptsOf(pack, options);
    const fs::path folder = ExportFolder(path, options);
    MakeFolder(folder);
    std::printf("%s: %zu clips -> %s\n", Name(path).c_str(), clips.size(), xsflib::Utf8(folder).c_str());
    std::fflush(stdout);

    Errors errors(path);
    const auto export_clip = [&](std::size_t clip)
    {
        try
        {
            const std::vector<int16_t> samples = spp::DecodeClip(spp::ClipBytes(pack.bytes, clips[clip]), pack.form);
            Write(folder / ClipFileName(clip, clips.size()), xsflib::WavFile(samples, 1, pack.form.wav_rate));
        }
        catch (const std::exception& e)
        {
            errors.Add("clip " + std::to_string(clip), e.what());
        }
    };
    xsflib::cli::RunParallel(clips.size(), options.threads, export_clip);

    const std::size_t failed = errors.Finish();
    const bool listed = scripts.empty() || WriteClipList(path, pack, scripts, folder);
    std::printf("done: %zu exported, %zu failed, %.1f s\n", clips.size() - failed, failed, xsflib::SecondsSince(start));

    return failed > 0 || !listed ? 1 : 0;
}

namespace
{

// The pack that `folder` imports into: --pack, or the pack beside the folder named by the folder's name less
// kExportSuffix. Throws std::runtime_error when the folder's name doesn't end with kExportSuffix, and when the pack
// isn't there.
fs::path PackOfFolder(const fs::path& folder, const Options& options)
{
    if (!options.pack.empty())
    {
        const fs::path pack = fs::absolute(options.pack).lexically_normal();
        std::error_code error;
        if (!fs::is_regular_file(pack, error))
        {
            throw std::runtime_error("can't find the pack " + xsflib::Utf8(pack));
        }

        return pack;
    }

    const std::string name = Name(folder);
    if (name.size() <= kExportSuffix.size() || !name.ends_with(kExportSuffix))
    {
        throw std::runtime_error("can't tell which pack this folder is for. Name the pack with --pack.");
    }

    const std::string stem = name.substr(0, name.size() - kExportSuffix.size());
    const std::optional<fs::path> pack = FindBeside(FolderOf(folder), stem, ".spp");
    if (!pack)
    {
        throw std::runtime_error("can't find the pack " + stem + ".spp beside this folder. Name the pack with --pack.");
    }

    return *pack;
}

// The WAV files of `folder` whose names are a clip number, by number. Prints a note for a .wav file with another name.
// A file whose name starts with a dot gets no note: on a drive without extended attributes, macOS keeps a file such as
// ._00012.wav beside each file. Throws std::runtime_error when the folder can't be read, for a number that the pack
// doesn't have, and for two files of one clip.
std::map<std::size_t, fs::path> ClipFiles(const fs::path& folder, std::size_t count)
{
    std::error_code error;
    const std::vector<fs::path> paths = FilesWithExtension(folder, ".wav", error);
    if (error)
    {
        throw std::runtime_error("can't read the folder " + xsflib::Utf8(folder));
    }

    std::map<std::size_t, fs::path> files;
    for (const fs::path& path : paths)
    {
        // A clip number is decimal digits alone. A number too large for ParseInteger names no clip.
        const std::string stem = xsflib::Utf8(path.stem());
        xsflib::IntegerError why = xsflib::IntegerError::kNotNumber;
        const std::optional<int64_t> number = xsflib::ParseInteger(stem, {.base = 10, .minus = false}, &why);
        if (!number && why == xsflib::IntegerError::kNotNumber)
        {
            if (!stem.starts_with('.'))
            {
                std::printf("note: skipped %s: the name isn't a clip number\n", Name(path).c_str());
            }

            continue;
        }

        if (!number || static_cast<uint64_t>(*number) >= count)
        {
            throw std::runtime_error(
                Name(path) + ": the pack has no clip " + (number ? std::to_string(*number) : stem) +
                (count > 0 ? ". Its clips are 0 to " + std::to_string(count - 1) + "." : ". It has no clips."));
        }

        const auto [at, added] = files.emplace(static_cast<std::size_t>(*number), path);
        if (!added)
        {
            throw std::runtime_error(Name(at->second) + " and " + Name(path) + " are both clip " +
                                     std::to_string(*number) + ".");
        }
    }

    return files;
}

// The samples of a WAV file for a clip of `form`. Throws std::runtime_error for any format but 16-bit mono at the rate
// of the form.
std::vector<int16_t> ClipSamples(const fs::path& path, const spp::Form& form)
{
    xsflib::WavContents wav;
    try
    {
        wav = xsflib::ReadWav(ReadWhole(path));
    }
    catch (const xsflib::FormatError& e)
    {
        throw std::runtime_error(std::string("not a WAV file sppwav can read: ") + e.what());
    }

    std::vector<std::string> problems;
    if (wav.floating || wav.bits != 16)
    {
        problems.push_back(std::to_string(wav.bits) + (wav.floating ? "-bit float" : "-bit"));
    }

    if (wav.channels.size() != 1)
    {
        problems.push_back(std::to_string(wav.channels.size()) + " channels");
    }

    if (wav.rate != form.wav_rate)
    {
        problems.push_back(std::to_string(wav.rate) + " Hz");
    }

    if (!problems.empty())
    {
        std::string list = problems.front();
        for (std::size_t i = 1; i < problems.size(); ++i)
        {
            list += (i + 1 == problems.size() ? " and " : ", ") + problems[i];
        }

        const std::string rate = std::to_string(form.wav_rate) + " Hz";
        std::string message = "the file is " + list + ". sppwav reads only 16-bit mono WAV files at " + rate + ".";
        // The advice for a file that sppwav 0.1.0 exported, where the rate is all that is wrong with the file. The step
        // that keeps the edits of a file comes first: a new export replaces the file.
        if (problems.size() == 1 && form.old_wav_rate != 0 && wav.rate == form.old_wav_rate)
        {
            message += " If sppwav 0.1.0 exported the file, set its sample rate to " + rate +
                       " without resampling, or export the pack again. An export writes over the WAV files in its "
                       "folder. Resample a new recording to " +
                       rate + ".";
        }

        throw std::runtime_error(message);
    }

    return std::move(wav.channels.front());
}

// A lip-sync file with the clip count of the pack.
struct LipSync
{
    fs::path path;
    std::vector<uint8_t> bytes;
};

// The lip-sync files of a pack of `count` clips: the .lip files whose clip count is `count`, beside the pack and in the
// folder where New Love Plus+ keeps its file (SystemData/Lipsync of the RomFS, with the pack in Plus/Sound).
std::vector<LipSync> FindLipSync(const fs::path& pack, std::size_t count)
{
    // The two places are one folder when the pack is itself in SystemData/Lipsync. Each file counts once.
    const fs::path folder = FolderOf(pack);
    const fs::path game_folder = folder / ".." / ".." / "SystemData" / "Lipsync";
    std::error_code no_game_folder;
    std::vector<fs::path> places = {folder};
    if (!fs::equivalent(folder, game_folder, no_game_folder))
    {
        places.push_back(game_folder);
    }

    std::vector<LipSync> found;
    for (const fs::path& place : places)
    {
        std::error_code error;
        for (const fs::path& file : FilesWithExtension(place, ".lip", error))
        {
            LipSync lip = {.path = file.lexically_normal()};
            if (!xsflib::ReadFile(file, lip.bytes))
            {
                continue;
            }

            try
            {
                if (spp::LipSyncClipCount(lip.bytes) == count)
                {
                    found.push_back(std::move(lip));
                }
            }
            catch (const xsflib::FormatError&)
            {
                // Not a lip-sync file, whatever its name.
            }
        }
    }

    return found;
}

// The lip-sync file of `pack`: --lip, or the one that FindLipSync finds, or nothing when it finds none. Nothing in a
// form whose lip-sync files contain no lengths. Throws std::runtime_error when the file of --lip can't be read or
// doesn't fit the pack, and when FindLipSync finds two.
std::optional<LipSync> ReadLipSync(const Pack& pack, const Options& options)
{
    if (!pack.form.lip_sync_has_lengths)
    {
        return std::nullopt;
    }

    const std::size_t clip_count = pack.index.clips.size();
    if (options.lip.empty())
    {
        std::vector<LipSync> found = FindLipSync(pack.files.pack, clip_count);
        if (found.size() > 1)
        {
            throw std::runtime_error("more than one lip-sync file fits the pack: " + xsflib::Utf8(found[0].path) +
                                     " and " + xsflib::Utf8(found[1].path) + ". Choose one with --lip.");
        }

        return found.empty() ? std::nullopt : std::optional<LipSync>(std::move(found.front()));
    }

    LipSync lip = {.path = options.lip, .bytes = ReadWhole(options.lip)};
    std::size_t count = 0;
    try
    {
        count = spp::LipSyncClipCount(lip.bytes);
    }
    catch (const xsflib::FormatError& e)
    {
        throw std::runtime_error(Name(lip.path) + ": " + e.what());
    }

    if (count != clip_count)
    {
        throw std::runtime_error(Name(lip.path) + ": it has " + std::to_string(count) + " clips, and the pack " +
                                 std::to_string(clip_count));
    }

    return lip;
}

// Throws std::runtime_error when `output` is the folder of one of `inputs`: the import would write over it.
void CheckOutputSparesInputs(const fs::path& output, std::span<const fs::path> inputs)
{
    for (const fs::path& input : inputs)
    {
        std::error_code error;
        if (fs::equivalent(output, FolderOf(input), error))
        {
            throw std::runtime_error("the output folder " + xsflib::Utf8(output) + " contains " + Name(input) +
                                     ", a file that the import reads. Choose another folder.");
        }
    }
}

// What an import reads before it codes a clip.
struct ImportInputs
{
    Pack pack;
    std::vector<std::pair<std::size_t, fs::path>> files; // the WAV files with their clip numbers, by number
    std::optional<LipSync> lip;                          // the lip-sync file, if the pack has one
    fs::path output;                                     // the output folder
};

// Reads the inputs of the import of `folder`. Throws std::runtime_error for everything that stops an import before its
// clips are coded: a pack that isn't there or can't be read, a folder with no WAV file of a clip, a lip-sync file that
// doesn't fit the pack, and an output folder that contains an input.
ImportInputs ReadImportInputs(const fs::path& folder, const Options& options)
{
    ImportInputs inputs;
    const fs::path pack = PackOfFolder(folder, options);
    try
    {
        inputs.pack = ReadPack(pack);
    }
    catch (const std::runtime_error& e)
    {
        throw std::runtime_error(Name(pack) + ": " + e.what());
    }

    const std::size_t clip_count = inputs.pack.index.clips.size();
    const std::map<std::size_t, fs::path> files = ClipFiles(folder, clip_count);
    if (files.empty())
    {
        throw std::runtime_error("no WAV file here has a clip number as its name, such as " +
                                 ClipFileName(0, clip_count));
    }

    inputs.files.assign(files.begin(), files.end());
    inputs.lip = ReadLipSync(inputs.pack, options);
    inputs.output = OutputFolder(folder, Name(folder) + std::string(kImportSuffix), options);

    // The index and the settings are in the folder of the pack.
    std::vector<fs::path> read = {inputs.pack.files.pack};
    if (inputs.lip)
    {
        read.push_back(inputs.lip->path);
    }

    CheckOutputSparesInputs(inputs.output, read);

    return inputs;
}

// The clips of an import, in the order of the WAV files, and the count of the files that failed.
struct ImportedClips
{
    std::vector<spp::ImportedClip> clips;
    std::size_t failed = 0;
};

// Imports the WAV files of `inputs` as clips, on `threads` threads. A clip that keeps its bytes is returned with no
// bytes: the pack already contains them. Reports the error of each file that fails as an error of `folder` (Errors).
ImportedClips ImportClips(const ImportInputs& inputs, const fs::path& folder, unsigned threads)
{
    ImportedClips imported = {.clips = std::vector<spp::ImportedClip>(inputs.files.size())};
    Errors errors(folder);
    const auto import_clip = [&](std::size_t job)
    {
        const auto& [clip, file] = inputs.files[job];
        try
        {
            const std::span<const uint8_t> bytes = spp::ClipBytes(inputs.pack.bytes, inputs.pack.index.clips[clip]);
            const std::vector<int16_t> samples = ClipSamples(file, inputs.pack.form);
            imported.clips[job] = spp::ImportClip(bytes, samples, inputs.pack.form);
            if (imported.clips[job].kept)
            {
                imported.clips[job].bytes = {};
            }
        }
        catch (const std::exception& e)
        {
            errors.Add(Name(file), e.what());
        }
    };
    xsflib::cli::RunParallel(inputs.files.size(), threads, import_clip);

    imported.failed = errors.Finish();

    return imported;
}

// The new pack: every clip in the index's order, one after another, with the clips of `replaced` in place of those in
// the old pack.
struct NewPack
{
    std::vector<uint8_t> bytes;
    std::vector<spp::Clip> clips;
};

NewPack LayOut(const Pack& pack, const std::vector<const std::vector<uint8_t>*>& replaced)
{
    const std::vector<spp::Clip>& clips = pack.index.clips;
    std::vector<uint32_t> lengths(clips.size());
    for (std::size_t clip = 0; clip < clips.size(); ++clip)
    {
        lengths[clip] = replaced[clip] ? static_cast<uint32_t>(replaced[clip]->size()) : clips[clip].length;
    }

    NewPack layout = {.clips = spp::LayOutClips(lengths, pack.form)};
    layout.bytes.reserve(layout.clips.empty() ? 0
                                              : layout.clips.back().offset + std::size_t{layout.clips.back().length});
    for (std::size_t clip = 0; clip < clips.size(); ++clip)
    {
        const std::span<const uint8_t> bytes =
            replaced[clip] ? std::span<const uint8_t>(*replaced[clip]) : spp::ClipBytes(pack.bytes, clips[clip]);
        layout.bytes.insert(layout.bytes.end(), bytes.begin(), bytes.end());
    }

    return layout;
}

// Writes the pack of `inputs` with the clips of `imported` into the output folder, with its index and the settings and
// the lip-sync file that it has. Sets the length of each clip that was coded again in the lip-sync file. Returns the
// count of those clips. Throws std::runtime_error, before anything is written, when a clip changed length and the pack
// has no lip-sync file in a form whose lip-sync file contains the lengths.
std::size_t WriteNewPack(ImportInputs& inputs, const std::vector<spp::ImportedClip>& imported)
{
    const Pack& pack = inputs.pack;
    const std::vector<spp::Clip>& clips = pack.index.clips;
    std::size_t encoded = 0;
    bool lengths_changed = false;
    std::vector<const std::vector<uint8_t>*> replaced(clips.size(), nullptr);
    for (std::size_t job = 0; job < imported.size(); ++job)
    {
        if (!imported[job].kept)
        {
            const std::size_t clip = inputs.files[job].first;
            replaced[clip] = &imported[job].bytes;
            lengths_changed = lengths_changed || imported[job].bytes.size() != clips[clip].length;
            ++encoded;
        }
    }

    if (lengths_changed && pack.form.lip_sync_has_lengths && !inputs.lip)
    {
        throw std::runtime_error(
            "clips changed length, and no lip-sync file (.lip) of the pack is beside it or in "
            "SystemData/Lipsync. Name it with --lip.");
    }

    const NewPack layout = LayOut(pack, replaced);
    const spp::Index index = {.clips = layout.clips, .trailing_pairs = pack.index.trailing_pairs};
    for (std::size_t clip = 0; clip < clips.size(); ++clip)
    {
        if (inputs.lip && replaced[clip])
        {
            spp::SetLipSyncLength(inputs.lip->bytes, clip, spp::LipSyncLengthOf(layout.clips[clip].length));
        }
    }

    MakeFolder(inputs.output);
    Write(inputs.output / pack.files.pack.filename(), layout.bytes);
    Write(inputs.output / pack.files.index.filename(), spp::WriteIndex(index, layout.bytes.size(), pack.form));
    if (pack.files.settings)
    {
        Write(inputs.output / pack.files.settings->filename(), pack.settings_file);
    }

    if (inputs.lip)
    {
        Write(inputs.output / inputs.lip->path.filename(), inputs.lip->bytes);
    }

    return encoded;
}

// Prints a note when `folder` contains the list of an export and the run doesn't import it: a user may expect the
// import of the folder to read it.
void NoteListBeside(const fs::path& folder, const Options& options)
{
    const fs::path list = folder / kClipListName;
    std::error_code error;
    if (!fs::is_regular_file(list, error))
    {
        return;
    }

    for (const fs::path& named : options.lists)
    {
        if (fs::equivalent(named, list, error))
        {
            return;
        }
    }

    std::printf("note: %s isn't imported with the folder. To import its text, give %s itself, with --scripts.\n",
                kClipListName, kClipListName);
}

} // namespace

int ImportFolder(const fs::path& folder, const Options& options)
{
    const Clock::time_point start = Clock::now();
    ImportInputs inputs = ReadImportInputs(folder, options);
    NoteListBeside(folder, options);
    const std::size_t count = inputs.files.size();
    std::printf("%s: reading %zu WAV file%s for %s\n", Name(folder).c_str(), count, count == 1 ? "" : "s",
                Name(inputs.pack.files.pack).c_str());
    std::fflush(stdout);

    const ImportedClips imported = ImportClips(inputs, folder, options.threads);
    if (imported.failed > 0)
    {
        std::printf("done: 0 encoded, 0 kept, %zu failed, nothing written, %.1f s\n", imported.failed,
                    xsflib::SecondsSince(start));
        return 1;
    }

    const std::size_t encoded = WriteNewPack(inputs, imported.clips);
    std::printf("%s: %zu clips -> %s\n", Name(folder).c_str(), count, xsflib::Utf8(inputs.output).c_str());
    std::printf("done: %zu encoded, %zu kept, 0 failed, %.1f s\n", encoded, count - encoded,
                xsflib::SecondsSince(start));

    return 0;
}

namespace
{

// Throws std::runtime_error when `output` is the folder `scripts` or a folder inside it.
void CheckOutputOutsideScripts(const fs::path& output, const fs::path& scripts)
{
    std::error_code error;
    const fs::path folder = fs::weakly_canonical(fs::absolute(scripts), error);
    for (fs::path at = fs::weakly_canonical(fs::absolute(output), error); !at.empty(); at = at.parent_path())
    {
        if (fs::equivalent(at, folder, error))
        {
            throw std::runtime_error("the output folder " + xsflib::Utf8(output) +
                                     " is in the folder of the scripts. A later export would read the scripts written "
                                     "there as the game's. Choose another folder.");
        }

        if (at == at.parent_path())
        {
            break;
        }
    }
}

// The scripts that `rows` name, read from the files of `found` by their paths. A script that `found` doesn't have isn't
// read: TextsOfRows reports it. Reports each script that can't be read to `errors`, and removes the rows of those
// scripts from `rows`.
std::map<std::string, script::ScriptFile> ReadNamedScripts(std::vector<script::ClipRow>& rows,
                                                           const std::map<std::string, fs::path>& found, Errors& errors)
{
    std::set<std::string> named;
    for (const script::ClipRow& row : rows)
    {
        named.insert(row.script);
    }

    std::map<std::string, script::ScriptFile> scripts;
    for (const std::string& name : named)
    {
        const auto file = found.find(name);
        if (file == found.end())
        {
            continue;
        }

        try
        {
            scripts.emplace(name, script::ReadScript(ReadWhole(file->second)));
        }
        catch (const std::runtime_error& e)
        {
            errors.Add(name, e.what());
            std::erase_if(rows, [&name](const script::ClipRow& row) { return row.script == name; });
        }
    }

    return scripts;
}

// The bytes of each script of `scripts` with the texts of `texts`, by the script's path. Reports each script that
// fails to `errors`.
std::map<std::string, std::vector<uint8_t>> ChangedScripts(
    const std::map<std::string, std::map<std::size_t, std::string>>& texts,
    const std::map<std::string, script::ScriptFile>& scripts, Errors& errors)
{
    std::map<std::string, std::vector<uint8_t>> written;
    for (const auto& [name, lines] : texts)
    {
        try
        {
            script::ScriptFile file = scripts.at(name);
            script::SetTexts(file, lines);
            written.emplace(name, script::WriteScript(file));
        }
        catch (const std::runtime_error& e)
        {
            errors.Add(name, e.what());
        }
    }

    return written;
}

// Prints a note when `output` contains scripts that aren't among `written`. They may be a copy of the game's scripts, or
// the scripts of an earlier import. Either way they stay as they are.
void NoteOtherScripts(const fs::path& output, const std::map<std::string, std::vector<uint8_t>>& written)
{
    std::map<std::string, fs::path> present;
    try
    {
        present = FindScripts(output);
    }
    catch (const std::runtime_error&)
    {
        return; // no folder yet, or no script in it
    }

    std::erase_if(present, [&written](const auto& script) { return written.contains(script.first); });
    if (!present.empty())
    {
        std::printf(
            "note: %s also has %zu script%s that this import doesn't write, such as %s. They stay as they are, with "
            "any edits of an earlier import.\n",
            xsflib::Utf8(output).c_str(), present.size(), present.size() == 1 ? "" : "s",
            present.begin()->first.c_str());
    }
}

} // namespace

int ImportList(const fs::path& list, const Options& options)
{
    const Clock::time_point start = Clock::now();
    if (options.scripts.empty())
    {
        throw std::runtime_error(
            "a list imports its text into the scripts of New Love Plus+. Name their folder with "
            "--scripts.");
    }

    const fs::path output = OutputFolder(list, xsflib::Utf8(list.stem()) + std::string(kListSuffix), options);
    CheckOutputOutsideScripts(output, options.scripts);
    const std::vector<uint8_t> bytes = ReadWhole(list);
    script::ClipRows rows =
        script::ReadClipList(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    const std::map<std::string, fs::path> found = FindScripts(options.scripts);
    std::printf("%s: reading %zu rows for the scripts in %s\n", Name(list).c_str(), rows.rows.size(),
                xsflib::Utf8(options.scripts).c_str());
    std::fflush(stdout);

    Errors errors(list);
    for (const std::string& error : rows.errors)
    {
        errors.Add(error);
    }

    const std::map<std::string, script::ScriptFile> scripts = ReadNamedScripts(rows.rows, found, errors);
    const script::ListTexts texts = script::TextsOfRows(rows.rows, scripts);
    for (const std::string& error : texts.errors)
    {
        errors.Add(error);
    }

    const std::map<std::string, std::vector<uint8_t>> written = ChangedScripts(texts.texts, scripts, errors);
    if (const std::size_t failed = errors.Finish(); failed > 0)
    {
        std::printf("done: 0 lines changed, %zu failed, nothing written, %.1f s\n", failed,
                    xsflib::SecondsSince(start));
        return 1;
    }

    std::size_t lines = 0;
    for (const auto& [name, changed] : texts.texts)
    {
        lines += changed.size();
    }

    if (written.empty())
    {
        std::printf("%s: no line differs from the scripts. Nothing written.\n", Name(list).c_str());
        std::printf("done: 0 lines changed, 0 failed, %.1f s\n", xsflib::SecondsSince(start));
        return 0;
    }

    NoteOtherScripts(output, written);
    for (const auto& [name, file] : written)
    {
        const fs::path path = output / xsflib::PathFromUtf8(name);
        MakeFolder(path.parent_path());
        Write(path, file);
    }

    std::printf("%s: %zu line%s in %zu script%s -> %s\n", Name(list).c_str(), lines, lines == 1 ? "" : "s",
                written.size(), written.size() == 1 ? "" : "s", xsflib::Utf8(output).c_str());
    std::printf("done: %zu line%s changed, 0 failed, %.1f s\n", lines, lines == 1 ? "" : "s",
                xsflib::SecondsSince(start));

    return 0;
}

} // namespace sppwav::tool
