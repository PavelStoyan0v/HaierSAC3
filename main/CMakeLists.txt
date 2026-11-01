find_package(Python3 REQUIRED COMPONENTS Interpreter)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/embed_web.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/../web/index.html" "${CMAKE_CURRENT_BINARY_DIR}/web_asset.hpp"
    COMMAND_ERROR_IS_FATAL ANY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../web/index.html")
idf_component_register(SRCS "app_main.cpp" "bus.cpp" "network.cpp" "server.cpp" "ui.cpp" "tailnet.cpp"
    INCLUDE_DIRS "." "${CMAKE_CURRENT_BINARY_DIR}"
    REQUIRES haier driver esp_timer esp_wifi esp_netif esp_event nvs_flash console
             esp_http_server app_update mbedtls json mdns microlink)
