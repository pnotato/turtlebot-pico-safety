cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico2_w CACHE STRING "Board type")
set(PICO_PLATFORM rp2350-arm-s CACHE STRING "Platform")

if (NOT DEFINED PICO_SDK_PATH AND NOT DEFINED ENV{PICO_SDK_PATH})
    set(PICO_SDK_PATH ${CMAKE_CURRENT_LIST_DIR}/../lib/pico-sdk)
endif()
if (NOT DEFINED FREERTOS_KERNEL_PATH AND NOT DEFINED ENV{FREERTOS_KERNEL_PATH})
    set(FREERTOS_KERNEL_PATH ${CMAKE_CURRENT_LIST_DIR}/../lib/FreeRTOS-Kernel)
endif()

include(pico_sdk_import.cmake)
include(FreeRTOS_Kernel_import.cmake)

project(blackbox C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

set(BB_SOURCES
    src/main.c
    src/crc16.c
    src/link.c
    src/proto.c
    src/ringbuf.c
    src/temp_adc.c
    src/wdog.c
)
add_executable(blackbox ${BB_SOURCES})

target_include_directories(blackbox PRIVATE include)

set_source_files_properties(${BB_SOURCES} PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra;-Werror")

target_link_libraries(blackbox PRIVATE
    pico_stdlib
    FreeRTOS-Kernel-Static
)

target_compile_definitions(blackbox PRIVATE
    configNUMBER_OF_CORES=1
    PICO_STDIO_DEFAULT_CRLF=0
    PICO_STDIO_USB_STDOUT_TIMEOUT_US=50000
)

pico_enable_stdio_usb(blackbox 1)
pico_enable_stdio_uart(blackbox 0)

pico_add_extra_outputs(blackbox)
