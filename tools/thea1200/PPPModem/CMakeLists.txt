# OMEGA PPP Modem: WiFi for TheA1200 over the S3's native USB (ESP-IDF project).
# Based on DIYTechnologist/thea1200_esp_wifi (MIT, see LICENSE and README.md).
# Build:  . $IDF_PATH/export.sh && idf.py set-target esp32s3 && idf.py build
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(omega_ppp_modem)
