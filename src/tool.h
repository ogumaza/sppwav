// SPDX-License-Identifier: MIT

// The work of the command line: the export of a voice pack to a folder of WAV files, and the import of such a folder
// back into the pack.

#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

#include "sppwav/spp/pack.h"

namespace sppwav::tool
{

struct Options
{
    std::filesystem::path output; // --output: the output folder, or empty for the folder beside the input
    std::filesystem::path pack;   // --pack: the pack that a folder imports into, or empty for the one beside it
    std::filesystem::path lip;    // --lip: the lip-sync file of the pack, or empty to look for it
    unsigned threads = 1;         // --jobs
};

// The files of a voice pack.
struct PackFiles
{
    std::filesystem::path pack;
    std::filesystem::path index;
    std::filesystem::path settings;
};

// A pack in memory, with its index and settings.
struct Pack
{
    PackFiles files;
    std::vector<uint8_t> bytes;
    std::vector<spp::Clip> clips;
    std::vector<uint8_t> settings_file; // the bytes of the settings file
    spp::Settings settings;
};

// Reads the pack at `path`, with the index (.bin) and the settings (.dpb) beside it: the files with the pack's name, in
// any case of ASCII letters. New Love Plus+ names its index Siren14voice.bin beside Siren14Voice.spp. Throws
// std::runtime_error when the index or the settings are missing, when `path` is another file of a pack or a WAV file
// by its extension, when a file can't be read or isn't valid, and when the pack isn't of the mode that sppwav supports.
// The message doesn't name the pack.
Pack ReadPack(const std::filesystem::path& path);

// The folder that ExportPack writes the clips of `pack` to: --output, or `<pack name>_sppwav` beside the pack.
std::filesystem::path ExportFolder(const std::filesystem::path& pack, const Options& options);

// Writes each clip of `pack` as a WAV file named by its number: 16-bit mono at 32 kHz, the decode of the clip. The
// numbers have the digits of the highest number. Prints "<pack>: <count> clips -> <folder>" first and "done: ..." last.
// The macOS app reads the output folder from the first line, and its summary from the last. Returns 0, or 1 when a clip
// failed. Throws std::runtime_error when ReadPack does, and when the output folder can't be made.
int ExportPack(const std::filesystem::path& pack, const Options& options);

// Imports the WAV files of `folder` named by clip number into the pack. Writes the pack, its index and its settings
// into the output folder under the names of the files read, and the pack's lip-sync file too when it found one. A WAV
// file equal to the decode of its clip keeps the clip's bytes. Another WAV file is coded, and its new length is written
// to the lip-sync file. Every other clip stays as it is. Prints "<folder>: reading <count> WAV files for <pack>" first.
// Once the files are written, it prints "<folder>: <count> clips -> <output folder>" and "done: ...", the two lines of
// ExportPack. When a WAV file fails, it writes nothing, and the line with the output folder isn't printed. Returns 0,
// or 1 when a WAV file failed. Throws std::runtime_error, with nothing written, for what stops the import as a whole:
// - the pack isn't found, or ReadPack throws;
// - the folder can't be read, or it contains no WAV file of a clip;
// - a WAV file names a clip that the pack doesn't have, or two WAV files name one clip;
// - the lip-sync file of --lip can't be read or isn't of the pack, or two lip-sync files of the pack are found;
// - a clip changes length and the pack has no lip-sync file;
// - the output folder contains a file that the import reads;
// - the new pack doesn't fit the offsets of its index.
// It also throws when the output folder can't be made or a file can't be written.
int ImportFolder(const std::filesystem::path& folder, const Options& options);

} // namespace sppwav::tool
