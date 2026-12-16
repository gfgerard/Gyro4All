# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# 4A Engine module (4A Games): Metro 2033 Redux, Metro: Last Light Redux. The view through the player's pitch/yaw floats.
add_library(gyro_foura OBJECT foura_engine.cpp)
target_include_directories(gyro_foura PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_foura PRIVATE gyro_options gyro_core)
