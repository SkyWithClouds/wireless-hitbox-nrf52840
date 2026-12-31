cmake_minimum_required(VERSION 3.20)
project(hitbox_radio C)
set(CMAKE_C_STANDARD 11)
set(mdk ${CMAKE_CURRENT_SOURCE_DIR}/../deps/nrfx/bsp/stable/mdk/nrf52/nrf52840)
set(rf_src ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/nrf52840_rf/src)
function(radio_target target role)
add_executable(${target} ${ARGN} ${rf_src}/pairing.c)
target_include_directories(${target} PRIVATE ${rf_src} ${mdk} ../deps/cmsis/CMSIS/Core/Include ../common)
target_compile_definitions(${target} PRIVATE ${role} NRF52840_XXAA)
target_compile_options(${target} PRIVATE -fstack-usage -mcpu=cortex-m4 -mthumb -Os -ffreestanding -Wall -Wextra)
target_link_options(${target} PRIVATE -mcpu=cortex-m4 -mthumb -nostartfiles -T${CMAKE_CURRENT_SOURCE_DIR}/supermini.ld --specs=nosys.specs)

endfunction()
radio_target(v2_rx_nrf52840_bridge.elf ROLE_RX_BRIDGE bridge.c ${rf_src}/config_channel.c)
include(../tools/tx_board.cmake)
radio_target(v2_tx_nrf52840.elf ROLE_TX_INTEGRATED ${rf_src}/tx.c ${rf_src}/tx_io.c
  ${rf_src}/config.c ${rf_src}/ui.c)
target_include_directories(v2_tx_nrf52840.elf PRIVATE ${tx_board_dir})

option(TX_UNIVERSAL "Build WebHID TX" OFF)
if(TX_UNIVERSAL)
set(tinyusb ${CMAKE_CURRENT_SOURCE_DIR}/../deps/tinyusb)
if(NOT EXISTS "${tinyusb}/src/portable/nordic/nrf5x/dcd_nrf5x.c")
  message(FATAL_ERROR "TinyUSB 0.19.0 must be checked out at deps/tinyusb")
endif()
add_executable(v2_tx_nrf52840_universal.elf
  ${rf_src}/tx.c ${rf_src}/tx_io.c ${rf_src}/config.c ${rf_src}/ui.c
  ${rf_src}/pairing.c ${rf_src}/universal_cfg.c ${rf_src}/universal_cfg_runtime.c
  ${rf_src}/config_channel.c
  ${rf_src}/universal_usb.c ${rf_src}/usb_config_hid.c ${rf_src}/wired_usb.c
  ${tinyusb}/src/tusb.c ${tinyusb}/src/common/tusb_fifo.c
  ${tinyusb}/src/device/usbd.c ${tinyusb}/src/device/usbd_control.c
  ${tinyusb}/src/class/hid/hid_device.c
  ${tinyusb}/src/portable/nordic/nrf5x/dcd_nrf5x.c)
target_include_directories(v2_tx_nrf52840_universal.elf PRIVATE
  ${rf_src} ../deps/usb-nrfx ../deps/usb-nrfx/mdk ../deps/usb-nrfx/drivers/include ../deps/usb-nrfx/hal
  ../deps/cmsis/CMSIS/Core/Include ../common ${tinyusb}/src
  ${tinyusb}/hw/bsp/nrf/nrfx_config)
target_compile_definitions(v2_tx_nrf52840_universal.elf PRIVATE
  ROLE_TX_UNIVERSAL TX_UNIVERSAL NRF52840_XXAA)
target_compile_options(v2_tx_nrf52840_universal.elf PRIVATE
  -fstack-usage -mcpu=cortex-m4 -mthumb -Os -ffreestanding -Wall -Wextra)
target_link_options(v2_tx_nrf52840_universal.elf PRIVATE
  -mcpu=cortex-m4 -mthumb -nostartfiles
  -T${CMAKE_CURRENT_SOURCE_DIR}/supermini_tx_universal.ld --specs=nosys.specs)
endif()
