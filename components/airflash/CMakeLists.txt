idf_component_register(SRCS "airflash.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_http_server app_update esp_partition spi_flash espcoredump
                                     esp_wifi esp_netif esp_event esp_timer nvs_flash lwip mbedtls)

# The idf.py airflash-* commands come from tool/idf_ext.py, and ESP-IDF 5.x only loads idf.py extensions from the
# project folder: say how to link it. A build step (not a configure-time message), so it shows on every build until the
# link is there; configuring only happens on the first build or after a settings change. Not in the early requirements pass.
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    idf_build_get_property(project_dir PROJECT_DIR)
    file(RELATIVE_PATH ext "${project_dir}" "${COMPONENT_DIR}/tool/idf_ext.py")
    # Windows cmd reads "/x" as an option: give it backslashes (doubled: the hint is a CMake string)
    string(REPLACE "/" "\\\\" ext_win "${ext}")
    set(hint "${CMAKE_BINARY_DIR}/airflash_idf_ext_hint.cmake")
    file(WRITE "${hint}" "if(NOT EXISTS \"${project_dir}/idf_ext.py\")
  message(NOTICE \"\nairflash: the idf.py airflash-* commands aren't set up in this project yet. Run once, in ${project_dir}:\n  ln -s ${ext} idf_ext.py\n(Windows: copy ${ext_win} idf_ext.py, and copy it again after updating the component.)\nThen: idf.py -p <port> airflash-install\n\")
endif()
")
    add_custom_target(airflash_idf_ext_hint ALL COMMAND "${CMAKE_COMMAND}" -P "${hint}" VERBATIM)
endif()

# AIRFLASH_STDOUT_CAPTURE: printf() & co. reach the console through newlib's _write_r, past the ESP_LOGx hook.
if(CONFIG_AIRFLASH_STDOUT_CAPTURE)
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=_write_r")
endif()

# AIRFLASH_PANIC_TEXT: the panic handler prints straight to the UART/USB hardware, so its print functions are
# intercepted at link time. --wrap=X sends every call to X from another object file to __wrap_X (in airflash.c),
# which copies the text into the log buffer and calls the original, reachable as __real_X.
# Needs IDF 5.2+ (g_panic_abort_details). Skipped when the BLE controller's log option already wraps
# esp_panic_handler: two wrappers of one function can't link.
if(CONFIG_AIRFLASH_PANIC_TEXT AND NOT CONFIG_BT_LE_CONTROLLER_LOG_WRAP_PANIC_HANDLER_ENABLE
   AND "${IDF_VERSION_MAJOR}.${IDF_VERSION_MINOR}" VERSION_GREATER_EQUAL "5.2")
    foreach(f esp_panic_handler panic_restart panic_print_char panic_print_str panic_print_hex panic_print_dec)
        target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=${f}")
    endforeach()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE AIRFLASH_WRAP_PANIC=1)
endif()
