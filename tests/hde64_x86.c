/* The x86 test build runs the Unreal disassembly tests too, which decode x64 code with hde64. hde64.c compiles only
 * when it sees an x64 compiler (_M_X64 or __x86_64__) but is plain C: __x86_64__, which MSVC's own headers never test,
 * lets this x86 build compile it. Never part of winmm.dll. */
#define __x86_64__ 1
#include "hde64.c"
