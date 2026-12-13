cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico2_w CACHE STRING "Board type")
set(PICO_PLATFORM rp2350-arm-s CACHE STRING "Platform")
set(PICO_SDK_PATH ${CMAKE_CURRENT_LIST_DIR}/../lib/pico-sdk)

include(pico_sdk_import.cmake)

project(blackbox C CXX ASM)
pico_sdk_init()

add_executable(blackbox src/main.c)
target_link_libraries(blackbox pico_stdlib pico_cyw43_arch_none)
pico_enable_stdio_usb(blackbox 1)
pico_enable_stdio_uart(blackbox 0)
pico_add_extra_outputs(blackbox)   # builds blackbox.uf2
