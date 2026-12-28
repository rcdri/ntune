# Tests

## On a PC (`pc/`)

```sh
sh tests/pc/run.sh                 # the corner's rule, the queue, the library, saving, covers against a reference, seeking in long files, USB devices that say nonsense about
                                   # themselves, every piece of memory refused once, 3 minutes of damaged files
```

`osmap.py report.txt` runs nTune's looks at TI-OS on the memory in a report from another calculator.

Needs gcc with 32-bit support (`gcc-multilib`), Python with Pillow and numpy, ffmpeg. The decoders, the tag reader and the cover
code are built from nTune's own sources, for 32 bits, with the address and undefined-behaviour sanitizers on.

To run the USB tests alone from the repository root, use the commands below.
The simulated controller exercises host negotiation, direct AB13X playback,
a microphone-first configuration, a high-speed hub with a full-speed audio
device on its second port, split transfers, pause, resume and disconnect.
The last two arguments set the number of random configurations and the seed.

```sh
gcc -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined \
  -Isrc -Itests/pc/inc tests/pc/usbparse.c -o /tmp/ntune-usbparse
/tmp/ntune-usbparse 500000 19
```

## In the emulator (`emu/`)

They need the `nspire-kit` installed: a calculator in an emulator, driven from Python (`fbctl`, `emu.py`, `mtp.py`, `calc/`; from December 28, 2026
on). It has TI-OS in it, so it is not in this repository. `drive.py`, `switch.py` and `anydrive.py` also mtools and dosfstools, and
without those the other tests with nDrive leave out its USB drive.

```sh
export NSPIRE_EMU=$HOME/nspire/emu NTUNE_BUILD=$PWD/build NDRIVE=/path/to/ndrive.tns
export NTHEME=/path/to/nTheme.tns             # optional: the everyday calculators have it too
export OTHER_BUILD=/path/to/another/build     # optional, for version.py and reopen.py
python3 tests/emu/run_all.py --quick          # every test once, shorter: half an hour on two cores
python3 tests/emu/run_all.py                  # all of them: a bit over an hour; --long adds hours of random use
python3 tests/emu/run_all.py --matrix         # and every test on every kind of calculator: two and a half hours
python3 tests/emu/run_all.py corner plug      # only these; --list says what would run
python3 tests/emu/corner.py --start ntnd --mhz real --seed 3 -n 100     # one by itself; every one has --help
python3 tests/emu/replay.py report.txt.tns    # a report from a calculator (Settings > Diagnostics > S) against the emulator
```

When something fails, the test says where to read what led to it (`logs/..._why.txt`): the emulator goes back to a copy of itself that is a few seconds old, does
the same once more and notes every 20 ms what nTune and TI-OS were doing (`why.py`; with a kit from December 24 on).

`run_all.py` remembers what has passed. A test runs again when nTune, nDrive, the emulator, `common.py`, `mkstates.py` or the test itself has
changed, or with `--again`. So after a failure it is enough to correct what was wrong and to call it once more.

`mkstates.py` makes the snapshots they start from; `run_all.py` calls it for those that it needs. In three of them (`--start music`, `nd`,
`ntnd`) nTune was started by hand on a new calculator, alone, after and before nDrive. The other two are calculators in daily use: 200 documents, 85
of 92 MB taken, and nTheme, nDrive and nTune started by Ndless itself from `/ndless/startup`. `used` looks like TI's; `dark` has
nTheme's dark mode, another colour, a wallpaper and glass, and Ndless's persistent loader. TI-OS is slower there: its file browser takes seconds to open.

