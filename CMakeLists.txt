cmake_minimum_required(VERSION 3.24)
project(ntune LANGUAGES C CXX ASM)
find_package(Ndless 0.1 CONFIG REQUIRED)
set(MAD src/mad/bit.c src/mad/fixed.c src/mad/frame.c src/mad/huffman.c src/mad/layer12.c src/mad/layer3.c
        src/mad/stream.c src/mad/synth.c src/mad/timer.c)
set(NTUNE_SRC src/main.c src/mem.c src/hw.c src/usb_audio.c src/decoder.c src/tags.c src/library.c src/player.c src/keep.c
            src/gfx.c src/art.c src/ui.c src/bg.c src/native.c src/ostask.c src/osmap.c src/ospower.c src/osptr.c src/ownptr.c src/corner.c src/trace.c src/tipad.c src/padclock.c
            src/resident.c src/resident_gate.S src/reopen.c src/reopen_gate.S)
file(GLOB NTUNE_HDR ${CMAKE_SOURCE_DIR}/src/*.h)
list(TRANSFORM NTUNE_SRC PREPEND ${CMAKE_SOURCE_DIR}/ OUTPUT_VARIABLE NTUNE_ABS)
set(BUILD_ID_H ${CMAKE_BINARY_DIR}/gen/build_id.h)
add_custom_command(OUTPUT ${BUILD_ID_H}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/gen
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/build_id.py ${BUILD_ID_H} ${NTUNE_ABS} ${NTUNE_HDR}
    DEPENDS ${NTUNE_ABS} ${NTUNE_HDR} ${CMAKE_SOURCE_DIR}/tools/build_id.py VERBATIM)
add_nspire_program(ntune
    SOURCES ${NTUNE_SRC} ${BUILD_ID_H} ${MAD}
    NAME "nTune"
    AUTHOR "rcdri"
    GENZEHN_FLAGS --240x320-support true --uses-lcd-blit true
    GC_SECTIONS)
target_compile_options(ntune PRIVATE -marm -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
set_source_files_properties(${MAD} src/art.c src/decoder.c PROPERTIES COMPILE_OPTIONS "-w")
target_compile_definitions(ntune PRIVATE HAVE_CONFIG_H)
target_include_directories(ntune PRIVATE src src/mad ${CMAKE_BINARY_DIR}/gen)

# ---- Ogg Vorbis and Opus: libogg, Tremor (integer Vorbis), libopus (fixed point) and
# opusfile, all BSD licensed. Each is its own library so libmad's HAVE_CONFIG_H and
# nTune's warning flags stay out of them; Ndless::sdk supplies -mcpu=arm926ej-s -marm.
set(V ${CMAKE_SOURCE_DIR}/src/vendor)
function(ntune_codec name)
    add_library(${name} STATIC ${ARGN})
    target_link_libraries(${name} PRIVATE Ndless::sdk)
    target_compile_options(${name} PRIVATE -O2 -ffunction-sections -fdata-sections -w)
endfunction()

ntune_codec(ntune_ogg ${V}/ogg/framing.c ${V}/ogg/bitwise.c)
target_include_directories(ntune_ogg PUBLIC ${V}/ogg/include)

file(STRINGS ${V}/opus/SOURCES.txt OPUS_SRC)
list(TRANSFORM OPUS_SRC PREPEND ${V}/opus/)
ntune_codec(ntune_opus ${OPUS_SRC})
# ARMv5E inline assembly (SMULWB and friends); NONTHREADSAFE_PSEUDOSTACK keeps the big
# scratch arrays off the audio task's 32 KB stack (only one thread ever decodes)
target_compile_definitions(ntune_opus PRIVATE OPUS_BUILD FIXED_POINT DISABLE_FLOAT_API NONTHREADSAFE_PSEUDOSTACK
                                              OPUS_ARM_INLINE_ASM OPUS_ARM_INLINE_EDSP)
target_include_directories(ntune_opus PUBLIC ${V}/opus/include
                           PRIVATE ${V}/opus ${V}/opus/celt ${V}/opus/silk ${V}/opus/silk/fixed ${V}/opus/dnn)

set(TREMOR block codebook floor0 floor1 info mapping0 mdct registry res012 sharedbook synthesis vorbisfile window)
list(TRANSFORM TREMOR PREPEND ${V}/tremor/)
list(TRANSFORM TREMOR APPEND .c)
ntune_codec(ntune_tremor ${TREMOR})
target_compile_definitions(ntune_tremor PRIVATE _ARM_ASSEM_)
target_include_directories(ntune_tremor PRIVATE ${V}/tremor)
target_link_libraries(ntune_tremor PUBLIC ntune_ogg)

ntune_codec(ntune_opusfile ${V}/opusfile/info.c ${V}/opusfile/internal.c ${V}/opusfile/opusfile.c ${V}/opusfile/stream.c)
target_compile_definitions(ntune_opusfile PRIVATE OP_FIXED_POINT OP_DISABLE_FLOAT_API)
target_include_directories(ntune_opusfile PRIVATE ${V}/opusfile)
target_link_libraries(ntune_opusfile PUBLIC ntune_opus ntune_ogg)

target_link_libraries(ntune PRIVATE ntune_opusfile ntune_tremor m)
# every use of these, in the codecs and newlib too, goes through src/native.c
foreach(f malloc free realloc calloc _malloc_r _free_r _realloc_r _calloc_r _open _close _read _write _lseek _stat
          mkdir nuc_opendir nuc_readdir nuc_closedir __sfp)
    target_link_options(ntune PRIVATE -Wl,--wrap=${f})
endforeach()
