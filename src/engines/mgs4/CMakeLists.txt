# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Metal Gear Solid 4 (Master Collection) module: the two aiming cameras, hooked through their RTTI vtables.
add_library(gyro_mgs4 OBJECT mgs4_engine.cpp)
target_include_directories(gyro_mgs4 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_mgs4 PRIVATE gyro_options gyro_core)
