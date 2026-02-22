cmake_minimum_required(VERSION 3.20.0)

# Set ZEPHYR_EXTRA_MODULES to find custom boards from the parent project
get_filename_component(PROJECT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(ZEPHYR_EXTRA_MODULES "${PROJECT_ROOT}")

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(bthome_ds18b20)

# Use GLOB to select all .c files in the src directory
file(GLOB SRC_FILES "src/*.c")

# Add the .c files to the target
target_sources(app PRIVATE ${SRC_FILES})