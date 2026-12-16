# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

cmake_minimum_required(VERSION 3.24)
project(GyroProbe LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
find_package(GyroLib 1.2 CONFIG REQUIRED COMPONENTS SDL)
add_executable(gyroprobe main.cpp)
target_link_libraries(gyroprobe PRIVATE GyroLib::gyrolib_sdl)
