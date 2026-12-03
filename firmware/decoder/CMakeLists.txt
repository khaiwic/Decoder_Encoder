cmake_minimum_required(VERSION 3.12.0)

set(DTC_OVERLAY_FILE "${CMAKE_CURRENT_SOURCE_DIR}/app.overlay")

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(decoder)

set(CMAKE_C_ARCHIVE_CREATE "<CMAKE_AR> qcs <TARGET> <LINK_FLAGS> <OBJECTS>")
set(CMAKE_C_ARCHIVE_FINISH "<CMAKE_COMMAND> -E true")
set(CMAKE_ASM_ARCHIVE_CREATE "<CMAKE_AR> qcs <TARGET> <LINK_FLAGS> <OBJECTS>")
set(CMAKE_ASM_ARCHIVE_FINISH "<CMAKE_COMMAND> -E true")

target_include_directories(app PRIVATE
    src
    include
    include/control_panel
    include/rx
    include/hamming74_decoder
    include/huffman_decoder
    include/logger
)

target_sources(app PRIVATE
    src/main.c
    src/factory.c
    include/control_panel/control_panel.c
    include/rx/rx.c
    include/hamming74_decoder/hamming74_decoder.c
    include/huffman_decoder/huffman_decoder.c
    include/logger/logger.c
)
