# nTune

A music player for the TI-Nspire CX II (Ndless r2023). It plays through USB-C EarPods
(or another USB Audio Class 1 or 2 device) in the top port, behind a **passive** USB-C to
mini-USB adapter. You don't need an OTG adapter. Earphones or a USB sound card in a USB hub, or in a dock or an
adapter with a hub inside, work too.

### AB13X adapters

nTune uses the USB audio descriptors to find the playback interface, including
on rebranded adapters and models that list the microphone first. Connect the
headphones before pressing Play and start at low volume. nTune clears playback
mute if the adapter reports it and leaves the microphone alone.

On fixed 48 kHz adapters, nTune resamples other rates automatically, even with
Match track sample rate on. If an adapter fails, save `ntune/usb_log` after the
attempt. The PC tests use a [captured AB13X configuration](https://github.com/iodn/android-ir-blaster/issues/73#issuecomment-4286112258)
and simulated variants. Physical AB13X playback on the calculator remains unverified.

## Install or update

1. **Restart the calculator** if an older nTune has been opened since the last start: it
   stays loaded until then. (A new file opened over an old one says so and does nothing.)
2. Copy [`ntune.tns`](https://github.com/rcdri/ntune/releases/latest) to the calculator, for example to `/ntune`. To have it start with the
   calculator, silently, put it in `/ndless/startup` (that adds about half a second); nDrive and nTheme can be there too, in any order.
3. Put music anywhere in **My Documents**: MP3, FLAC, WAV, Ogg Vorbis (`.ogg`, `.oga`, `.ogx`) and
   Opus (`.opus`), with or without an extra `.tns` at the end.
4. Plug in the earphones, open nTune and press Enter on a song. Connecting takes about a
   second.

Covers come from the file itself, or from `cover.jpg`, `folder.jpg`, `front.png` and similar
names in the album's folder. New songs show up when nTune is opened with nothing playing, or
with Settings > Rescan library. nTune then goes through all folders, which takes TI-OS a tenth of a second for each.
Songs that you or a computer have moved to another folder stay in the queue: nTune looks for them when you press Play,
also in the corner's panel, and goes on where it was.

nTune keeps its files in `My Documents/ntune`: `settings`, `state` (the queue, the song and the
position, also over a restart), `library`, `usb_log`, and `report` when you ask for one.

## The hot corner, anywhere

While something is loaded, push the pointer into the **top-left corner** and leave it there.
A ring fills, and after 2 s (Settings: 1 to 3 s) the transport panel opens over whatever
is on the screen: previous, -10 s, play/pause, +10 s, next, shuffle, repeat, volume.

* The corner is the 4 pixels around the point where the arrow stops. Once it has been there
  it may drift: a finger that rests is never quite still, and TI-OS's pointer answers that by
  creeping away from the corner. You can also lift the finger; the arrow stays.
* On nTune's own screens the pointer jumps onto Play, so one press pauses. In TI-OS's apps
  it stays where it is; move it onto a button and press the pad. The keys 5, 4, 6, 7, 9,
  + and - work too.
* When the pointer has left the corner the top line is a seek bar: press on it to jump there.
* Esc, a press outside, 2 s outside or 10 s without doing anything close the panel, and the screen
  is exactly what it was. Nothing you press on the panel reaches the app underneath.
* For the panel again: lift the finger and push into the corner again.
* While an app is computing (TI-OS shows its clock) nothing can open, but the time in the corner counts: the
  panel is there as soon as the app is done, unless you have moved the arrow away again by then. The same
  while one of nDrive's own boxes is open (Ctrl+U).
* While the display is off the corner is too, so a touch in your pocket opens nothing.
* TI-OS hides its pointer when you type and 6 s after the last touch. A quick stroke brings it
  back (on CX IIs with the older touchpad, before hardware revision AK, it has to be quicker still). While one of
  TI-OS's own menus is open there is no pointer: strokes move the selection. Close the menu first.

## Inside nTune

Four screens: **Library**, **Now Playing**, **Queue** and **Settings**.

| Key | Action |
|---|---|
| 5 | play / pause |
| 4 / 6 | seek -10 s / +10 s |
| 7 / 9 | previous / next |
| + / - | volume |
| Tab / Shift+Tab | next / previous screen |
| doc | Settings, and back |
| ?! | keys and help |
| Left / Right | Songs, Albums, Artists, Folders; change a setting |
| Enter or a press of the pad | play or open |
| Menu | play next, add to queue, go to album or artist, shuffle, edit the queue |
| letters / Del | search the list / erase |
| Del (Queue) | remove the song |
| Now Playing | Left/Right seek 5 s, Up/Down volume, Enter play/pause, S shuffle, R repeat |
| Esc | back; twice at the top level leaves nTune |
| Home / On | leaves nTune |

Leaving nTune stops nothing: the music plays on, a thin line at the top of the screen shows
how far the song is, and opening `ntune.tns` again brings back the screens at once.

**The pointer is TI-OS's own**, on nTune's screens, on the panel and in TI-OS. There is only
one, and it moves the same everywhere. Its speed is Pointer Speed in TI-OS's Settings >
Handheld Setup.

## Standby

TI-OS's standby works as always, after its own time or with Ctrl+On, also from nTune's
screens. While the earphones are in use only the display goes off and the music plays on; On
brings back what was there. When nothing has played for 10 minutes (Settings) or the
earphones come out, the calculator goes into its deep standby. nTune has written down the song and the place in it by then:
after two days of sleep TI-OS switches the calculator off altogether, and Ndless has to be started again.

When the battery is empty the music stops and nTune gives the port back, so that TI-OS can warn you and switch off in peace.

## With nDrive and a computer

Pull out the earphones, also while playing: nTune pauses and gives the port back at once. The
computer then finds the calculator as usual, through TI's software or nDrive. Songs copied
or deleted there are noticed the next time nTune opens. nDrive also serves the computer while
nTune's screens are up, whichever of the two was started first, as an MTP device and as a USB drive. TI's own software works then, too: when
it fetches a file, TI-OS has to say something first, so nTune's screens make way and come back three seconds later.

Use [nDrive](https://github.com/rcdri/nDrive) from December 28, 2026 or later. With an older one, with nTune or without,

* the calculator can restart when nDrive shows a box while a list or a menu of TI-OS is open (a file has arrived, Ctrl+U, a question), or when a
  computer moves files on a calculator with more than 256 of them;
* the same happens when a file arrives just as you have finished typing a name in TI-OS's file browser (Rename, New Folder), and a file or folder
  that you have cut there is lost when one arrives before you paste it;
* songs can get lost when the cable comes out while a computer moves them to another folder on the USB drive;
* a file that a computer has read from the USB drive cannot be deleted, renamed or cut on the calculator afterwards;
* nDrive does not answer any more after a copy to the calculator has been cancelled on the computer, and with some hundred songs on the USB drive TI-OS
  hardly answers its keys.

## Games, large documents

Other Ndless programs stop everything else on the calculator for as long as they run, the music, too. It goes on by itself afterwards. For a game that
plays its own sound through the earphones pause nTune first: then it leaves them to the game.

When a game or a large document has taken nearly all of the memory nTune pauses at the next song and says so. Close the document and press Play.

## Playback

* MP3 (gapless, with LAME/Xing/VBRI tags), FLAC up to 24-bit / 192 kHz, WAV (8 to 32-bit and
  float), Ogg Vorbis and Opus. Surround is mixed down to stereo.
* Tracks follow each other without a gap. If the next track has another sample rate, and the earphones support it (EarPods: 44.1 and
  48 kHz), nTune switches to it, which takes 0.1 to 0.3 s; otherwise it resamples. Opus is always 48 kHz. With Settings > Match track sample rate
  off everything stays at one rate.
* Seeking takes 0.03 to 0.25 s, wherever in the song; going to another song 0.2 s.
  A cover follows 0.1 to 3 s later, depending on its size, and nothing waits for it.

## If something goes wrong

Settings > Diagnostics shows what nTune sees: the decoder's load, the pointer, how often the
arrow rested in the corner and the panel opened, standby, free memory, and the log of the USB
session, which is also saved as `ntune/usb_log`.

**For a report press S there, right after something went wrong with the pointer or the corner.** That saves
`ntune/report.txt`: everything on that screen, how fast the calculator is, and what the finger, the pointer and the corner
did in the last minutes of use. It can be played back in the emulator (`tests/emu/replay.py`). It holds no names of files or songs.

On an OS version nTune does not know it cannot stay resident. It then runs alone, with
TI-OS stopped and a copy of TI-OS's pointer; the music ends when you leave.

The tools of nKits that stay in the background (nClock, nCapture...) can run next to nTune from 1.4.0 on. An nDrive from before
the change to nLayer can, too, but only a new one answers a computer while nTune's screens are open.

## What has been tested

nTune runs on the CX II-T and the CX II with OS 6.4.0.74, Ndless r2023 and USB-C EarPods behind a passive adapter. Most of the testing happens
in an emulator, though: Firebird with that calculator and OS, and additions that model what matters here. Those are a USB-C headset behind
the adapter, both kinds of touchpad with a trembling finger, TI-OS's charger, a computer on nDrive's port, sleep and wake-up, and the
speed of the real processor with its caches, its memory and its flash chip, set from the logs of a CX II-T.

`tests/emu` has a plan of 180 tests for it. Among other things they check that

* the panel opens on time whenever the arrow rests in the corner, wherever TI-OS is, and leaves the picture as it was;
* the arrow goes as far and as fast as without nTune, at every pointer speed;
* every sample arrives unchanged, and there is no gap after a skip or a seek, nor while TI-OS opens an app;
* earphones, computers and chargers can come and go at any moment, and files that a computer copies meanwhile arrive whole;
* days of sleep, an empty battery, full storage, no free memory, damaged songs and damaged files of nTune's own do no harm;
* hours of random use end without a crash.

What the emulator cannot show is how your adapter and earphones behave electrically, and whatever its model gets wrong.
If something is different on your calculator, the report described above helps.

Known limit: nTune does not read the feedback of asynchronous USB devices, so with such a device there may be a rare click
in hours of listening. (Apple's EarPods are synchronous: that does not concern them.)

## Build and test

GitHub builds `ntune.tns` with every push to `main` and, when it has changed, publishes it under
[Releases](https://github.com/rcdri/ntune/releases) (`.github/workflows/build.yml`).

To build it yourself you need ARM GCC, CMake, Ninja, Python with pyelftools, and the Ndless r2023 SDK from
[ndless-sdk-cmake](https://github.com/giraf-fe/ndless-sdk-cmake), installed to `$NDLESS_SDK` here. The workflow has every step.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=$NDLESS_SDK/share/ndless/cmake/TI-Nspire-Toolchain.cmake \
  -DCMAKE_PREFIX_PATH=$NDLESS_SDK -DPython3_EXECUTABLE=python3
cmake --build build        # -> build/ntune.tns
```

`tests/README.md` tells how to run the tests, `INTERNALS.md` how nTune works inside, `DESIGN.md`
is about its looks.

## License

Copyright (C) 2026 [rcdri](https://github.com/rcdri). GNU GPL v3 or later, see [LICENSE](LICENSE). Fonts are Inter (SIL Open Font
License), rendered to 4-bit bitmaps by `tools/mkfont.py`. Third-party code:

* `src/usb_audio.c`, `src/hw.c`: how a USB transfer is described and set up, also through a hub, and the cache maintenance for it, are from
  [nMedia](https://github.com/GigaZelensky/Nspire-MediaPlayer-Ndless), (C) 2026 GigaZelensky, GPL v3, modified
* `nlayer`: [nLayer](https://github.com/rcdri/nLayer), what lets nTune live beside TI-OS, (C) 2026 rcdri, Mozilla Public License 2.0
* libmad (GPL v2 or later, (C) Underbit Technologies, `src/mad/COPYING`)
* dr_flac (public domain / MIT-0), stb_image (public domain / MIT; decoding at reduced size,
  progressive files with restart markers and two bounds checks were added, marked "nTune")
* libogg, Tremor, libopus and opusfile (BSD 3-clause, Xiph.Org and others; licences in
  `src/vendor/*/COPYING`). Marked in the source: Opus's ARMv5E FFT macros load with two `LDR`s
  instead of `LDRD`, which ARMv5 only defines for 8-byte aligned data; Tremor no longer divides
  by zero in `ov_bitrate` for damaged files.
