# The shared firmware, built for the ESP32-S3 without the AI stack
# (milestone 1: calculator and editor).
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)

idf_component_register(
    SRCS
        # shared
        ${ROOT}/main.c
        ${ROOT}/UI/ui.c
        ${ROOT}/editor/text_mode.c
        ${ROOT}/editor/text_edit.c
        ${ROOT}/calc/calc_vars.c
        ${ROOT}/script/script.c
        ${ROOT}/script/script_mode.c
        ${ROOT}/script/script_capture.c
        ${ROOT}/script/console.c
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

target_compile_definitions(${COMPONENT_LIB} PRIVATE COYOTE_NO_AI=1 LUAI_MAXCCALLS=40)

# Lua, for scripts (the lua/ submodule; see script/lua_sources.cmake for the parts used).
include(${ROOT}/script/lua_sources.cmake)
target_sources(${COMPONENT_LIB} PRIVATE ${COYOTE_LUA_SOURCES})
target_include_directories(${COMPONENT_LIB} PRIVATE ${ROOT}/lua)
set_source_files_properties(${COYOTE_LUA_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")
# tinyexpr is upstream code: its warnings are not ours to fix.
set_source_files_properties(${ROOT}/tinyexpr/tinyexpr.c PROPERTIES COMPILE_OPTIONS "-w")
