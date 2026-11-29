# sppwav

sppwav exports the voice clips of Nintendo 3DS voice packs (`.spp`) to WAV files, and imports WAV files back into the
pack. A voice pack is three files: the pack itself (`.spp`), its index (`.bin`) and its settings (`.dpb`). New Love
Plus+ keeps its speech in such a pack, `Siren14Voice.spp`, coded in ITU-T G.722.1 Annex C. The game reads the length of
each clip from a lip-sync file (`.lip`).

Drop a pack onto `sppwav.exe` on Windows or `Sppwav.app` on macOS to export it. Drop the folder of WAV files onto it to
import them. The output is written to a folder beside each input. From a terminal:

```
sppwav [options] <pack.spp | folder> [...]

  -o, --output DIR  write to DIR (one input only)
  --pack FILE       import into a copy of the pack FILE, not of the one that
                    the folder's name gives
  --lip FILE        the pack's lip-sync file (.lip), for an import that changes
                    a clip's length (default: the one beside the pack or in
                    SystemData/Lipsync of the game's files)
  --jobs N          use N threads, from 1 to 1024 (default: all)
  --version         show the version
  -h, --help        show this help
```

## Export

sppwav writes each clip to a WAV file named by its number, such as `00012.wav`, in the folder `<pack name>_sppwav`
beside the pack. The first clip is number 0, and the numbers have as many digits as the highest one. The index and the
settings must be beside the pack, with the pack's name. The case of the letters doesn't matter: New Love Plus+ names its
index `Siren14voice.bin`. An export into a folder that already has WAV files writes over those with the same names.

Each WAV file is 16-bit mono at 32,000 Hz, and contains exactly what the game's decoder makes of the clip, at full
volume. A clip of N frames becomes 640 × N samples, 20 ms for each frame. At the bit rate of New Love Plus+, the WAV
files use about 28 times the disk space of the pack.

## Import

A folder imports into the pack that it was exported from: the folder `Siren14Voice_sppwav` imports into
`Siren14Voice.spp` beside it. `--pack` names another pack. sppwav writes the new pack, its index and its settings into
the folder `<folder name>_pack` beside the input folder, with the names of the files it read. When it finds the pack's
lip-sync file, it writes that file there too. It never changes the files it reads. The new folder contains a whole
pack, and sppwav can export it again.

- Each WAV file whose name is a clip number replaces that clip. Leading zeros don't matter: `12.wav` and `00012.wav`
  both name clip 12. The folder may contain only the clips that changed. The other clips stay as they are.
- A WAV file must be 16-bit mono at 32,000 Hz. sppwav refuses any other format and writes nothing. Convert a
  recording in an audio editor first.
- A WAV file that is the same as the export of its clip keeps the clip's bytes. An unchanged export therefore imports
  to the same pack, index and lip-sync file, byte for byte.
- Any other WAV file is coded again. Sample 1 of the WAV file is sample 1 of the clip. The clip ends at the next whole
  20 ms, with silence after the last sample.
- The codec's transform blends each 20 ms frame with the one before it. A clip's first frame has nothing before it, so
  the first 20 ms of a new recording come out faded in. To keep the attack of a recording, start the WAV file with
  20 ms of silence. End it with 20 ms of silence, and the game plays nothing past the clip.
- The game loads a clip only while the clips that it has loaded, the new one included, have fewer than 393,216 bytes
  in all. A clip can therefore have at most 393,215 bytes: 8,548 frames, or 170.96 s. sppwav refuses a longer WAV file.
- When a clip's length changes, the lip-sync file gets the new length. The game reads the clip's time from it. The
  mouth shapes of the clip stay as they were. Such an import requires the lip-sync file: name it with `--lip` if sppwav
  doesn't find it.

In New Love Plus+, the files are `/Plus/Sound/Siren14Voice.spp`, `/Plus/Sound/Siren14voice.bin`,
`/Plus/Sound/Siren14Voice.dpb` and `/SystemData/Lipsync/lipsync_jpn.lip` in the game's RomFS. sppwav finds the
lip-sync file when it is beside the pack, or in `SystemData/Lipsync` of a copy of the RomFS that keeps its folders.

## Drag and drop

- **Windows:** drop packs or folders onto `sppwav.exe`. The console shows the results and waits for Enter before
  closing.
- **macOS:** drop packs or folders onto `Sppwav.app`, or open it to choose packs to export. The app shows the results
  and offers to open the output folders. It wraps the command-line program because Finder cannot drop files onto a
  bare executable. The app is included in the [build](#building).

sppwav reports an input that fails and continues with the others.

## The codec

The clips are coded in ITU-T G.722.1 Annex C, in its 14 kHz mode, at 18,400 bit/s: 32,000 samples a second, 20 ms frames
of 46 bytes. sppwav decodes a clip to the same samples as the game's decoder, bit for bit. The game's decoder differs
from the text of the Recommendation in two ways, and sppwav follows the game. It reads 5 categorization control bits,
where the text of Annex C (C.2 g) names four. It also accepts any multiple of 16 bits a frame, where the text names 480,
640 and 960. The encoder follows the Recommendation's encoder, with the game's code tables.

## Limits

- After the last frame of a clip, the game's mixer plays the rest of the overlap for 20 ms more. It plays this tail after
  an imported clip too. The export leaves the tail out. In New Love Plus+, the peak of this tail is under −40 dBFS in
  99.9 % of the clips, and the loudest reaches −13.1 dBFS.
- The game uses one decoder for all the clips, and the random values of its noise fill carry over from one clip to the
  next. The export decodes each clip from a new decoder. The noise that the export fills in has the same level as the
  noise that the game plays, but differs sample for sample. A replaced clip changes the filled noise of the clips that
  the game plays after it.
- A damaged clip can decode differently from the game. Where a frame's envelope or its categorization bits run past the
  end of the frame, or a level is below the codec's lowest, the game's decoder reads the memory around its data. sppwav
  reads zeros there. sppwav's encoder makes no such frame.
- Only mono packs in the 14 kHz mode are supported, the only kind that New Love Plus+ has.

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

## Licence

sppwav is under the [MIT](LICENSE) licence. The parts of xsflib that sppwav builds in are under the MIT licence too.
`THIRD-PARTY-NOTICES.md` gives its licence text. Game data is not covered by this licence.
