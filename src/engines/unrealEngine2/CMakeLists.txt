# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Unreal Engine 2 / 2.5 module (32-bit games): BioShock Remastered first. Reflection found at run time; the view through
# Controller.Rotation.
add_library(gyro_unreal2 OBJECT ue2_engine.cpp)
target_include_directories(gyro_unreal2 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_unreal2 PRIVATE gyro_options gyro_core)
