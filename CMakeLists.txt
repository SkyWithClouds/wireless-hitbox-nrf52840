cmake_minimum_required(VERSION 3.20)
project(hitbox_protocol C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
enable_testing()
add_compile_options(-Wall -Wextra -Werror)
include_directories(common)
add_executable(protocol_test tests/test_protocol.c)
add_test(NAME protocol_v2_golden_and_rejection COMMAND protocol_test)
add_executable(input_test tests/input_test.c)
target_include_directories(input_test PRIVATE firmware/nrf52840_rf/src)
add_test(NAME eager_socd_lock COMMAND input_test)
add_executable(sequence_test tests/sequence.c)
target_include_directories(sequence_test PRIVATE receiver)
add_test(NAME rf_sequence_wrap_replay_resync COMMAND sequence_test)

add_executable(tx_timing tests/tx_timing.c)
target_include_directories(tx_timing PRIVATE firmware/nrf52840_rf/src)
add_test(NAME tx_all_hop_phases_pins_and_battery COMMAND tx_timing)

add_executable(tx_power tests/tx_power.c)
target_include_directories(tx_power PRIVATE firmware/nrf52840_rf/src)
add_test(NAME tx_power_deadlines_and_wakeup COMMAND tx_power)
add_executable(pairing_test tests/pairing.c)
target_include_directories(pairing_test PRIVATE firmware/nrf52840_rf/src)
add_test(NAME pairing_retries_repair_and_flash_power_cut COMMAND pairing_test)

include(tools/tx_board.cmake)
set(tx_sources ${CMAKE_CURRENT_SOURCE_DIR}/firmware/nrf52840_rf/src)
target_sources(tx_timing PRIVATE ${tx_sources}/config.c)
target_include_directories(tx_timing PRIVATE ${tx_board_dir})
foreach(profile IN ITEMS promicro minimal)
  add_executable(board_${profile} tests/tx_board.c ${tx_sources}/config.c)
  target_include_directories(board_${profile} PRIVATE ${tx_sources} boards/${profile})
  target_compile_definitions(board_${profile} PRIVATE TEST_${profile})
  add_test(NAME tx_board_${profile}_validation_and_layers COMMAND board_${profile})
endforeach()

add_executable(universal_cfg_test tests/universal_cfg.c
  firmware/nrf52840_rf/src/universal_cfg.c
  firmware/nrf52840_rf/src/config.c)
target_include_directories(universal_cfg_test PRIVATE firmware/nrf52840_rf/src boards/minimal)
add_test(NAME universal_config_crc_journal_validation
  COMMAND universal_cfg_test ${CMAKE_BINARY_DIR}/universal-cfg-vector.bin)

target_compile_definitions(universal_cfg_test PRIVATE TX_UNIVERSAL)
add_executable(journal_test tests/journal.c firmware/nrf52840_rf/src/usb_config_hid.c
    firmware/nrf52840_rf/src/universal_cfg.c
    firmware/nrf52840_rf/src/config.c
    firmware/nrf52840_rf/src/universal_cfg_runtime.c)
target_compile_definitions(journal_test PRIVATE HOST_JOURNAL TX_UNIVERSAL)
target_include_directories(journal_test PRIVATE firmware/nrf52840_rf/src)
add_test(NAME journal_cut_at_every_flash_word COMMAND journal_test)

add_executable(wired_usb_test tests/wired_usb.c
  firmware/nrf52840_rf/src/wired_usb.c)
target_include_directories(wired_usb_test PRIVATE firmware/nrf52840_rf/src common)
add_test(NAME wired_usb_descriptors_gamepad_runtime COMMAND wired_usb_test)

foreach(profile IN ITEMS promicro 20cm_nrf)
  add_executable(vector_${profile} tests/profile_vector.c ${tx_sources}/config.c ${tx_sources}/universal_cfg.c)
  target_include_directories(vector_${profile} PRIVATE ${tx_sources} boards/${profile})
endforeach()

add_executable(config_channel_test tests/config_channel.c
  firmware/nrf52840_rf/src/config_channel.c)
target_include_directories(config_channel_test PRIVATE firmware/nrf52840_rf/src common)
add_test(NAME wireless_config_fragments_dedup_filter_sessions COMMAND config_channel_test)
