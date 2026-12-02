cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_STANDARD 11)

project(lcdspi
        VERSION 0.0.2
        DESCRIPTION "Text and drawing (gfx/) with the PicoCalc's ILI9488 driver."
        )

add_library(lcdspi INTERFACE)

target_sources(lcdspi INTERFACE
        ${CMAKE_CURRENT_LIST_DIR}/../gfx/gfx.c
        ${CMAKE_CURRENT_LIST_DIR}/../drivers/display/ili9488_picocalc.c
        )

target_link_libraries(lcdspi INTERFACE  pico_stdlib hardware_spi)

target_include_directories(lcdspi INTERFACE ${CMAKE_CURRENT_LIST_DIR} ${CMAKE_CURRENT_LIST_DIR}/../gfx)
