# Pandora's Box Port

**The 1999 puzzle game *Pandora's Box*, running natively on today's Windows PCs and on Android: in widescreen, by touch, and with sharper pictures.**

[**Download**](../../releases) · [Get started](#get-started) · [PC: Original or HD](#on-a-pc-original-or-hd) · [Android](#on-android-widescreen) · [What it adds](#what-it-adds) · [Questions](#questions-and-answers) · [Report a problem](../../issues)

![The main menu on an Android phone](screenshots/main-menu.jpg)

This is an unofficial hobby project, not made or supported by Microsoft. **It contains no game files and does not offer any:** you need your own Pandora's
Box disc, or an image of it. It is still a test version, so expect a rough edge here and there.

## The game

Pandora's box has been opened and the tricksters are loose. You travel from city to city, solve puzzles to find the pieces of the box, and catch the
tricksters one by one. If you only want puzzles, *Puzzles Only* lets you pick them freely.

All of it works: the story, all ten puzzle types, the tutorial, the gallery, sound, music and movies.

**The ten puzzle types:** Find and Fill · Focus Point · Image Hole · Interlock · Jesse's Strips · Lens Bender · Outer Layer · Overlap · Rotascope · Slices

## On a PC: Original or HD

Both are in the same program. **Original** is the picture of 1999, in its 4:3 shape. **HD** is the wide view with sharper pictures, large buttons and
clear texts.

| Original | HD |
|---|---|
| ![Main menu, original](screenshots/pc-main-menu-original.jpg) | ![Main menu, HD](screenshots/pc-main-menu-hd.jpg) |
| ![World map, original](screenshots/pc-world-map-original.jpg) | ![World map, HD](screenshots/pc-world-map-hd.jpg) |
| ![Istanbul, original](screenshots/pc-istanbul-original.jpg) | ![Istanbul, HD](screenshots/pc-istanbul-hd.jpg) |
| ![Close-up, original](screenshots/pc-close-up-original.jpg) | ![Close-up, HD](screenshots/pc-close-up-hd.jpg) |

The Windows version cannot make the sharper pictures itself yet. It loads a set of your own; without one the wide view shows the game's pictures as they are.

## On Android: widescreen

The picture fills the phone from edge to edge, and everything is large enough for a finger. The panel on the left shows the place your thumb covers.

![Outer Layer on a phone](screenshots/outer-layer.jpg)
*Outer Layer: the panel shows the tile being placed*

![Find and Fill on a phone](screenshots/find-and-fill.jpg)
*Find and Fill: the panel enlarges the place under the finger*

## What it adds

**A wide view.** The game's 4:3 picture stays whole. Beside it, wooden side panels in the game's own style hold large buttons, the clock and the notes, on
screens from 16:9 to 20:9. Texts are drawn afresh at your screen's resolution. Prefer it as it was? The original view is still there.

**Made for fingers.**

- Drag pieces directly. The panel on the left shows what is under your finger, so you still see the place your thumb covers.
- In Find and Fill that place is enlarged while you aim. Lift the finger to fill, and tap *Undo* if you missed.
- Two fingers enlarge the puzzle up to three times. One finger then slides it, and a tap with two fingers shows all of it again.
- Swipe through lists and long texts. A second finger can press *Rotate* while the first one carries a piece.

**Sharper pictures (optional).** On Android the app can redraw the buttons, boxes, map and cities in higher resolution, on the phone itself and from your
own copy of the game. The screenshots here use such pictures. The puzzles' own pictures stay as they are.

**Quick.** Screens appear complete, and from the second start on the main menu is there in about a second on a 2018 phone.

## Get started

You need the disc, or an image of it (`.iso`, `.bin` or `.img`).

### Windows 10 or later, 64-bit
1. Download the `win64.zip` from [Releases](../../releases) and unpack it.
2. Put your disc image, or the disc's `DATA` folder, into the same folder. With the disc itself in a drive you can skip this.
3. Start `pb_game.exe`, or `Start in the wide view.cmd` for the widescreen view.

`README.txt` in the zip has the details.

### Android 8 or later, 64-bit ARM
1. Copy your disc image to the phone.
2. Download the APK, which is linked in the notes of the [latest release](../../releases), and install it.
3. Start the app and choose the image. It copies about 540 MB once; after that you no longer need the image.

Windows and Android warn about the files because no known publisher has signed them.

### Sharper pictures on Android
Open *Menu* and choose *Process HD Textures Now*. *Interface Only* takes roughly half an hour, *Everything* one to two hours or more, depending on the phone.
It goes on in the background, rests when the phone gets warm, and can be stopped at any time. Android may ask whether the app can show notifications; you can
say no.

*Load HD Pack*, on Windows and Android, loads such pictures from a file or a URL of your own. No pack is offered here, because the pictures are the game's art.

## Controls in the wide view

| | Touch | Mouse |
|---|---|---|
| Move a piece | Drag | Drag, or click as in the original |
| Enlarge the puzzle | Two fingers apart | Ctrl and the wheel |
| Show all of it again | Tap with two fingers | Ctrl and the wheel |
| Turn a piece | *Rotate*, also with a second finger | *Rotate*, or the right button |
| Scroll a list or text | Swipe | Scroll bar |
| Close a box | Its button, or Android's Back key | Its button |

Names under the round buttons are switched in *Menu*, *Button Labels*.

## Questions and answers

**Where can I get the game?** Not here. The port works with your own disc and names no place to download one.

**Does it go on the internet?** Only when you paste a URL yourself.

**Will an update delete my players?** No. On Android, install the new version over the old one; do not uninstall first.

**Does it work on a Mac, Linux or an iPhone?** There are no downloads for those. The game's code is separate from the platform's, so such ports are possible.

**Something looks or plays wrong. What now?** Please [open an issue](../../issues) with the version (*Options*, *Port Info*), your device, what you did, and a
screenshot if you can.

## Known faults
- With sharper pictures on, the lower frame of a help box may now and then look soft. Opening the box again should put it right.
- Without them, help pages that contain pictures scroll less smoothly than the others.
- On Android the picture was once seen starting a little too low, with a black strip above it. Starting the app again put it right.

## Building it yourself

On Windows you need [MSYS2](https://www.msys2.org) and, in its MINGW64 shell:

```
pacman -S mingw-w64-x86_64-{gcc,cmake,ninja,sdl3,freetype,libpng,zlib}
cmake -S port -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The program is `build/game/pb_game.exe`. For the movies, first get FFmpeg 7.1's source and run
`port/video/build-ffmpeg.sh ffmpeg-7.1.tar.xz third_party/ffmpeg`; without it the game skips them. The Android build is `port/android/build.py`; its head
says what it needs (for the sharper pictures also [ncnn](https://github.com/Tencent/ncnn)'s Android library and two models of
[Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN)).

## About the source

`port/core` is the game without any platform code, `port/sdl` the window, sound and input through SDL3, `port/hd` the sharper pictures, `port/app` the program. It was written by
taking the original program apart (decompilation) and follows it function by function: comments such as `0x41a8f0` give the place in the original; some comments mention
documents and tests that are not part of this repository.

## Licences

Libraries: SDL3 (zlib licence), FreeType, libpng, zlib, libogg and libvorbis (BSD), libjpeg 6a (this software is based in part on the work of the Independent JPEG Group), in the Android app also ncnn and
Real-ESRGAN's models (BSD 3-Clause) and glslang (its licences are in the app), and, as a
separate, replaceable file, the Indeo 5 decoder of FFmpeg 7.1 (LGPL 2.1 or later; its source is on the branch
[`ffmpeg-source`](../../tree/ffmpeg-source)). No licence has been chosen for the port's own code yet.

Pandora's Box is a trademark of its owner.
