#
# Copyright (c) 2024 Schmied IFG
#
# SPDX-License-Identifier: Apache-2.0
#

if (CONFIG_BTHOME)
  message(STATUS "BTHome sensor module enabled")
  add_subdirectory(bthome)
else()
  message(STATUS "BTHome sensor module disabled")
endif()

if (CONFIG_SENSORS)
  message(STATUS "Sensors enabled")
  add_subdirectory(sensors)
else()
  message(STATUS "Sensors disabled")
endif()