# Third-party notices

sppwav is under the MIT licence (`LICENSE`). The library it builds on is under the MIT licence too.

| Component | Licence | Use in sppwav |
|---|---|---|
| xsflib, Copyright (c) 2026 the xsflib authors | MIT (`externals/xsflib/LICENSE`) | In `externals/xsflib`, a submodule, compiled into sppwav: bounds-checked reads in either byte order, the reader of a frame's bits, file input and output with UTF-8 paths, WAV files, the command line's options, threads and messages, the console's UTF-8 arguments and output, the Windows version resource and the macOS app's droplet script. |

Binary distributions must include the MIT notices of sppwav and xsflib. Shipping `LICENSE` and this file does that.
The licence text follows.

## Game data

Nothing in sppwav licenses game data. The voice packs that sppwav reads belong to their copyright holders.

sppwav's codec contains the numeric tables that the decoders of Love Plus+ (Nintendo DS) and New Love Plus+ (Nintendo
3DS) use, such as their code trees, their table of levels and the tables of their inverse transforms. sppwav's decoder
uses the exact values to give each game's samples.

## Licence texts

### xsflib

```
MIT License

Copyright (c) 2026 the xsflib authors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
