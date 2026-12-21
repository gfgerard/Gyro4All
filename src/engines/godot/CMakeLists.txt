# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

add_library(gyro_godot OBJECT godot_api.cpp godot_search.cpp godot_states.cpp godot_engine.cpp)
target_include_directories(gyro_godot PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_godot PRIVATE gyro_options gyro_core)
