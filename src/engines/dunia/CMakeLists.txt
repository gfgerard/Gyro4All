# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Dunia engine module (Ubisoft): Far Cry 3 (32-bit) and Far Cry 4 (64-bit). Detection, the game modules (FC3*.dll, FC64.dll) and the on-foot camera
# (its angle integrator hooked).
add_library(gyro_dunia OBJECT dunia_engine.cpp)
target_include_directories(gyro_dunia PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_dunia PRIVATE gyro_options gyro_core)
if(GYRO4ALL_X86)
    target_sources(gyro_dunia PRIVATE dunia_code.cpp)
    target_include_directories(gyro_dunia PRIVATE "${MINHOOK_DIR}/src/hde")
endif()
# Far Cry 3's diagnostic build (dunia_diag.hpp), x86 only, never a release: ARCH=x86 FC3_DIAG=1 tools/build-gyro4all.sh.
option(GYRO4ALL_FC3_DIAG "Far Cry 3: log what turns the view in vehicles, on ladders and mounted weapons" OFF)
if(GYRO4ALL_FC3_DIAG AND GYRO4ALL_X86)
    target_sources(gyro_dunia PRIVATE dunia_diag.cpp)
    target_compile_definitions(gyro_dunia PRIVATE GYRO4ALL_FC3_DIAG)
endif()
