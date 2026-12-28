#!/bin/sh
# build.sh WORKDIR OUT MAIN.c: nTune's parsers and decoders as a 32-bit PC program with address and undefined-behaviour checks
H=$(cd "$(dirname "$0")" && pwd); S=$H/../../src; V=$S/vendor; W=$1; O=$2; M=$3
SAN="-fsanitize=address,undefined -fno-sanitize=shift,signed-integer-overflow -fno-sanitize-recover=undefined"
F="-m32 -g -O1 -fno-omit-frame-pointer -w $SAN -I$S -I$S/mad -I$H/inc"
mkdir -p "$W/obj"
[ -f "$W/obj/libvendor.a" ] || {
  c() { o=$1; f=$2; shift 2; gcc $F "$@" -c "$f" -o "$W/obj/$o.o" || exit 1; }
  for f in "$S"/mad/*.c; do c mad_$(basename "$f" .c) "$f" -DHAVE_CONFIG_H; done
  for f in framing bitwise; do c ogg_$f "$V/ogg/$f.c" -I"$V/ogg/include"; done
  for f in block codebook floor0 floor1 info mapping0 mdct registry res012 sharedbook synthesis vorbisfile window; do c tr_$f "$V/tremor/$f.c" -I"$V/ogg/include" -I"$V/tremor"; done
  for f in info internal opusfile stream; do c of_$f "$V/opusfile/$f.c" -DOP_FIXED_POINT -DOP_DISABLE_FLOAT_API -I"$V/ogg/include" -I"$V/opus/include" -I"$V/opusfile"; done
  for f in $(cat "$V/opus/SOURCES.txt"); do c op_$(echo $f | tr '/' '_') "$V/opus/$f" -DOPUS_BUILD -DFIXED_POINT -DDISABLE_FLOAT_API -DVAR_ARRAYS -I"$V/opus" -I"$V/opus/include" -I"$V/opus/celt" -I"$V/opus/silk" -I"$V/opus/silk/fixed" -I"$V/opus/dnn"; done
  ar rcs "$W/obj/libvendor.a" "$W"/obj/*.o; }
case $M in library.c) X="$S/library.c $S/keep.c";; *) X=;; esac
case $M in seek.c) W1="-Wl,--wrap=fread,--wrap=fseek";; oom.c) W1="-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=strdup";; *) W1=;; esac
gcc $F $W1 -DHAVE_CONFIG_H -I"$V/ogg/include" -I"$V/opus/include" -I"$V/opusfile" -I"$V/tremor" -o "$W/$O" "$H/$M" "$H/stub.c" "$S/mem.c" "$S/tags.c" "$S/decoder.c" "$S/art.c" $X "$W/obj/libvendor.a" -lm
