# Third-party work

Puls contains no copied libraries. Two effects follow the work of others:

- **Room** (`Reverb` in `src/dsp/effects.cpp`) has the structure and the delay lengths of Freeverb by Jezar at Dreampoint, which is in the public domain.
- **Headphones** (`Crossfeed` in `src/dsp/effects.cpp`) uses the filter design of [bs2b](https://bs2b.sourceforge.net) by Boris Mikhaylov, under this license:

```
Copyright (c) 2005 Boris Mikhaylov

Permission is hereby granted, free of charge, to any person obtaining
a copy of this software and associated documentation files (the
"Software"), to deal in the Software without restriction, including
without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so, subject to
the following conditions:

The above copyright notice and this permission notice shall be
included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

The programs and libraries that Puls uses have licenses of their own. FFmpeg and mpv are often built under the GPL, and whoever distributes Puls compiled together with them has to follow it. The source code of Puls itself stays under the [MIT license](../LICENSE).

The AppImage carries its own Qt, FFmpeg, mpv, TagLib and a few smaller libraries. FFmpeg and mpv are built for it without their GPL parts, so they are under the LGPL. All the licenses are inside, in `usr/share/licenses` and `usr/share/doc`, and [the list of sources](../packaging/appimage-sources.txt) says where the code comes from. Qt 6.12.1 with ICU 73.2 is the build of the Qt Project, its source code is on [download.qt.io](https://download.qt.io/official_releases/qt/6.12/6.12.1/submodules/).
