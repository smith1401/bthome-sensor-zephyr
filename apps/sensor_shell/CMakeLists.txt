# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

# Set ZEPHYR_EXTRA_MODULES to find custom boards from the parent project
get_filename_component(PROJECT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(ZEPHYR_EXTRA_MODULES "${PROJECT_ROOT}")

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(sensor_shell)

target_sources(app PRIVATE src/main.c)

target_include_directories(app PRIVATE include)
