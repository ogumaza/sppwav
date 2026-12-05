# sppwav

sppwav exports the voice clips of Nintendo DS and Nintendo 3DS voice packs (`.spp`) to WAV files, and imports WAV files
back into the pack. Two games keep their speech in such a pack, `Siren14Voice.spp`, coded in ITU-T G.722.1 Annex C:

- **Love Plus+ (Nintendo DS).** The pack is two files: the pack itself (`.spp`) and its index (`.vtb`).
- **New Love Plus+ (Nintendo 3DS).** The pack is three files: the pack itself (`.spp`), its index (`.bin`) and its
  settings (`.dpb`). The game reads the length of each clip from a lip-sync file (`.lip`).

For New Love Plus+, sppwav also lists the line of the game's scripts that plays each clip, with its text. The text of a
voiced line is the caption that the game shows with the clip. You can change that text in the list and import it into a
copy of the scripts.

Drop a pack onto `sppwav.exe` on Windows or `Sppwav.app` on macOS to export it. Drop the folder of WAV files onto it to
import them. The output is written to a folder beside each input. From a terminal:

```
sppwav [options] <pack.spp | folder | clips.tsv> [...]

  -o, --output DIR  write to DIR (one input only)
  --pack FILE       import into a copy of the pack FILE, not of the one that
                    the folder's name gives
  --lip FILE        the lip-sync file (.lip) of a 3DS pack, for an import that
                    changes a clip's length (default: the one beside the pack
                    or in SystemData/Lipsync of the game's files)
  --scripts DIR     New Love Plus+'s scripts (.dbin2) in DIR and the folders
                    below it. With a 3DS pack, export clips.tsv, a list of
                    the lines that play each clip. With clips.tsv, import
                    its text into a copy of the scripts
  --jobs N          use N threads, from 1 to 1024 (default: all)
  --version         show the version
  -h, --help        show this help
```

## Export

sppwav writes each clip to a WAV file named by its number, such as `00012.wav`, in the folder `<pack name>_sppwav`
beside the pack. The first clip is number 0, and the numbers have as many digits as the highest one. The index must be
beside the pack, with the pack's name, and so must the settings of a 3DS pack. The case of the letters doesn't matter:
New Love Plus+ names its index `Siren14voice.bin`. An export into a folder that already has WAV files writes over those
with the same names.

Each WAV file is 16-bit mono at 32,728 Hz, and contains exactly what the game's decoder makes of the clip, at full
volume. A clip of N frames becomes 640 × N samples, 19.55 ms for each frame. The files are at 32,728 Hz because both
consoles play the clips at 32,728.5 Hz. The codec's nominal rate is 32,000 Hz. The WAV files use 32 times the disk space
of the pack of Love Plus+, and about 28 times that of New Love Plus+.

### The list of clips

The packs give their clips numbers, and no names. New Love Plus+ names its clips by these numbers in its scripts, the
`.dbin2` files of `/script/bin` in the game's RomFS. Copy that folder from your game and name it with `--scripts`:

```
sppwav --scripts script/bin Siren14Voice.spp
```

The export then also writes `clips.tsv` beside the WAV files. It's UTF-8 text with tabs between the columns, a first row
of column names, and one row for each pair of a clip and a line that plays it:

- `clip`: the clip's number, with the digits of its WAV file's name.
- `script`: the script's path below the folder that `--scripts` names.
- `line`: the line's place in the script. The first line is number 0.
- `text`: the line's text as the script has it, without the speaker's name. A tab, a line break, a carriage return and
  a backslash are written as `\t`, `\n`, `\r` and `\\`.

A clip that several lines play has several rows, in the order of the scripts and the lines. A line that plays several
clips has a row for each. A clip that no line plays has one row, with the other columns empty.

The file has no byte order mark. To open it in a spreadsheet, import it as UTF-8 with tabs between the columns, no text
qualifier and every column as text. Otherwise the spreadsheet can drop the leading zeros of `clip` and change a text
that starts with a quote or `=`.

