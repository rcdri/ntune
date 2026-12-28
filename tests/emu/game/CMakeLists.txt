cmake_minimum_required(VERSION 3.24)
project(game LANGUAGES C CXX ASM)
find_package(Ndless 0.1 CONFIG REQUIRED)
add_nspire_program(game SOURCES game.c NAME "game" LIBRARIES Ndless::SDL
    GENZEHN_FLAGS --240x320-support true --uses-lcd-blit true GC_SECTIONS)
set(S ${CMAKE_SOURCE_DIR}/../../../src)
add_nspire_program(usbgame SOURCES usbgame.c ${S}/usb_audio.c ${S}/hw.c ${S}/ostask.c NAME "usbgame"
    GENZEHN_FLAGS --240x320-support true --uses-lcd-blit true GC_SECTIONS)
target_include_directories(usbgame PRIVATE ${S})
