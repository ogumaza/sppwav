// SPDX-License-Identifier: MIT

// sppwav: export the clips of a voice pack (.spp) to WAV files, and import WAV files back into the pack.
//
//     sppwav [options] <pack.spp | folder | clips.tsv> [...]
//
// A pack exports to a folder beside it. A folder of WAV files imports into a copy of its pack, beside the folder. A
// list of clips (clips.tsv) imports its text into a copy of New Love Plus+'s scripts, beside the list. On Windows,
// packs and folders can be dropped on the executable. On macOS, they can be dropped on Sppwav.app.

#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "xsflib/cli/tool.h"
#include "xsflib/files.h"
#include "xsflib/rip/tool.h"

#include "tool.h"

namespace
{

namespace fs = std::filesystem;

using xsflib::cli::detail::kMaxJobs;
using xsflib::cli::detail::OptionValue;

// The name, the version and the words of a message that xsflib's ParseArguments prints.
struct Tool
{
    std::string name = "sppwav";
    std::string version = SPPWAV_VERSION;
    std::string requires_a_value = "requires a value";
};

void PrintUsage(std::FILE* out)
{
    std::fputs(
        "usage: sppwav [options] <pack.spp | folder | clips.tsv> [...]\n"
        "\n"
        "sppwav: export the clips of a DS or 3DS voice pack (.spp) to WAV files, and\n"
        "import WAV files back into the pack.\n"
        "\n"
        "A pack exports each clip to a WAV file named by its number, in the folder\n"
        "<pack>_sppwav beside the pack. The index (.vtb) of a DS pack, or the index\n"
        "(.bin) and the settings (.dpb) of a 3DS pack, must be beside it, with its\n"
        "name.\n"
        "\n"
        "A folder imports its WAV files into a copy of the pack that it was exported\n"
        "from, and writes the new pack and its index to the folder <folder>_pack beside\n"
        "it. For a 3DS pack, it writes the settings too, and the lip-sync file when it\n"
        "finds one. Each WAV file replaces the clip of its number. The pack's other\n"
        "clips stay as they are. A WAV file must be 16-bit mono at 32728 Hz. A WAV file\n"
        "that is unchanged since the export keeps the clip's bytes.\n"
        "\n"
        "clips.tsv, with --scripts, imports the text of its rows into a copy of New Love\n"
        "Plus+'s scripts, and writes the scripts with a changed line to the folder\n"
        "<list>_scripts beside it. A row sets the text of its line. The clip column\n"
        "can't be changed.\n"
        "\n"
        "options:\n"
        "  -o, --output DIR  write to DIR (one input only)\n"
        "  --pack FILE       import into a copy of the pack FILE, not of the one that\n"
        "                    the folder's name gives\n"
        "  --lip FILE        the lip-sync file (.lip) of a 3DS pack, for an import that\n"
        "                    changes a clip's length (default: the one beside the pack\n"
        "                    or in SystemData/Lipsync of the game's files)\n"
        "  --scripts DIR     New Love Plus+'s scripts (.dbin2) in DIR and the folders\n"
        "                    below it. With a 3DS pack, export clips.tsv, a list of\n"
        "                    the lines that play each clip. With clips.tsv, import\n"
        "                    its text into a copy of the scripts\n"
        "  --jobs N          use N threads, from 1 to 1024 (default: all)\n"
        "  --version         show the version\n"
        "  -h, --help        show this help\n",
        out);
}

// Applies the command-line option `a` to `options`. Returns -1 if `a` isn't an option of sppwav, 0 once `a` is applied,
// or 2 after an error is printed. ParseArguments reports the missing value of an option that takes a path. ParseJobs
// reports a missing count of threads.
int TakeOption(const std::string& a, OptionValue& value, sppwav::tool::Options& options)
{
    if (a == "-o" || a == "--output")
    {
        options.output = xsflib::PathFromUtf8(value());
        return 0;
    }

    if (a == "--pack")
    {
        options.pack = xsflib::PathFromUtf8(value());
        return 0;
    }

    if (a == "--lip")
    {
        options.lip = xsflib::PathFromUtf8(value());
        return 0;
    }

    if (a == "--scripts")
    {
        options.scripts = xsflib::PathFromUtf8(value());
        return 0;
    }

    if (a == "--jobs")
    {
        return xsflib::cli::detail::ParseJobs(value(), options.threads);
    }

    return -1;
}

// Whether the export of a pack among `paths` would write into the folder of another input, such as the folder of WAV
// files that the same run imports. Prints the error.
bool ExportsOverAnInput(const std::vector<fs::path>& paths, const sppwav::tool::Options& options)
{
    for (const fs::path& pack : paths)
    {
        std::error_code error;
        if (!fs::is_regular_file(pack, error) || sppwav::tool::IsList(pack))
        {
            continue;
        }

        const fs::path folder = sppwav::tool::ExportFolder(pack, options);
        for (const fs::path& other : paths)
        {
            if (other != pack && fs::equivalent(folder, other, error))
            {
                std::fprintf(stderr, "error: %s exports into %s, another input. Export and import in separate runs.\n",
                             xsflib::Utf8(pack.filename()).c_str(), xsflib::Utf8(other.filename()).c_str());
                return true;
            }
        }
    }

    return false;
}

// Exports the pack at `path`, or imports the folder or the list there. Returns the exit code.
int RunInput(const fs::path& path, const sppwav::tool::Options& options)
{
    std::error_code error;
    if (fs::is_directory(path, error))
    {
        return sppwav::tool::ImportFolder(path, options);
    }

    if (fs::is_regular_file(path, error) && sppwav::tool::IsList(path))
    {
        return sppwav::tool::ImportList(path, options);
    }

    if (fs::is_regular_file(path, error))
    {
        return sppwav::tool::ExportPack(path, options);
    }

    throw std::runtime_error("no such file or folder");
}

int Run(int argc, char** argv)
{
    sppwav::tool::Options options;
    options.threads = std::clamp(std::thread::hardware_concurrency(), 1u, kMaxJobs);
    std::vector<std::string> inputs;
    const auto option = [&options](const std::string& a, OptionValue& value)
    {
        return TakeOption(a, value, options);
    };
    if (const int parsed = xsflib::cli::detail::ParseArguments(Tool{}, argc, argv, PrintUsage, option, inputs))
    {
        return parsed < 0 ? 0 : parsed;
    }

    if (!options.output.empty() && inputs.size() > 1)
    {
        std::fprintf(stderr, "error: --output names one output folder. Give one input with it.\n");
        return 2;
    }

    std::vector<fs::path> paths;
    for (const std::string& input : inputs)
    {
        paths.push_back(xsflib::rip::InputPath(input));
        if (sppwav::tool::IsList(paths.back()))
        {
            options.lists.push_back(paths.back());
        }
    }

    if (ExportsOverAnInput(paths, options))
    {
        return 2;
    }

    // Each input in turn, its messages after a blank line: the macOS app splits the reports of the inputs there. A
    // failed input doesn't stop the rest.
    int result = 0;
    for (std::size_t i = 0; i < paths.size(); ++i)
    {
        if (i > 0)
        {
            std::printf("\n");
        }

        try
        {
            result = std::max(result, RunInput(paths[i], options));
        }
        catch (const std::exception& e)
        {
            std::fflush(stdout);
            std::fprintf(stderr, "error: %s: %s\n", xsflib::Utf8(paths[i].filename()).c_str(), e.what());
            result = std::max(result, 1);
        }

        std::fflush(stdout);
    }

    return result;
}

} // namespace

int main(int argc, char** argv)
{
    const xsflib::cli::ToolConsole console = {.line_buffered = true};
    return xsflib::cli::RunTool([&] { return Run(argc, argv); }, console);
}
