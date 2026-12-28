#!/bin/sh
# run.sh [ROUNDS]: the PC tests; ROUNDS: damaged files per kind (3000)
H=$(cd "$(dirname "$0")" && pwd); W=${NTUNE_WORK:-/tmp/ntune-tests}/pc; N=${1:-3000}; mkdir -p "$W/fz/a"; bad=0
# mem.c finds its place by the address of a frame, so the locals have to stay on the stack
export ASAN_OPTIONS=detect_leaks=1:allocator_may_return_null=1:max_allocation_size_mb=40:detect_stack_use_after_return=0 UBSAN_OPTIONS=print_stacktrace=1
gcc -Wall -fsanitize=address,undefined -o "$W/corner_unit" "$H/corner_unit.c" "$H/../../src/corner.c" && "$W/corner_unit" || bad=1
S="$H/../../src"; gcc -m32 -g -O1 -w -fsanitize=address,undefined -fno-sanitize-recover=undefined -I"$S" -I"$H/inc" -o "$W/queue" "$H/queue.c" "$S/keep.c" -lm || exit 1
"$W/queue" "$((N / 5))" "$(date +%s)" || { echo "queue: FAILED"; bad=1; }
rm -rf "$W/obj"; sh "$H/build.sh" "$W" library library.c || exit 1
python3 "$H/library.py" "$W/library" "$W/lib" || bad=1
sh "$H/build.sh" "$W" cover cover.c && sh "$H/build.sh" "$W" fuzz fuzz.c || exit 1
python3 "$H/covers.py" "$W/cover" "$W/cv" || bad=1
sh "$H/build.sh" "$W" seek seek.c && { [ -f "$W/long/variable.flac" ] || python3 "$H/mkseek.py" "$W/long"; } || exit 1
ASAN_OPTIONS=$ASAN_OPTIONS:max_allocation_size_mb=400 "$W/seek" 300 "$W"/long/* && echo "seeking: all right" || { echo "seeking: FAILED"; bad=1; }
[ -f "$W/seeds/long.flac" ] || python3 "$H/mkseeds.py" "$W/seeds" || exit 1
gcc -m32 -g -O1 -fno-omit-frame-pointer -w -fsanitize=address,undefined -fno-sanitize-recover=undefined -I"$H/../../src" -I"$H/inc" -o "$W/usbparse" "$H/usbparse.c" || exit 1
"$W/usbparse" 500000 "$(date +%s)" && echo "USB descriptors: all right" || { echo "USB descriptors: FAILED"; bad=1; }
sh "$H/build.sh" "$W" oom oom.c || exit 1
set --; for x in ogg opus flac mp3 wav jpg png; do for f in "$W"/seeds/*.$x; do case $f in *long*) ;; *) set -- "$@" "$f"; break;; esac; done; done
"$W/oom" "$@" && echo "refused memory: all right" || { echo "refused memory: FAILED"; bad=1; }
for k in mp3 "flac wav" "ogg opus" "jpg png"; do
  set --; for x in $k; do set -- "$@" "$W"/seeds/*.$x; done
  seed=$(date +%s); "$W/fuzz" "$N" "$seed" "$W/fz" "$@" > "$W/fuzz.log" 2>&1 && echo "damaged $k: $(tail -1 "$W/fuzz.log")" || { bad=1; echo "damaged $k, seed $seed: FAILED, see $W/fuzz.log and $W/fz"; }
done
[ $bad = 0 ] && echo "PC tests: all passed" || { echo "PC tests: FAILED"; exit 1; }
