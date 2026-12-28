# How nTune works inside

For whoever changes it. Addresses and facts about TI-OS are for OS 6.4.0.74 on the CX II-T (`osmap.c` has where the same things are on the CX II); every
patch and every address is compared with known instructions first, and what does not match is
left alone.

## Who does what

| Where it runs | What it does |
|---|---|
| nTune's own Nucleus task (`player.c` `audio_task`, priority 49, 32 KB of stack), every tick (10 ms) | decodes ahead into a 5 s ring, keeps the USB queue filled, watches the hot corner; in calm moments writes files, decodes covers and gives the port back |
| TI-OS's GUI task (priority 50), from the event hook (`bg.c` `event`) | nTune's screens, the panel, opening songs, connecting and closing the port |
| a second, small task (`player.c` `feeder`, priority 6: above TI-OS's GUI and storage, below its touchpad; 4 KB of stack), every 41 ms | only stands in for the first: when that has not filled the USB queue for 60 ms (it is waiting for the storage, or something above it computes) it passes on what is decoded |
| TI-OS's display timer, 10 times a second (`bg.c` `tick`) | the line and the ring over TI-OS; watches the corner when the task is stuck for 80 ms, and fills the queue if even the second one could not |

* `resident.c` is the hook framework of nKits/nDrive: the first program installs it, others
  join. nTune works in any order with nDrive.
* While nTune's screens or the panel are up the GUI task is inside nTune's event callback. It reads
  TI-OS's events itself (`resident_drain`), so TI-OS keeps running, nDrive too; only the app
  underneath stands still. Nothing waits for an event: `get_event` would sleep.
* nDrive must answer its computer also while an event callback keeps the GUI task: nTune's screens, or a box of its own
  (Ctrl+U). That goes through its reentry hook, which only its own copy of the framework knows. So when nDrive has joined after
  nTune, nTune gives the installed hooks to nDrive's copy (`resident_hand_over`: same root, same code, the entry points of
  `resident_gate.S` looked up in nDrive's block of the heap), and all is as if nDrive had been first. Should an nDrive ever look
  different, nothing is changed; the panel and nTune's screens then close when it has waited for 0.4 s (`ui.c` `must_go`).
* newlib is not made for two tasks either. `native.c` replaces its memory and file calls with TI-OS's own, and puts a lock
  around the one place that both sides use: handing out a `FILE`.
* The display timer runs on TI-OS's system timer stack: **1 KB**. Nothing that prints may be called from
  there (`ua_on_timer`). `tests/emu/stack.py` measures what is left.
* No system calls (SWI) from the resident copy: Ndless's handler is not made for two tasks. `native.c`
  calls TI-OS directly. The program leaves with `_exit()`, never through `exit()`.

## The stream and its lock

`stream_lock()` is for the GUI side when it changes decoders, the ring or the stream. `hold` asks for it;
the task finishes what it is doing and stays out, and until then the second task keeps the queue filled.
`locked` means it is held. The ring has one writer (the decoder's side) and one reader (`pump`).

The USB queue is up to 940 ms long over TI-OS, because Ndless loads a program with the interrupts off,
and short (Settings > USB buffer) where the volume can be changed, which it delays.
`usb_audio.c` counts time from the controller's frame counter, with the clock for more than 1024 frames.

Opening the next song takes TI-OS up to a second of processor time. The task does it well before the last
one ends, and at a priority below the GUI task (`give_way`), so that nothing on the screen stops. It goes back up
when somebody waits for the lock, or when less than 2.5 s are decoded because TI-OS computes without a pause: the
display timer and the second task see to that. With the display off nobody sees TI-OS stop, so it does not step back then
(`unwatched`), and the queue is at its longest.

A gap can only come when nothing fills the queue for as long as it lasts. TI-OS looks for the place in a file for up to 0.3 s whenever
something else has been read; with the display off, or at half the speed, that and what TI-OS itself does at a higher priority
once added up to more than the queue held, and the display timer does not run then: hence the second task. At a start
`first_audio()` decodes 0.2 s and has the file's next 1.2 s in memory (`dec_ahead`) before the first packet goes out.

When the queue, shuffle or repeat changes, songs that do not come next any more may be in the ring already. `ahead_again()` compares what has
been decoded with the queue and cuts the ring where the first wrong one begins (`seg[].at`); the task then opens the right one (`next_after`).
If the wrong one is in the USB queue already the current song starts again from what is being heard. `tests/pc/queue.c` checks every sample.

nTune's own files are never overwritten (`keep.c`): the new text goes to `state.new.tns` first, then the old file goes and the new one gets its
name, because TI-OS does not rename over a file. After a power cut in between `keep_recover()` finishes the job. Only when the storage is too full for both is the file written in place.

When the next song has a sample rate of its own the ring runs empty first, then the task itself switches the
earphones over (`after_the_last`). The GUI side could be busy for minutes. (At 48 kHz the EarPods' packets of 192 bytes are full to the last one.)

After a skip or a seek the last packet of the old stream says nothing about the new one: `ua_start` forgets it. Otherwise the
old title and time would come back for a moment (`tests/emu/forward.py`).

## What the task does on the side

TI-OS's storage serves one at a time and takes tenths of a second. On the GUI side that would stop the screen, so the task
does it, below the GUI task's priority, when at least 3.5 s are decoded or nothing plays (`calm`):

* Files: `player_write_later(path, text)`. Before TI-OS may switch the calculator off, `player_flush_files()`.
* Covers: `player_background(job)`. Such a job calls `player_breathe()` every few ms (in `stb_image.h`: `STBI__STOP`), which decodes
  music in between and says when to stop because somebody needs the task. The job then gives everything back and is
  asked for again later.

After a seek only 0.2 s are decoded before the first packet; the task gets ahead by itself in a few tenths of a second.
In that time nothing of nTune's may lock the storage (writing a file does, for 0.2 s), and in the last two seconds of a
song the next one is opened first (`first_audio`).

`decoder.c` finds a place in a FLAC file by itself (`fl_find`): dr_flac would read every frame from the start of the file,
or from the last point of the seek table. MP3 goes by the table of contents, Vorbis and Opus by their page numbers.

## The port

* A session needs the host role and 5 V from the calculator. Only for connecting (about 0.6 s) is
  TI-OS stopped, `ua_take_port()` waits for a moment in which TI-OS is not switching the controller off.
* TI-OS must not find the 5 V: it would take them for a computer and turn the charger on.
  `hold_polls()` stops its driver's timer for the session and `restore_all()` puts everything back,
  after the voltage is gone and with the controller's latched events cleared. The charger's three pin
  setters are patched to do nothing during a session (`bg.c`), the PMU's cable event is cleared.
* `ospower.c` tells TI-OS that a charger is there, so that standby leaves the USB controller on.
* Unplugging ends the session at once, also while paused (`port_gone`). Handing the port back takes 0.3 s, most of it waiting for
  the voltage to go; the task does that part (`ua_close_step`), while the GUI task goes on.
* Other programs can take the port, too: `as_it_was()` looks at the registers that a session needs before anything is done with them, and when
  somebody else has written there the session ends, without touching what is his. When he has gone nTune asks for the earphones again, once
  (`ua_taken`). nTune in turn leaves them to a program that is just being opened if the music is paused (`player_make_way`).
* Descriptors are read with the lengths they really have: `tests/pc/usbparse.c` damages them in every way.
* If TI-OS switched the controller off in the very tick in which nTune took it, TI-OS would never look at the port again
  until a restart. So the last look at its power comes after the interrupts are off.

## Opening nTune again

Ndless would read, unpack and start 720 KB, which takes half a second with the storage busy, only for that copy to ask the resident one
for its screens. `reopen.c` stands in front of Ndless's own hook in TI-OS (where TI-OS has found that a document is not one of its
own) and answers for the files that are this very build: name, size and time of the last change, noted by `main()` when such a file
has started. For every other file, also another version of nTune, Ndless goes on as if nothing were there. If TI-OS or Ndless do
not look as expected in that place, nothing is changed and opening takes the long way. Ndless puts its hook there after the programs in
its startup folder have run, so `bg.c` looks every half second.

Ndless r2023's installer never notes that it has run (`payloadExecuted` in its `installer.lua`). If its document is still open when
its timer fires again, it installs everything a second time: every program in the startup folder starts twice, and Ndless's hook is in front
again. Hence the four gates in `reopen_gate.S`, and nothing on the screen while Ndless is starting: a message box lets TI-OS's events
run inside the installer, which crashes when the box is closed (seen with another program).

## Pointer and corner

* `osptr.c` reads TI-OS's hardware cursor: position, shown or not, finger down or not. nTune draws no
  pointer, it only loads TI-OS's plain arrow while its screens are up.
* `corner.c` is the rule alone, without hardware. TI-OS's arrow stops at (1, 2) and creeps down and to the
  left under a resting finger, so a rest begins within 4 px and goes on within 32. A new touch, or TI-OS
  showing the pointer again, is a new try. While TI-OS is busy its clock stands in for the pointer; a rest goes on then (`awake`).
* When the time is up nTune's task calls TI-OS's event task (`resident_wake`), which opens the panel. It calls again every tick until
  that has happened: a call that comes while the event task is just in the hook goes unheard, and its next event may be a second away.
  If TI-OS is busy for long, the call lapses once the pointer is 64 px away (`corner_lapsed`). The call for nTune's own screens (nTune
  started once more, or its screens coming back after standby) is repeated in the same way (`bg.c` `watch`).
* When an app sets the pointer's shape under TI-OS's clock, TI-OS takes the clock away and leaves the pointer hidden until
  the finger's next report. So a rest outlives half a second without a pointer, but it is only completed when the arrow shows.
* When the panel or nTune's screens have closed, a finger that has rested there all the time opens nothing (`corner_block`). But one that
  came down less than a second before is a new touch, like one that comes while `over_end()` still waits for the keys to be up: nTune's
  screens need a moment (0.3 s on a slow processor) to read the key that closes them. `ui_corner_watch()` times each touch, every 10 ms.
* TI-OS takes every change of the pad's button for a finger. When an arrow key (the pad's edge) is let go so quickly that button and finger
  go in the same report, its state says "a finger" until the next one has come and gone, and to the corner that next one would be nothing
  new. The pressure in the report tells the difference (`osptr_touching`). Diagnostics shows how often that was the case.
