# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Foundation engine module (Crystal Dynamics / Eidos Montreal): Shadow of the Tomb Raider. Detection and the gyro frame
# and the third-person camera (ExplorationCameraController yaw and pitch).
add_library(gyro_foundation OBJECT foundation_engine.cpp)
target_include_directories(gyro_foundation PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_foundation PRIVATE gyro_options gyro_core)