The tests that listen to the music play a queue of real files (`--song heavy`: Vorbis first), the others mostly a WAV that repeats
(`--song light`), which leaves the emulator more time for the rest and runs twice as fast. `--mhz real` is a calculator with the processor's own cycles, caches, memory and storage, set from a CX II-T's logs;
a number is a simpler processor without waits: 150 and 100 are slower than any real one, 396 is faster.
TI-OS has two touchpad drivers, for CX IIs from hardware revision AK on and for earlier ones: `--pad synaptics` takes a calculator
of the older kind (made with the kit's `newcalc.py`), and `run_all.py` runs the pointer's and the corner's tests on both. `--speed 0` to `4` and `--tap` are TI-OS's own settings for the pointer. Snapshots, logs and pictures of failures are in `$NTUNE_WORK` (`/tmp/ntune-tests`).

| Test | What it proves |
|---|---|
| `pointer` | the arrow moves on nTune's screens, on the panel and over TI-OS exactly as without nTune: as far, and as soon |
| `corner`, `corner_again`, `corner_inside`, `corner_busy` | the hot corner answers a trembling finger at any speed, again and again, in TI-OS and in nTune, right after TI-OS was busy or nTune was closing, when nTune's first call for the panel goes unheard, and when TI-OS still believes in a finger that has gone |
| `panel` | the panel over eleven places of TI-OS leaves the screen as it was, and the app at work |
| `screen` | the panel over whatever a random walk through TI-OS has put on the screen: it comes on time, and the screen is what it was when it has closed |
| `keys` | every key counts once, also while nTune is busy |
| `copying`, `drive` | a computer copies files both ways, through nDrive's MTP, its USB drive and TI's own link, while somebody uses the calculator. nDrive's question when many files are deleted at once comes, but never on top of a dialog or a menu |
| `pulled` | the cable comes out in the middle of a copy, or while the computer moves songs to other folders on the USB drive: nothing crashes, no song is lost, no piece of a file stays behind, and the next time the calculator answers |
| `cancel`, `slow` | a copy is cancelled on the computer, or it stops sending and reading for seconds: its next command is answered at once, no piece of a file stays, every other file arrives whole, over MTP and on the USB drive |
| `both` | TI's link and nDrive carry files at the same time, over MTP and on the USB drive |
| `switch` | nDrive's options (Ctrl+U) changed in the middle of a copy: another device, everything or My Documents |
| `control` | everything a computer can ask on the control pipe, sense and nonsense: nDrive's descriptors fit together, and it works afterwards |
| `moved` | songs that a computer has moved to other folders play on from where they are now, from the same place; one that is gone makes room for the next |
| `browser` | the same when the user renames, moves and deletes folders in TI-OS's own file browser, also the one the song is playing from |
| `crowd` | 300 songs with Japanese names in one folder: as long as the cable stays in TI-OS answers its keys and the corner works |
| `full` | the storage is full to the last byte: nTune plays, its queue and settings survive a restart, the computer hears that there is no room, and can copy again as soon as it has deleted something |
| `memory` | an app or a game has taken TI-OS's memory, down to nothing: nTune keeps its library and its queue, pauses if a song cannot be opened, and goes on when there is memory again |
| `games` | other Ndless programs meanwhile (`game/`): some stop or change the timers, some take all the memory, some have sound of their own through the same earphones. Afterwards the music goes on, the corner opens and the arrow is as quick as before |
| `devices` | a headphone adapter, older headsets, a converter, a memory stick, a keyboard, a hub, a phone, a device that never answers, and many that are damaged: nTune plays through them or says what is wrong |
| `hub` | the earphones are in a USB hub, high speed or full speed: they play, go on after a pause, and nTune notices when they are pulled out of it; a hub with nothing in it, or nothing that has sound |
| `clock` | somebody sets the calculator's clock, by seconds or years: the music, the corner and copies go on; the same after seven weeks without a restart, when nTune's own clock begins again |
| `received` | files that a computer copies while TI-OS has a list, a dialog or a menu open (nDrive before December 25 restarted the calculator then), nTune's screens or its panel: "Document Received" waits until that is closed, and TI-OS still shows what it showed |
| `anywhere` | a computer copies, replaces, renames, moves and deletes files while TI-OS is wherever random keys have led, also the open document and the folder on the screen; the messages are answered with every one of their buttons |
| `anydrive` | the same on nDrive's USB drive, which is checked with `fsck.fat` after every change; nDrive's options are changed on the way, too |
| `editing` | a file arrives while the user types a name in TI-OS's file browser, or has just finished it, while he has a folder cut or copied, is asked whether to delete it, or holds it: nothing crashes, his name and his folder stay, and "Document Received" comes when he is done |
| `overlay` | the line at the top, the ring in the corner, the panel and nTune's screens are whole in every picture that reaches the display: nothing of them stays behind in the processor's cache |
| `tilink` | TI's own software lists, sends, fetches and deletes files while nTune is open: everything is answered soon; nTune's screens make way for a moment when TI-OS has to say something first |
| `damaged` | nTune starts, works and plays with settings, state and library files that are cut off, changed or full of something else |
| `dialog` | nDrive's own dialog (Ctrl+U) while music plays: the corner, the display off, its options changed; and a message of nDrive's that is there when the calculator wakes |
| `plug`, `connect`, `quiet` | earphones and computer in turns; connecting at any moment; TI-OS leaves the port alone |
| `queue` | the queue is changed in the last seconds of a song, when the next one has been decoded already: what comes is what the queue says, without a gap |
| `exact` | every sample arrives, unchanged, while the calculator is used |
| `rates` | songs of 44.1 and 48 kHz one after the other: each at its own rate, every sample; one of 96 kHz without an interruption, at the right pitch |
| `songchange` | the screen does not stand still when a song ends; the music does not stop when TI-OS computes at full load |
| `forward` | the title and the time on the screen never jump back |
| `report` | the report can be saved while music plays, and its finger moves the pointer the same way again |
| `skip` | no gap after skipping and seeking in the heaviest files, while covers load |
| `resume` | a pause right after a start, a skip or a seek, when next to nothing is decoded, then Play: no gap |
| `long` | the same with songs of five minutes, 33 MB of FLAC and an MP3: TI-OS goes through its folders and opens apps meanwhile, anywhere in the song |
| `apps` | nor when TI-OS opens an app, a document or a folder right after a skip or a seek |
| `seek`, `covers`, `newmusic`, `session` | seeking times, album covers, songs copied by a computer, what is remembered |
| `cables` | a charger, a computer without TI's software, one that goes to sleep, and Play pressed meanwhile |
| `standby` | the display off with music on, deep standby, Ctrl+On; all of it also when nTune does not hear of it from TI-OS, because a message of nDrive's is open; keys pressed in the dark (a pocket), and On while it is still going to sleep |
| `sleep` | days of real sleep: TI-OS's own alarms, a computer or a charger that wakes it, the corner and the music after that, and TI-OS switching off after two days |
| `battery` | the battery runs empty in the middle of a song |
| `stack` | stacks in the worst cases |
| `reopen` | opening nTune while it runs: the running one answers, by key and by pad, on time, for its own files only |
| `restart` | the calculator switched off and on: a quick start, the songs, the queue and the place in the song are back; songs copied, deleted and moved meanwhile are found |
| `twice` | Ndless's installer sometimes runs twice and starts everything again: nTune stays silent and works |
| `startup`, `alone`, `version` | started by Ndless, on an unknown OS, over another build |
| `stress` | random use, with a look at the tasks and the heap every 45 s. Whenever the arrow rests in the corner the panel must come on time, or there must be a reason why it cannot (`rest()` in `common.py`; `copying` and `drive` use it too) |

A crash, a restart or a cache mistake that the emulator reports fails any of them.
