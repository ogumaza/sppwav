// SPDX-License-Identifier: MIT

// The work of the command line: the export of a voice pack to a folder of WAV files, and the import of such a folder
// back into the pack.

#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "sppwav/spp/pack.h"

namespace sppwav::tool
{

struct Options
{
    std::filesystem::path output;  // --output: the output folder, or empty for the folder beside the input
    std::filesystem::path pack;    // --pack: the pack that a folder imports into, or empty for the one beside it
    std::filesystem::path lip;     // --lip: the lip-sync file of a 3DS pack, or empty to look for it
    std::filesystem::path scripts; // --scripts: the folder of New Love Plus+'s scripts for the list of clips, or empty
    unsigned threads = 1;          // --jobs
};

// The files of a voice pack. A pack of the DS form has no settings file.
struct PackFiles
{
    std::filesystem::path pack;
    std::filesystem::path index;
    std::optional<std::filesystem::path> settings;
};

// A pack in memory, with its form and its index.
struct Pack
{
    PackFiles files;
    std::vector<uint8_t> bytes;
    spp::Form form;
    spp::Index index;
    std::vector<uint8_t> settings_file; // the bytes of the settings file, if there is one
};

// Reads the pack at `path`, with the files beside it that have the pack's name, in any case of ASCII letters: the index
// of a DS pack (.vtb), or the index (.bin) and the settings (.dpb) of a 3DS pack. New Love Plus+ names its index
// Siren14voice.bin beside Siren14Voice.spp. A pack with a .vtb and only one of the two files of a 3DS pack is a DS
// pack. Throws std::runtime_error when the index or the settings are missing, when the files of both forms are there,
// when `path` is another file of a pack or a WAV file by its extension, when a file can't be read or isn't valid, and
// when the pack isn't of the mode that sppwav supports. The message doesn't name the pack.
Pack ReadPack(const std::filesystem::path& path);

// The script data files (.dbin2) in `folder` and in the folders below it, in any case of ASCII letters, by their paths
// below `folder`. The paths have slashes, and they are in the order of their bytes. A file whose name starts with a dot
// isn't one: on a drive without extended attributes, macOS keeps such a file beside each file. Throws
// std::runtime_error when the folder can't be read, and when it contains no script.
std::map<std::string, std::filesystem::path> FindScripts(const std::filesystem::path& folder);

// The folder that ExportPack writes the clips of `pack` to: --output, or `<pack name>_sppwav` beside the pack.
std::filesystem::path ExportFolder(const std::filesystem::path& pack, const Options& options);

// Writes each clip of `pack` as a WAV file named by its number: 16-bit mono at the rate of the pack's form, the decode
// of the clip. The numbers have the digits of the highest number. Prints "<pack>: <count> clips -> <folder>" first and
// "done: ..." last. The macOS app reads the output folder from the first line, and its summary from the last. Prints
// the errors of the first 20 clips that fail, and the count of the others. With --scripts, it then writes clips.tsv
// into the folder (script::ListClips) in place of the list of an earlier export. When a script can't be read, it
// removes that list and writes none. Returns 0, or 1 when a clip or a script failed or the list can't be written.
// Throws std::runtime_error when ReadPack does and when the output folder can't be made. It throws before anything is
// written when --scripts is given for a DS pack, and when its folder can't be read or contains no script.
int ExportPack(const std::filesystem::path& pack, const Options& options);

// Imports the WAV files of `folder` named by clip number into the pack. Writes the pack and its index into the output
// folder under the names of the files read. For a 3DS pack, it writes the settings too, and the pack's lip-sync file
// when it found one. A WAV file equal to the decode of its clip keeps the clip's bytes. Another WAV file is coded, and
// its new length is written to the index and to the lip-sync file of a 3DS pack. Every other clip stays as it is.
// Prints "<folder>: reading <count> WAV files for <pack>" first. Once the files are written, it prints "<folder>:
// <count> clips -> <output folder>" and "done: ...", the two lines of ExportPack. When a WAV file fails, it writes
// nothing, and the line with the output folder isn't printed. It prints the errors of the first 20 files that fail, and
// the count of the others. Returns 0, or 1 when a WAV file failed. Throws std::runtime_error, with nothing written, for
// what stops the import as a whole:
// - the pack isn't found, or ReadPack throws;
// - the folder can't be read, or it contains no WAV file of a clip;
// - a WAV file names a clip that the pack doesn't have, or two WAV files name one clip;
// - the lip-sync file of --lip can't be read or isn't of the 3DS pack, or two lip-sync files of it are found;
// - a clip of a 3DS pack changes length and the pack has no lip-sync file;
// - the output folder contains a file that the import reads;
// - the new pack doesn't fit the offsets of its index.
// It also throws when the output folder can't be made or a file can't be written.
int ImportFolder(const std::filesystem::path& folder, const Options& options);

} // namespace sppwav::tool
