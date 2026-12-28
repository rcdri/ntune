# Checks of nTune's own pointer (run on a PC)

nTune uses TI-OS's pointer itself (`src/osptr.c`). Only on an OS version it
cannot stay resident in, where it runs alone with TI-OS stopped, does it move
a pointer of its own: a copy of TI-OS 6.4's touchpad pipeline
(`src/ownptr.c`, `src/tipad.c`, `src/padclock.c`). These two checks are for
that copy, built from the same sources as the calculator build.

## 1. The copy of TI-OS's pipeline against TI-OS

```sh
cc -O2 -o replay replay.c ../../src/tipad.c
python3 check.py          # every session at 81 tick phases (128 us apart)
```

`sessions/` holds finger strokes recorded in Firebird (CX II, OS 6.4.0.74):
`cap` on a CapTIvate pad, `syn` on a Synaptics pad (Firebird with its HW flag
cleared), each with `NAME.cmds` (the emulator script: finger positions over
time, `lcdreg c10` where TI-OS's pointer was read from the LCD controller's
cursor register) and `NAME.json` (the pointer read there). `cap_s`/`syn_s` are
the strokes S1 to S3 nTune itself was run with in the emulator.

TI-OS's 10.254 ms tick can fall anywhere relative to a recording, so each
session is replayed at every tick phase; it matches at a phase when the copy
puts the pointer on TI-OS's pixel at every read. All sessions of one recording
batch were made from the same snapshot, so they share a phase: the check
reports the phases where all of them match. Result: CapTIvate 46 of 47 exact
at 8 common phases, the 47th (blind9) too with TI-OS's screen showing one move
a read late; Synaptics 47 of 47 exact at 9 common phases.

## 2. The reports nTune gives the copy

```sh
cc -O2 -o padsim padsim.c ../../src/tipad.c ../../src/padclock.c
./padsim strokes/S1.sc 20000 0 flag      # strokes, report period (us), Synaptics?, how nTune sees reports
```

TI-OS gets each touchpad report when the pad raises its interrupt. nTune
watches the same interrupt flag while its screen is up (TI-OS's driver does
not run then) (`flag`: looks every 0.15-0.25 ms between other work, now and
then a busy stretch without one; `flag-live`: sleeping until TI-OS's next
tick between frames, looking continuously once a touch has begun). If the
flag fails it polls the pad, rebuilding the reports with `padclock`
(`live-fast`: sleeping until TI-OS's next tick between frames, reading the
pad about every millisecond once a touch has begun, as nTune does then;
`frozen`: every 6-7 ms, as during USB playback; `live`: 2, 11, 10, 10, 8 ms,
once a frame, as nTune did before; `slow`: 2 to 32 ms).
`padsim` runs a stroke on a simulated pad (optional jitter of its report
clock, default 200 us), feeds TI-OS's pipeline the true reports and nTune's
copy the ones nTune would give it, on the same ticks, over every tick phase
and several look patterns. `same` is the share where nTune's steps are
TI-OS's exactly; `mix` the share of outcomes that would have to change for
nTune's mix of step sequences to be TI-OS's. `SHOW=1` lists the outcomes,
`DIFF=1` the cases that differ, `TAP=1` turns tapping to click on.
`strokes/random` has 24 random strokes.
