# Pandora's Box Port

An unofficial 64-bit port of the 1999 puzzle game *Pandora's Box* for today's Windows PCs and Android. It is a hobby project, not made or supported by
Microsoft. **No game files are included or offered:** you need your own Pandora's Box disc, or an image of it.

All ten puzzle types, the story, sound and movies work. This is a test version: please expect rough edges and
[report what goes wrong](../../issues).

## Download

See [Releases](../../releases).

**Windows (64-bit, Windows 10 or later).** Unpack the zip, put an image of your disc (`.iso`, `.bin` or `.img`) or the disc's `DATA` folder into the
folder, and start `pb_game.exe`. With the disc itself in a drive you need neither. `Start in the wide view.cmd` shows the widescreen view with large
buttons. `README.txt` in the zip has the details.

**Android (8 or later, 64-bit ARM).** Copy an image of your disc to the phone, install the APK, start the app and choose the image. It copies about 540 MB
once; after that you no longer need the image. The app needs no permissions.

Neither file is signed by a known publisher, so Windows and Android warn about it.

## Building on Windows

You need [MSYS2](https://www.msys2.org) and, in its MINGW64 shell:

```
pacman -S mingw-w64-x86_64-{gcc,cmake,ninja,sdl3,freetype,libpng,zlib}
cmake -S port -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The program is `build/game/pb_game.exe`. For the movies, first get FFmpeg 7.1's source and run
`port/video/build-ffmpeg.sh ffmpeg-7.1.tar.xz third_party/ffmpeg`; without it the game skips them. The Android build is `port/android/build.py`; its head
says what it needs.

## About the source

`port/core` is the game without any platform code, `port/sdl` the window, sound and input through SDL3, `port/app` the program. It was written by
taking the original program apart (decompilation) and follows it function by function: comments such as `0x41a8f0` give the place in the original; some comments mention
documents and tests that are not part of this repository.

## Licences

Libraries: SDL3 (zlib licence), FreeType, libpng, zlib, libjpeg 6a (this software is based in part on the work of the Independent JPEG Group) and, as a
separate, replaceable file, the Indeo 5 decoder of FFmpeg 7.1 (LGPL 2.1 or later; its source is on the branch
[`ffmpeg-source`](../../tree/ffmpeg-source)). No licence has been chosen for the port's own code yet.

Pandora's Box is a trademark of its owner.
