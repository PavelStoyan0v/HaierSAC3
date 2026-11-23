# ESP-IDF 5.4.1 development environment for HaierSAC3 (ESP32-C3 SuperMini).
# Matches toolchain.lock.json (v5.4.1).
FROM espressif/idf:v5.4.1

# Allow git commands inside bind-mounted workspace and ESP-IDF tree.
RUN git config --global --add safe.directory '*'

WORKDIR /workspace
