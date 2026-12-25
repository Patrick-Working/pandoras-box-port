PANDORA'S BOX, 64-BIT SOURCE PORT  @VERSION@
============================================

An unofficial program that plays the 1999 puzzle game on today's Windows. It is not made or supported by Microsoft.
It contains none of the game's files. You need your own Pandora's Box disc, or an image of it.

HOW TO START
1. Unpack this folder anywhere.
2. Put ONE of these into it (or into the folder above it):
     - an image of your disc (a file ending in .iso, .bin or .img), or
     - the DATA folder of your disc.
   With the disc itself in a drive you need neither.
3. Double-click pb_game.exe.

With an image, the program unpacks the game's files once (about 540 MB) into the folder "cd" beside itself and compares them. After
that the image is no longer needed; the program asks whether to delete it, and keeps it unless you choose Delete.
If nothing is found beside it, the program looks for an image in your Downloads folder, and you can pick a file or paste a URL
of your own (http or https). What is downloaded lies in %APPDATA%\PandorasBox\download .

THE WIDE VIEW (new, for trying out)
Double-click "Start in the wide view.cmd". Large buttons then stand beside the game's picture, and their small copies in the picture are
hidden. The program remembers the view; "Start in the original view.cmd" goes back to the game's own 4:3 picture. The menu's row
"Button Labels" shows or hides the names under the large buttons.
In a puzzle of the wide view, two fingers on a touch screen enlarge the picture up to three times; then one finger slides it, and a tap
with two fingers shows all of it again. With a mouse: hold Ctrl and turn the wheel. Lists and long texts can be swiped.

SHARPER PICTURES (HD PACK, new, for trying out)
In the wide view the menu's row "Load HD Pack" loads a file with sharper pictures for the buttons, boxes, map and cities, from this PC
or from a URL of your own. No such pack comes with this program or is offered with it, because the pictures are the game's art.
"HD Graphics" in the same menu switches between them and the original pictures. The puzzles' own pictures stay as they are.

TESTING
Double-click "Start with test players.cmd" once. The list of names then holds "Test Level 1" to "Test Level 7": each stands at the
start of its level with all five cities open, 99 free-puzzle tokens and 99 hints. Your own players are not touched, and the test
players' times are not entered as best times. PUZZLES ONLY offers every puzzle of the cities to any player.

GOOD TO KNOW
- When the program has unpacked your disc image itself, it makes the sound files of that copy smaller while you play (about 200 MB
  become 30 MB, once). Your disc, the image and a DATA folder of your own are never changed.
- Alt+Enter switches between window and full screen.
- The game goes on while you use another program and stands still while it is minimized. To make it stop whenever another program
  is in front, add the line PauseInBackground=1 to %APPDATA%\PandorasBox\pandora.ini .
- Your players are saved in  %APPDATA%\PandorasBox . A new version of this program keeps using them.
- Enter, Esc, Space or a click skips a movie.
- Windows may warn about a program it does not know (it is not signed).
- To remove everything: delete this folder and %APPDATA%\PandorasBox .

LICENCES
The folder "licenses" holds the licences of the free libraries in this folder: SDL3, FreeType and what it needs, the compiler's
libraries, the letters of the first window (made from Linux Libertine, SIL Open Font License), and pb_video.dll (FFmpeg's Indeo 5 decoder, LGPL 2.1 or later; you may replace it with your own build). FFmpeg's source is
beside the download, on the branch "ffmpeg-source". The other libraries are MSYS2's unchanged packages; their sources: packages.msys2.org .
This software is based in part on the work of the Independent JPEG Group.
Pandora's Box is a trademark of its owner.
