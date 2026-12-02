cmake_minimum_required(VERSION 3.13)

include(pico_sdk_import.cmake)

project(coyote C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

include_directories(
  ${CMAKE_CURRENT_LIST_DIR}
)

add_subdirectory(i2ckbd)
add_subdirectory(lcdspi)
add_subdirectory(pwm_sound)
add_subdirectory(pico-vfs)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/rp2040-psram rp2040-psram)

# The AI stack is most of the firmware but not all of it: the calculator, the
# editor and the USB disk mode stand on their own.  With -DCOYOTE_NO_AI=ON the
# chat sources are left out, which is what makes a build fit an RP2040.
option(COYOTE_NO_AI "Build without the AI stack: calculator, editor and USB disk only" OFF)

set(COYOTE_SOURCES
	main.c
        # The PicoCalc's half of platform/platform.h.
        platform/pico/pico_platform.c
        platform/pico/pico_storage.c
        UI/ui.c
        UI/chat_mode.c
        editor/text_mode.c
        editor/text_edit.c
        calc/calc_vars.c
        script/script.c
        script/script_mode.c
        keyboard_definition.h
        tinyexpr/tinyexpr.c
        config.h
        ai/ai_config.c
        ai/config_store.c
        ai/conv_store.c
        ai/json_stream.c
        net/http_parser.c
        ai/ollama_provider.c
        ai/sse_provider.c
        ai/openai_compat.c
        ai/deepseek_provider.c
        ai/claude_provider.c
        ai/gemini_provider.c
        ai/cloud_provider.c
        ai/chat_model.c
        ai/chat_request.c
        ai/chat_settings.c
        ai/chat_layout.c
        net/wifi_manager.c
        net/wifi_scan.c
        time/time_sync.c
        time/time_service.c
        net/http_stream.c
        services/app_services.c
        storage/export.c
        storage/file_store.c
        storage/screenshot.c
        storage/usb_disk.c
        # The card as a USB disk: descriptors and the mass-storage glue.
        usb/usb_descriptors.c
        usb/usb_msc.c
)

if (COYOTE_NO_AI)
    list(REMOVE_ITEM COYOTE_SOURCES
        UI/chat_mode.c
        ai/ai_config.c
        ai/config_store.c
        ai/conv_store.c
        ai/json_stream.c
        net/http_parser.c
        ai/ollama_provider.c
        ai/sse_provider.c
        ai/openai_compat.c
        ai/deepseek_provider.c
        ai/claude_provider.c
        ai/gemini_provider.c
        ai/cloud_provider.c
        ai/chat_model.c
        ai/chat_request.c
        ai/chat_settings.c
        ai/chat_layout.c
        net/wifi_manager.c
        net/wifi_scan.c
        net/http_stream.c
        services/app_services.c
        time/time_sync.c
        time/time_service.c
        storage/export.c
    )
    # The few entry points the rest of the firmware calls into, doing nothing.
    list(APPEND COYOTE_SOURCES stubs/no_ai_stubs.c)
endif()

add_executable(coyote ${COYOTE_SOURCES})

