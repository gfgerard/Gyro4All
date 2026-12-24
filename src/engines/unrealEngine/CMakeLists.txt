# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Unreal Engine (UE4.25+ / UE5) module: reflection reader, scene, profile views, camera probe.
add_library(gyro_unreal OBJECT ue.cpp ue_engine.cpp ue_probe.cpp ue_profile.cpp ue_update_rotation.cpp)
target_include_directories(gyro_unreal PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_unreal PRIVATE gyro_options gyro_core)
# MinHook's instruction length decoder (hde64), for finding UpdateRotation by its shape.
target_include_directories(gyro_unreal PRIVATE "${MINHOOK_DIR}/src/hde")
