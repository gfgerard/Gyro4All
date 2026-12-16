# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# PlatinumGames module. x64: NieR:Automata (the orbit camera's angles turned in a hook on the game's camera update).
# x86: Vanquish (the camera's angles written directly).
if(GYRO4ALL_X86)
    add_library(gyro_platinum OBJECT vanquish_engine.cpp)
else()
    add_library(gyro_platinum OBJECT platinum_engine.cpp)
endif()
target_include_directories(gyro_platinum PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_platinum PRIVATE gyro_options gyro_core)
