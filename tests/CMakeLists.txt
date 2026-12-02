cmake_minimum_required(VERSION 3.13)

# Standalone host-native test project for the AI protocol core.  It does not
# require the Pico SDK; run it directly:
#
#   cmake -S tests -B build-tests
#   cmake --build build-tests
#   ctest --test-dir build-tests --output-on-failure

project(coyote_ai_tests C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()

set(COYOTE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")

# Lua, from the lua/ submodule: the scripting the device offers.
include("${COYOTE_ROOT}/script/lua_sources.cmake")
add_library(coyote_lua STATIC ${COYOTE_LUA_SOURCES})
target_include_directories(coyote_lua PUBLIC "${COYOTE_ROOT}/lua")
target_compile_definitions(coyote_lua PUBLIC LUAI_MAXCCALLS=40)
target_link_libraries(coyote_lua PUBLIC m)

add_library(coyote_ai STATIC
    "${COYOTE_ROOT}/ai/ai_config.c"
    "${COYOTE_ROOT}/ai/config_store.c"
    "${COYOTE_ROOT}/ai/conv_store.c"
    "${COYOTE_ROOT}/ai/json_stream.c"
    "${COYOTE_ROOT}/net/http_parser.c"
    "${COYOTE_ROOT}/ai/ollama_provider.c"
    "${COYOTE_ROOT}/ai/sse_provider.c"
    "${COYOTE_ROOT}/ai/openai_compat.c"
    "${COYOTE_ROOT}/ai/deepseek_provider.c"
    "${COYOTE_ROOT}/ai/cloud_provider.c"
    "${COYOTE_ROOT}/ai/chat_model.c"
    "${COYOTE_ROOT}/ai/chat_request.c"
    "${COYOTE_ROOT}/ai/chat_settings.c"
    "${COYOTE_ROOT}/ai/chat_layout.c"
    "${COYOTE_ROOT}/net/http_stream.c"
    "${COYOTE_ROOT}/net/wifi_manager.c"
    "${COYOTE_ROOT}/net/wifi_scan.c"
    "${COYOTE_ROOT}/time/time_sync.c"
    "${COYOTE_ROOT}/net/tls/tls_trust.c"
    "${COYOTE_ROOT}/storage/export.c"
    "${COYOTE_ROOT}/storage/file_store.c"
    # The card as a USB disk: its own module, and the tests that drive it with
    # a card that is a buffer.
    "${COYOTE_ROOT}/storage/usb_disk.c"
    "${COYOTE_ROOT}/storage/screenshot.c"
    "${COYOTE_ROOT}/bt/bt_hid_keycode.c"
    "${COYOTE_ROOT}/bt/bt_name.c"
    "${COYOTE_ROOT}/editor/text_edit.c"
    "${COYOTE_ROOT}/calc/calc_vars.c"
    "${COYOTE_ROOT}/script/script.c"
    "${COYOTE_ROOT}/script/script_capture.c"
    "${COYOTE_ROOT}/script/console.c"
    "${COYOTE_ROOT}/agent/agent_tools.c"
)
# The store's rename goes through a test double so the tests can fail it and
# imitate FAT, which will not rename over an existing file.
set_source_files_properties("${COYOTE_ROOT}/storage/file_store.c" PROPERTIES
    COMPILE_DEFINITIONS "rename=file_store_test_rename")
target_include_directories(coyote_ai PUBLIC "${COYOTE_ROOT}" "${COYOTE_ROOT}/pico-vfs/include")
target_link_libraries(coyote_ai PUBLIC coyote_lua)
target_compile_options(coyote_ai PRIVATE -Wall -Wextra -Werror)

# The firmware's menus, built unmodified against fake hardware headers so the
# tests can drive them with scripted keys.  chat_mode.c's configuration store
# is swapped for a test double: the real one would write to /coyote.
add_library(coyote_ui STATIC
    "${COYOTE_ROOT}/UI/ui.c"
    "${COYOTE_ROOT}/UI/chat_mode.c"
    "${COYOTE_ROOT}/tinyexpr/tinyexpr.c"
)
set_source_files_properties("${COYOTE_ROOT}/UI/chat_mode.c" PROPERTIES
    COMPILE_DEFINITIONS "config_store_load=chat_mode_test_load;config_store_save=chat_mode_test_save")
target_include_directories(coyote_ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/fakes" "${COYOTE_ROOT}")
target_link_libraries(coyote_ui PUBLIC coyote_ai m)

enable_testing()

add_executable(coyote_ai_tests
    test_main.c
    test_json_stream.c
    test_http_parser.c
    test_ollama_provider.c
    test_deepseek_provider.c
    test_openai_compat.c
    test_cloud_provider.c
    test_http_tls.c
    test_tls_trust.c
    test_chat_model.c
    test_chat_request.c
    test_chat_settings.c
    test_chat_layout.c
    test_ai_config.c
    test_config_store.c
    test_conv_store.c
    test_http_stream.c
    test_screenshot.c
    test_wifi_scan.c
    test_time_sync.c
    test_mode_menu.c
    test_usb_disk.c
    test_bt_hid_keycode.c
    test_bt_name.c
    test_text_edit.c
    test_calc_vars.c
    test_script.c
    test_console.c
    test_agent_tools.c
)
target_link_libraries(coyote_ai_tests PRIVATE coyote_ui coyote_ai)
target_compile_options(coyote_ai_tests PRIVATE -Wall -Wextra -Werror)

add_test(NAME coyote_ai_tests COMMAND coyote_ai_tests)
