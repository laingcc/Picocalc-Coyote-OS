# The shared firmware, built for the ESP32-S3 without the AI stack
# (milestone 1: calculator and editor; see docs/plans/2026-11-30-esp32-port.md).
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)

idf_component_register(
    SRCS
        # shared
        ${ROOT}/main.c
        ${ROOT}/UI/ui.c
        ${ROOT}/text_mode.c
        ${ROOT}/tinyexpr/tinyexpr.c
        ${ROOT}/storage/file_store.c
        ${ROOT}/storage/screenshot.c
        ${ROOT}/stubs/no_ai_stubs.c
        ${ROOT}/gfx/gfx.c
        ${ROOT}/drivers/display/ssd1680.c
        # this board
        esp32_platform.c
        esp32_storage.c
        display_bus_esp32.c
        keyboard_zq4400.c
        sound_none.c
    INCLUDE_DIRS
        ${ROOT}
        ${ROOT}/lcdspi
        .
    REQUIRES
        driver esp_driver_spi esp_driver_gpio esp_timer fatfs wear_levelling vfs
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE COYOTE_NO_AI=1)
# tinyexpr is upstream code: its warnings are not ours to fix.
set_source_files_properties(${ROOT}/tinyexpr/tinyexpr.c PROPERTIES COMPILE_OPTIONS "-w")
