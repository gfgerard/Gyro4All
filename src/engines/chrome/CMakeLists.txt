# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Chrome Engine module (the Call of Juarez games, x86): their view code hooked through RTTI, or their Java through JNI.
add_library(gyro_chrome OBJECT chrome_engine.cpp java_view.cpp)
target_include_directories(gyro_chrome PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_chrome PRIVATE gyro_options gyro_core)