* `over_begin()` lets TI-OS read its events before it keeps TI-OS's picture: after its clock TI-OS first paints the window underneath.
* `ownptr.c`, `tipad.c`, `padclock.c` are only for the stand-alone mode on unknown OS versions, where TI-OS is
  stopped and nTune reads the pad: a copy of TI-OS's own pipeline (`tools/tipad_check`).
* TI-OS shows its clock when a program does not ask for the next event within a second, and then has the window underneath
  refresh itself, which paints over nTune's screen. `os_events()` ends that second after every reading (`osptr_not_busy`).

## Keys

TI-OS's events are queued with their times, codes and characters (`ui.c` `inq`), and one press is handed to each
frame, so none is lost while nTune is busy. Whether a key is still down comes from the keypad matrix. A held
edge of the pad repeats as TI-OS repeats it. When nTune's screens close, it waits until the key is up and TI-OS
has nothing more to say about it.

What is not a key or the pad belongs to TI-OS: `ui.c` keeps it and gives it back when the screens close. For one of these
messages a computer waits: TI's link, asked for a file, has TI-OS's event task save the document first, if that is the
one which is open, and waits for its answer without end (`ui_for_link()`). So nTune's screens and its panel close for it, and the
screens come back when three seconds have gone by without another such message, key or press (`bg.c` `back_at`).

