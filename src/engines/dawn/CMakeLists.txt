# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Dawn engine module (Eidos Montréal, a Glacier 2 fork): Deus Ex: Mankind Divided. The gyro turns the player character's
# own yaw and pitch.
add_library(gyro_dawn OBJECT dawn_engine.cpp)
target_include_directories(gyro_dawn PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_dawn PRIVATE gyro_options gyro_core)
