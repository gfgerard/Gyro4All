// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

/* The x64 test build runs the x86 build's Unreal disassembly tests too (update_rotation_x86_tests.cpp), which decode
 * 32-bit code with hde32. hde32.c compiles only when it sees an x86 compiler (_M_IX86 or __i386__) but is plain C:
 * __i386__, which MSVC's own headers never test, lets this x64 build compile it. Never part of winmm.dll. */
#define __i386__ 1
#include "hde32.c"
