# TurtleBot Black Box (Pico 2 W)


FreeRTOS firmware for a Raspberry Pi Pico 2 W (RP2350) that rides on a TurtleBot3 Burger. It records the robot's state on a fixed schedule, detects faults with debounce and latching like a battery management system's diagnostic codes, saves the moments before each fault to flash, and replays recordings to test the firmware.

## Build

```sh
git submodule update --init
git -C lib/pico-sdk submodule update --init lib/tinyusb
git -C lib/FreeRTOS-Kernel submodule update --init portable/ThirdParty/Community-Supported-Ports

cmake -S firmware -B firmware/build -G Ninja
ninja -C firmware/build
```
