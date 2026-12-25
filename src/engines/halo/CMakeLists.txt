# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Halo module: Halo: The Master Chief Collection (every game through its player control; the gyro as right stick when not
# found) and Halo: Campaign Evolved (the same, with the Unreal module reading the scene).
add_library(gyro_halo OBJECT halo_engine.cpp)
target_include_directories(gyro_halo PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(gyro_halo PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../unrealEngine")
target_link_libraries(gyro_halo PRIVATE gyro_options gyro_core)
