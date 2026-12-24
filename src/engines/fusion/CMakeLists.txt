# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Fusion Engine module (Hangar 13): Mafia: Definitive Edition. The camera's input evaluator, hooked through its vtable
# (code signatures).
add_library(gyro_fusion OBJECT fusion_engine.cpp)
target_include_directories(gyro_fusion PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_fusion PRIVATE gyro_options gyro_core)