## The screen over TI-OS

`over_begin()` keeps TI-OS's own picture (from its frame buffer in memory), everything is drawn into nTune's buffer and
blitted, `over_end()` puts the picture back. The line and the ring are small patches that remember what was under
them. Ndless would restore a copy of its own when the program returns: that is switched off.

TI-OS's picture is copied to the display by a DMA (0xBC000000, channel 0), which reads the memory and not the processor's data cache, and
TI-OS cleans nothing for it. It only writes to that picture, and the processor puts nothing into the cache for a write. Reading does, and
then everything written there stays in the cache for a while, 32 bytes (16 pixels) at a time, whoever writes it. nTune reads (it needs what is
underneath), so it cleans and empties exactly those lines each time (`hw_dma_clean()`, `clean_picture()`). Up to 1.3.10 it did not, and
the line and the ring had gaps. The patches are drawn on a stage of their own first: the DMA can come at any moment, and never finds
one half done.

## Memory, covers, library

* Everything big is allocated from TI-OS's heap; when that runs out TI-OS takes the screen back. `art.c` asks how much a picture
  will need and leaves TI-OS 5 MB. JPEGs are decoded at 1/2, 1/4 or 1/8 (`stb_image.h`, marked nTune).
* Covers are kept by the identity of the picture, not by track, and only looked for while Now Playing is on
  the screen, after the rest of it has been drawn.
* Pictures are read in pieces of 64 KB past newlib's buffer (`read_big`), which would take 1 KB at a time.
* The memory the USB controller works on is freed once it says that it has stopped; else the next session
  uses it again.