The import of a folder reads only WAV files. To change the text of a line, edit the list and import the list itself
([The text of the lines](#the-text-of-the-lines)).

## Import

A folder imports into the pack that it was exported from: the folder `Siren14Voice_sppwav` imports into
`Siren14Voice.spp` beside it. `--pack` names another pack. sppwav writes the new pack and its index into the folder
`<folder name>_pack` beside the input folder, with the names of the files it read. For a 3DS pack, it writes the
settings there too, and the lip-sync file when it finds one. It never changes the files it reads. The new folder
contains a whole pack, and sppwav can export it again.

- Each WAV file whose name is a clip number replaces that clip. Leading zeros don't matter: `12.wav` and `00012.wav`
  both name clip 12. The folder may contain only the clips that changed. The other clips stay as they are. sppwav
  prints a note for a WAV file with another name and skips it.
- A WAV file must be 16-bit mono at 32,728 Hz. sppwav refuses any other format and writes nothing. Convert a
  recording to this format in an audio editor first. The game then plays it at its pitch and speed.
- sppwav 0.1.0 exported WAV files at 32,000 Hz, and the import refuses them. To keep a file that you edited, set its
  sample rate to 32,728 Hz without resampling. For the other files, export the pack again: the export writes over the
  WAV files in its folder, the edited ones too. A new recording that you prepared at 32,000 Hz has to be resampled to
  32,728 Hz.
- A WAV file that is the same as the export of its clip keeps the clip's bytes. An unchanged export therefore imports
  to the same files, byte for byte.
- Any other WAV file is coded again. Sample 1 of the WAV file is sample 1 of the clip. The clip ends at the next whole
  frame of 640 samples, with silence after the last sample.
- The codec's transform blends each frame with the one before it. A clip's first frame has nothing before it, so the
  first 640 samples (about 20 ms) of a new recording come out faded in. To keep the attack of a recording, start the WAV
  file with 640 samples of silence.

In Love Plus+ (Nintendo DS):

- The files are `/sys/Siren14Voice.spp` and `/sys/Siren14Voice.vtb` in the game's file system.
- The game doesn't play about the last 39 ms of a clip. Of a clip of up to 1,920 samples, it plays about the first
  20 ms. The export contains the whole clip. End a WAV file with 1,280 samples of silence, and nothing of a recording
  is lost.
- A new clip has at least 2 frames. After a clip of one frame, the game can play part of another clip. sppwav refuses a
  changed WAV file of 640 samples or fewer: add silence up to 1,280 samples.
- A clip can have at most 1,640 frames, or 32.07 s. sppwav refuses a longer WAV file. A new pack must have fewer than
  268,435,456 bytes.
- When a clip's length changes, the index gets the new length. The game reads the clip's time, for the mouth too, from
  it. sppwav changes no mouth shapes.

In New Love Plus+ (Nintendo 3DS):

- The files are `/Plus/Sound/Siren14Voice.spp`, `/Plus/Sound/Siren14voice.bin`, `/Plus/Sound/Siren14Voice.dpb` and
  `/SystemData/Lipsync/lipsync_jpn.lip` in the game's RomFS. sppwav finds the lip-sync file when it is beside the pack,
  or in `SystemData/Lipsync` of a copy of the RomFS that keeps its folders.
- End a WAV file with 640 samples of silence, and the game plays nothing past the clip ([Limits](#limits)).
- The game loads a clip only while the clips that it has loaded, the new one included, have fewer than 393,216 bytes
  in all. A clip can therefore have at most 393,215 bytes: 8,548 frames, or 167.15 s. sppwav refuses a longer WAV file.
- When a clip's length changes, the lip-sync file gets the new length. The game reads the clip's time from it. The
  mouth shapes of the clip stay as they were. Such an import requires the lip-sync file: name it with `--lip` if sppwav
  doesn't find it.

## The text of the lines

Edit the `text` column of `clips.tsv` in a text editor or a spreadsheet, then import the list with the same `--scripts`
folder:

```
sppwav --scripts script/bin Siren14Voice_sppwav/clips.tsv
```

sppwav writes each script that has a changed line into the folder `<list name>_scripts` beside the list, at the same
path below it as in the `--scripts` folder. `--output` names another folder, but not the `--scripts` folder or a folder
inside it: a later export would read the scripts written there as the game's. Replace the game's files with the new
scripts, at `/script/bin` in the RomFS. sppwav never changes the files it reads.

- Only the `text` column is imported. A row whose text is the same as the script's changes nothing, so a list that
  you didn't edit imports nothing. The list may contain only the rows that changed, with the first row of column names.
- `clip`, `script` and `line` say which line a row changes, and you can't change them. A row whose line doesn't play
  its clip is refused.
- A line that plays several clips has a row for each. Change one of them, or give them all the same new text.
- Write a tab, a line break, a carriage return and a backslash as `\t`, `\n`, `\r` and `\\`, as the export does. A
  backslash before any other character is refused.
- Excel wraps a text that contains a quote in quotes and doubles the quotes inside it, and sppwav ignores that on rows
  you didn't change but imports a changed row exactly as written.
- A line's text can have at most 510 bytes in UTF-8. A Japanese character uses 3 bytes, so that's 170 characters.
  sppwav refuses a longer text. The game would show none of it.
- The game reads the lines of a script in blocks of at most 16,352 bytes. A text that grows its block past that is
  refused, and the message names the lines of the block. Shorten a text of one of those lines.
- The speaker's name and the other lines stay as they are. Lines that share their text with the changed line keep it.
- sppwav refuses a row that doesn't fit the scripts and writes nothing. It prints the first 20 errors, each with its
  row as a spreadsheet counts rows, and the count of the rest.

The list reaches only the lines that play a clip of the pack. It has none of the lines without a voice, none of the
voiced lines whose clips the game plays through other code, and none of the speakers' names.

## Drag and drop

- **Windows:** drop packs or folders onto `sppwav.exe`. The console shows the results and waits for Enter before
  closing.
- **macOS:** drop packs or folders onto `Sppwav.app`, or open it to choose packs to export. The app shows the results
  and offers to open the output folders. It wraps the command-line program because Finder cannot drop files onto a
  bare executable. The app is included in the [build](#building).

sppwav reports an input that fails and continues with the others.

## The codec

The clips are coded in ITU-T G.722.1 Annex C, in its 14 kHz mode: 32,000 samples a second and frames of 20 ms. Love
Plus+ has 16,000 bit/s (frames of 40 bytes), and New Love Plus+ has 18,400 bit/s (46 bytes). sppwav decodes a clip of
either game to the same samples as that game's decoder, bit for bit. The games' decoders differ from the text of the
Recommendation in two ways, and sppwav follows the games. They read 5 categorization control bits, where the text of
Annex C (C.2 g) names four. The text names frames of 480, 640 and 960 bits. The frames of Love Plus+ have 320 bits, and
the decoder of New Love Plus+ accepts any multiple of 16 bits. The encoder follows the Recommendation's encoder, with
the games' code tables.

The decoder of the DS game has other arithmetic than that of the 3DS game. It scales each frame by its level, and it
checks each frame. In place of a frame with an error, it plays the frame before it again, and silence if that frame had
an error too. It starts each clip from a new decoder. Every frame that sppwav's encoder makes passes the check.

## Limits

- After the last frame of a clip, the mixer of New Love Plus+ plays the rest of the overlap for one frame (640 samples)
  more. It plays this tail after an imported clip too. The export leaves the tail out. The peak of this tail is under
  −40 dBFS in 99.9 % of the clips, and the loudest reaches −13.1 dBFS.
- New Love Plus+ uses one decoder for all the clips, and the random values of its noise fill carry over from one clip to
  the next. The export decodes each clip from a new decoder. The noise that the export fills in has the same level as
  the noise that the game plays, but differs sample for sample. A replaced clip changes the filled noise of the clips
  that the game plays after it.
- A damaged clip can decode differently from the game. Where a frame's envelope or its categorization bits run past the
  end of the frame, or a level in a 3DS pack is below the codec's lowest, the game's decoder reads the memory around its
  data. sppwav reads zeros there. sppwav's encoder makes no such frame.
- `clips.tsv` lists the lines of the scripts, and not whether or when the game shows a line.
- sppwav doesn't check that the game's font has the characters of a new text, or where the message window breaks a
  long line. Check a changed text in the game.
- Only mono packs in the 14 kHz mode are supported, the only kind that the two games have.

## Building

Requires C++20 and CMake 3.20 or later (3.23 for the presets). sppwav supports macOS on Apple Silicon and Windows x64
with clang-cl.

- **Windows:** install Visual Studio 2022 with "Desktop development with C++", including CMake. Add the "C++ Clang tools
  for Windows" component. Use Developer PowerShell or Developer Command Prompt.
- **macOS:** install Xcode command line tools (`xcode-select --install`) and CMake (`brew install cmake` or the
  installer from cmake.org).

sppwav builds on the library xsflib. The repository contains it as a Git submodule in `externals/`. Clone the repository
with its submodules:

```sh
git clone --recursive <repository URL>
```

In a clone made without `--recursive`, run `git submodule update --init --recursive` first.

From the repository root:

```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release
```

On Windows, the first command is `cmake -S . -B build -A x64 -T ClangCL`. It selects clang-cl and 64-bit output. The
presets in `CMakePresets.json` make the same builds: `cmake --preset release`, then `cmake --build --preset release`
and `ctest --preset release`.

C++ formatting uses clang-format with the repository's `.clang-format`.

## Credits

- ITU-T Recommendation G.722.1, Annex C, by the International Telecommunication Union
- [Unicorn](https://www.unicorn-engine.org), by Nguyen Anh Quynh and Dang Hoang Vu (reference only, no code used)
- [Azahar](https://azahar-emu.org), by the Azahar contributors (reference only, no code used)

The credits for the code that sppwav builds on are in the README of xsflib.

## Licence

sppwav is under the [MIT](LICENSE) licence. The parts of xsflib that sppwav builds in are under the MIT licence too.
`THIRD-PARTY-NOTICES.md` gives its licence text. Game data is not covered by this licence.
