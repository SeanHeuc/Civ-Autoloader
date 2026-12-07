# Debug build mode: keep the LDN link open after an install so the console's log
# lines keep arriving. Enabled with `python3 tools/build_and_flash.py --debug`,
# which sets CIV7_HOLD_LOBBY=ON. A normal build compiles the hold out.
option(CIV7_HOLD_LOBBY "Stay in the lobby after an install (debug)" OFF)

idf_component_register(
  SRCS "main.c" "civ7.c" "installer.c" "bridge.c" "nhole.c" "ldn_keys.c"
  INCLUDE_DIRS "."
  REQUIRES esp_wifi esp_netif esp_event esp_timer nvs_flash esp_driver_gpio wpa_supplicant mbedtls lwip esp_partition esp_driver_usb_serial_jtag esp_http_server
)

if(CIV7_HOLD_LOBBY)
  target_compile_definitions(${COMPONENT_LIB} PRIVATE CONFIG_CIV7_HOLD_LOBBY=1)
  message(STATUS "civ7: HOLD_LOBBY enabled (debug build)")
endif()
