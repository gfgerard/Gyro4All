# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Genome engine module (Piranha Bytes): ELEX, ELEX 2, Risen 3; Risen through its own route (genome_risen1.cpp).
add_library(gyro_genome OBJECT genome_engine.cpp genome_risen1.cpp)
target_include_directories(gyro_genome PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_genome PRIVATE gyro_options gyro_core)
