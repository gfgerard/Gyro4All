# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Kinetica module (Santa Monica Studio): God of War (2018). The camera blender's own yaw and pitch, found by a code
# signature.
add_library(gyro_kinetica OBJECT kinetica_engine.cpp)
target_include_directories(gyro_kinetica PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_kinetica PRIVATE gyro_options gyro_core)
