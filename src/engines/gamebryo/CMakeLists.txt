# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# engines/gamebryo: Fallout 3 (32-bit Gamebryo), behind core/engine.hpp. x86 build only.
add_library(gyro_gamebryo OBJECT gamebryo_engine.cpp)
target_include_directories(gyro_gamebryo PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_gamebryo PRIVATE gyro_options gyro_core)
