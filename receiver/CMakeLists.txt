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
radio_target(v2_rx_nrf52840_bridge.elf ROLE_RX_BRIDGE bridge.c)
include(../tools/tx_board.cmake)
radio_target(v2_tx_nrf52840.elf ROLE_TX_INTEGRATED ${rf_src}/tx.c ${rf_src}/tx_io.c
  ${rf_src}/config.c ${rf_src}/ui.c)
target_include_directories(v2_tx_nrf52840.elf PRIVATE ${tx_board_dir})

option(BUILD_USB_DIAG "Build 20cm USB HID diagnostic firmware" OFF)
if(BUILD_USB_DIAG)
  if(NOT TX_BOARD STREQUAL "20cm_nrf")
    message(FATAL_ERROR "BUILD_USB_DIAG requires -DTX_BOARD=20cm_nrf")
  endif()
  set(tinyusb_src ${CMAKE_CURRENT_SOURCE_DIR}/../deps/tinyusb/src)
  if(NOT EXISTS "${tinyusb_src}/tusb.c")
    message(FATAL_ERROR "Missing TinyUSB source at ${tinyusb_src}")
  endif()
  add_executable(v2_tx_nrf52840_20cm_usb_diag.elf
    ${rf_src}/usb_diag.c
    ${rf_src}/tx_io.c
    ${rf_src}/config.c
    ${tinyusb_src}/tusb.c
    ${tinyusb_src}/common/tusb_fifo.c
    ${tinyusb_src}/device/usbd.c
    ${tinyusb_src}/device/usbd_control.c
    ${tinyusb_src}/class/hid/hid_device.c
    ${tinyusb_src}/portable/nordic/nrf5x/dcd_nrf5x.c
  )
  target_include_directories(v2_tx_nrf52840_20cm_usb_diag.elf PRIVATE
    ${rf_src}
    ${tx_board_dir}
    ${CMAKE_CURRENT_SOURCE_DIR}/../deps/nrfx/bsp/stable/mdk
    ${mdk}
    ../deps/cmsis/CMSIS/Core/Include
    ../common
    ${tinyusb_src}
  )
  target_compile_definitions(v2_tx_nrf52840_20cm_usb_diag.elf PRIVATE
    NRF52840_XXAA
    CFG_TUSB_MCU=OPT_MCU_NRF5X
  )
  target_compile_options(v2_tx_nrf52840_20cm_usb_diag.elf PRIVATE
    -fstack-usage -mcpu=cortex-m4 -mthumb -Os -ffreestanding -ffunction-sections -fdata-sections -Wall -Wextra
  )
  target_link_options(v2_tx_nrf52840_20cm_usb_diag.elf PRIVATE
    -mcpu=cortex-m4 -mthumb -nostartfiles -T${CMAKE_CURRENT_SOURCE_DIR}/supermini_usb_diag.ld -Wl,--gc-sections --specs=nosys.specs
  )
endif()