# Lua, for scripts (the lua/ submodule; see script/lua_sources.cmake for the
# parts used).  Its recursion limit is lowered for the small stack.
include(${CMAKE_CURRENT_LIST_DIR}/script/lua_sources.cmake)
target_sources(coyote PRIVATE ${COYOTE_LUA_SOURCES})
target_include_directories(coyote PRIVATE ${CMAKE_CURRENT_LIST_DIR}/lua)
target_compile_definitions(coyote PRIVATE LUAI_MAXCCALLS=40)
set_source_files_properties(${COYOTE_LUA_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")

if (PICO_CYW43_SUPPORTED)
    target_sources(coyote PRIVATE
        bt/bt_hid.c
        bt/bt_hid_pico.c
        bt/bt_name.c
        bt/bt_hid_keycode.c
    )
    target_compile_definitions(coyote PRIVATE COYOTE_HAS_BT=1)
    if (COYOTE_NO_AI)
        target_sources(coyote PRIVATE services/app_services.c)
    endif()
    target_include_directories(coyote PRIVATE ${CMAKE_CURRENT_LIST_DIR}/bt)
    target_link_libraries(coyote PRIVATE
        pico_btstack_ble
        pico_btstack_cyw43
        pico_btstack_flash_bank
        pico_btstack_run_loop_async_context
    )
    pico_btstack_make_gatt_header(coyote PRIVATE ${CMAKE_CURRENT_LIST_DIR}/bt/bt_hid_keyboard.gatt)
endif()

if (COYOTE_NO_AI)
    target_compile_definitions(coyote PRIVATE COYOTE_NO_AI=1)
endif()

##picocalc spi0
target_compile_definitions(coyote PRIVATE
    PSRAM_MUTEX=1
    #PSRAM_SPINLOCK=0
    PSRAM_ASYNC=0
    PSRAM_PIN_CS=20
    PSRAM_PIN_SCK=21
    PSRAM_PIN_MOSI=2
    PSRAM_PIN_MISO=3
)

target_link_libraries(coyote PRIVATE
    pico_stdlib
    hardware_flash
    hardware_irq
    hardware_adc
    hardware_pwm
    hardware_i2c
    hardware_spi
    hardware_dma
    hardware_exception
	hardware_pio
    pico_multicore
    # The USB disk's serial number is the board's id.  The Wi-Fi libraries pull
    # this in for their own reasons; a board without the radio does not, so it
    # is asked for here.
    pico_unique_id
	i2ckbd
	lcdspi
    rp2040-psram
	pwm_sound
    blockdevice_sd
    filesystem_fat
    filesystem_vfs
	)

## Wi-Fi + lwIP (Pico W / Pico 2 W).  The lwip_poll arch keeps everything on
## the main loop; it must not be combined with pico_cyw43_arch_none.  Boards
## without a CYW43 radio still build, with networking compiled out.
if (TARGET pico_cyw43_arch_lwip_poll)
    # lwIP needs an lwipopts.h on the include path.  It is generated here so
    # the options live next to the libraries they configure.
    set(COYOTE_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
    file(WRITE ${COYOTE_GENERATED_DIR}/lwipopts.h.in [=[
#ifndef COYOTE_LWIPOPTS_H
#define COYOTE_LWIPOPTS_H

/* Generated by CMakeLists.txt; edit it there. */

/* Bare-metal, raw API only: no sockets, no netconn, no OS. */
#define NO_SYS                      1
#define LWIP_SOCKET                 0
#define LWIP_NETCONN                0

/* lwIP allocates from its own fixed pools, never the C heap.  The heap also
 * serves mbedTLS (net/tls/mbedtls_config.h): a TLS connection needs about 50 KB
 * at the peak of its handshake, most of it the 16 KB record buffer, the
 * parsed certificates and the RSA arithmetic. */
#define MEM_LIBC_MALLOC             0
#define MEM_ALIGNMENT               4
#define MEM_SIZE                    (96 * 1024)
#define MEMP_NUM_TCP_PCB            2
#define MEMP_NUM_TCP_SEG            16
#define MEMP_NUM_ARP_QUEUE          8
/* DHCP, DNS (one per lookup in flight) and SNTP each hold a UDP PCB. */
#define MEMP_NUM_UDP_PCB            6
/* The SNTP client keeps up to two timers of its own. */
#define MEMP_NUM_SYS_TIMEOUT        (LWIP_NUM_SYS_TIMEOUT_INTERNAL + 2)
#define PBUF_POOL_SIZE              24

#define LWIP_ARP                    1
#define LWIP_ETHERNET               1
#define LWIP_ICMP                   1
#define LWIP_RAW                    0
#define LWIP_IPV4                   1
#define LWIP_TCP                    1
#define LWIP_UDP                    1
#define LWIP_DHCP                   1
#define LWIP_DNS                    1
/* Resolve *.local names (a common way to name the chat host) with one-shot
 * multicast DNS queries. */
#define LWIP_DNS_SUPPORT_MDNS_QUERIES 1

#define TCP_MSS                     1460
/* At least one full TLS record (16384 bytes), which is only acknowledged to
 * the peer once it has all arrived and been decrypted. */
#define TCP_WND                     (12 * TCP_MSS)
#define TCP_SND_BUF                 (2 * TCP_MSS)
#define TCP_SND_QUEUELEN            ((4 * (TCP_SND_BUF) + (TCP_MSS - 1)) / (TCP_MSS))
#define LWIP_TCP_KEEPALIVE          1

#define LWIP_NETIF_STATUS_CALLBACK  1
#define LWIP_NETIF_LINK_CALLBACK    1
#define LWIP_NETIF_HOSTNAME         1
#define LWIP_NETIF_TX_SINGLE_PBUF   1
#define DHCP_DOES_ARP_CHECK         0
#define LWIP_DHCP_DOES_ACD_CHECK    0
#define LWIP_CHKSUM_ALGORITHM       3

/* TLS for the DeepSeek provider: lwIP's altcp layer over mbedTLS.  The peer's
 * certificate must verify; lwIP's default would only ask for one.
 * services/app_services.c refuses to build if this is weakened. */
#define LWIP_ALTCP                  1
#define LWIP_ALTCP_TLS              1
#define LWIP_ALTCP_TLS_MBEDTLS      1
#define ALTCP_MBEDTLS_AUTHMODE      MBEDTLS_SSL_VERIFY_REQUIRED

/* SNTP client (time/time_service.c): look the server up by name, ask as soon as
 * it is started and then hourly, and only accept an answer from the address
 * that was asked. */
#define SNTP_SERVER_DNS             1
#define SNTP_STARTUP_DELAY          0
#define SNTP_UPDATE_DELAY           3600000
#define SNTP_CHECK_RESPONSE         1
#ifndef __ASSEMBLER__
#include <stdint.h>
void time_service_on_sntp(uint32_t epoch);
#endif
#define SNTP_SET_SYSTEM_TIME(sec)   time_service_on_sntp(sec)

#define MEM_STATS                   0
#define SYS_STATS                   0
#define MEMP_STATS                  0
#define LINK_STATS                  0
#define LWIP_STATS                  0

#endif
]=])
    # Copy only when the content changes so reconfiguring does not rebuild lwIP.
    configure_file(${COYOTE_GENERATED_DIR}/lwipopts.h.in ${COYOTE_GENERATED_DIR}/lwipopts.h COPYONLY)
    # net/tls/ holds mbedtls_config.h, which the SDK's mbedTLS build looks up by name.
    target_include_directories(coyote PRIVATE ${COYOTE_GENERATED_DIR} ${CMAKE_CURRENT_LIST_DIR}/net/tls)
    target_sources(coyote PRIVATE net/tls/tls_trust.c net/tls/tls_clock.c)
    target_compile_definitions(coyote PRIVATE COYOTE_HAS_WIFI=1)
    target_link_libraries(coyote PRIVATE pico_cyw43_arch_lwip_poll pico_lwip_sntp pico_lwip_mbedtls pico_mbedtls)
else()
    message(WARNING "PICO_BOARD has no CYW43 radio: building without Wi-Fi (use -DPICO_BOARD=pico2_w)")
endif()


pico_enable_stdio_usb(coyote 0)
pico_enable_stdio_uart(coyote 1)

# The USB disk mode runs TinyUSB itself, so the device stack is linked in and
# usb/ holds tusb_config.h, which TinyUSB looks up by name.
target_include_directories(coyote PRIVATE ${CMAKE_CURRENT_LIST_DIR}/usb)
target_link_libraries(coyote PRIVATE tinyusb_device)

pico_add_extra_outputs(coyote)
