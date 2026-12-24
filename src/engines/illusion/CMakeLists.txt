# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Illusion Engine module (2K Czech): Mafia II: Definitive Edition. The player camera state's yaw and pitch, found through
# the game camera singleton (code signatures).
add_library(gyro_illusion OBJECT illusion_engine.cpp)
target_include_directories(gyro_illusion PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_illusion PRIVATE gyro_options gyro_core)
