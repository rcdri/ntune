# layer_program(TARGET): links nLayer into a program made with add_nspire_program().
include_guard(GLOBAL)
set(NLAYER_DIR ${CMAKE_CURRENT_LIST_DIR}/..)

add_library(nlayer OBJECT ${NLAYER_DIR}/src/layer.c ${NLAYER_DIR}/src/hub.c ${NLAYER_DIR}/src/tios.c ${NLAYER_DIR}/src/direct.c ${NLAYER_DIR}/src/extra.c
    ${NLAYER_DIR}/src/screen.c ${NLAYER_DIR}/src/pointer.c ${NLAYER_DIR}/src/draw.c
    ${NLAYER_DIR}/src/font_small.c ${NLAYER_DIR}/src/font_medium.c ${NLAYER_DIR}/src/font_large.c)
target_include_directories(nlayer PUBLIC ${NLAYER_DIR}/include PRIVATE ${NLAYER_DIR}/src)
target_link_libraries(nlayer PUBLIC Ndless::sdk)
target_compile_options(nlayer PRIVATE -marm -O2 -ffunction-sections -fdata-sections -Wall -Wextra -Wno-missing-field-initializers)
# the hub is copied as one piece: everything in its order, and nothing that the compiler would call by itself
set_source_files_properties(${NLAYER_DIR}/src/hub.c TARGET_DIRECTORY nlayer PROPERTIES COMPILE_OPTIONS
    "-ffreestanding;-fno-toplevel-reorder;-fno-tree-loop-distribute-patterns;-fno-ipa-icf;-fno-stack-protector;-fno-jump-tables")

function(layer_program target)
    target_sources(${target} PRIVATE $<TARGET_OBJECTS:nlayer>)
    target_include_directories(${target} PRIVATE ${NLAYER_DIR}/include)
    foreach(f malloc free realloc calloc _malloc_r _free_r _realloc_r _calloc_r _open _close _read _write _lseek _stat
              mkdir rename remove rmdir nuc_opendir nuc_readdir nuc_closedir __sfp)
        target_link_options(${target} PRIVATE -Wl,--wrap=${f})
    endforeach()
    target_link_libraries(${target} PRIVATE m)
    find_program(NLAYER_READELF NAMES ${CMAKE_READELF} arm-none-eabi-readelf)
    add_custom_target(${target}_check_hub ALL COMMAND ${Python3_EXECUTABLE} ${NLAYER_DIR}/tools/check_hub.py ${NLAYER_READELF} $<FILTER:$<TARGET_OBJECTS:nlayer>,INCLUDE,hub\\.c>
        VERBATIM COMMAND_EXPAND_LISTS)
endfunction()