* TI-OS's flash layer reads some 1000 pages of its own (0.1 s) for each change to another part of the storage. Finding
  and opening a file takes one to five of these steps, a jump in a large file none to two. While one task is in there
  the others wait for the storage.
* The reading itself is fast (128 KB in 15 ms). When TI-OS reads too, opening an app for example, every turn costs such a step, so a
  turn has to bring in much: `decoder.c` `xf_fill` reads 8 KB after a jump, twice as much every time that the reading goes on,
  and 128 KB at once after a turn that took long, or when playing begins (`dec_ahead`). With the 1 to 4 KB that the libraries ask for,
  a slow processor ran dry there.
* The library cache has a line per file with its size and tags, and how much was free then. Started by Ndless, nTune takes that
  list as it is (`library_recall`): going through the folders costs a tenth of a second for each of them. When its screens open, it
  looks through them (`app_refresh`) if the free space has changed by 200 KB or more or a song was not where the list says
  (`player_song_missing`), and nothing is playing.
* `stat()` looks for a file in its folder from the beginning, 5 s for all files of a folder of 300. So `walk` takes what it needs from
  the open folder itself: that begins with what Nucleus knows of the entry that `readdir()` returns next. The first entry of each folder
  is asked for in both ways, in case TI-OS is another one.
* A song that Play does not find has been moved, or is gone. It stays the current one until the library has been read again, right then, also
  under the panel; `player_load_text` then finds it by name and size wherever it is now, and otherwise takes the next one. Only a song that
  is missing just after that is skipped, and those that nTune's task runs into by itself.
* **No memory.** libogg, Tremor and opusfile do not look whether they have got any, and at address 0 there is memory: the exception
  vectors. `mem.c` leaves them with `longjmp` when `malloc` refuses and frees all that they had. The library is made anew in memory of its
  own, and the old one goes only when that has worked. With less than 2 MB free the last song is closed before the next one opens, and
  when that does not open either nTune pauses there (`wait_at`).

## The report

`trace.c` keeps the last 4096 changes of what the task sees every 10 ms: the pad's report as TI-OS got it, TI-OS's count of the
reports, the pointer, the corner's state. Diagnostics > S writes that with everything Diagnostics shows, and runs ten small
loops whose times tell the processor's clock, its caches, memory and I/O. `tests/emu/replay.py` compares the loops with the
emulator's and plays the finger back.

## Standby

nTune's screens block the GUI task, so TI-OS's standby timer does not see that nothing is happening. They close after TI-OS's
own standby time (or Ctrl+On, which is passed on), TI-OS goes to standby, and when it reports that it is awake
(command 0x1b98) they come back.

While the earphones are in use only the display goes off. TI-OS then still moves its pointer, but hands out no presses and no
keys: a panel opened now would stand there unseen. So the corner is off from the one 0x1b98 to the other (`ui_os_standby`).
On pressed while TI-OS is still going to sleep leaves it in between: the display stays off, but keys do arrive. So a key only tells that it is
awake when the display is on, and nothing of nTune's opens in the dark (`ui_dark`): its screens would keep TI-OS from the event that switches the display on.
An event callback of another program can keep TI-OS's event task when that command comes (one of nDrive's boxes; before December 25, 2026
"Document Received" was one, too), and nTune's is not called then. So nTune's task also looks at the display's controller, which TI-OS switches off and on (`display_watch`). In the deep
standby the processor stands still from one look to the next, and the display is on again: only the calculator's clock shows it then. When
that other callback ends, TI-OS's word that it goes to sleep may come after all, though the calculator has long been awake: it does not count
if the display has gone off and on since TI-OS's last event. A call of the corner that comes while TI-OS says it goes to sleep waits until the
display is off (then it is forgotten) or TI-OS awake.

Once nTune has given the port back TI-OS may stop the processor within a second, and after two days it switches the calculator off,
which loses everything in memory. So the place in the song goes to the storage in that moment (`player_service`). nTune's task writes it
while the 5 V drain away, when TI-OS still takes nTune for a charger and stays awake.

With a charger, real or not, TI-OS still switches off when the battery is empty: after a minute below 3.4 V, abruptly if a program
keeps the port, and not at all while nTune's screens block its GUI task. `ospower_empty()` reads TI-OS's own count of those seconds
(0x113ec568). At 35 of the 60 nTune pauses, gives the port back, saves and closes its screens, and starts nothing any more.
