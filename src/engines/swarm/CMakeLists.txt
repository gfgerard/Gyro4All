# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Swarm Engine module (Saber Interactive): Warhammer 40,000: Space Marine 2. The view through the camera controller's angles.
add_library(gyro_swarm OBJECT swarm_engine.cpp)
target_include_directories(gyro_swarm PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_swarm PRIVATE gyro_options gyro_core)
