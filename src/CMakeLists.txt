# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

cmake_minimum_required(VERSION 3.24)
project(Gyro4All VERSION 1.19.0 LANGUAGES C CXX)  # the one place the Gyro4All version lives (DLL log line + release zip name)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")  # static CRT: one less DLL to ship

# x64 (the default) or x86 (-A Win32, for 32-bit games: tools/build-gyro4all.sh with ARCH=x86).
if(CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(GYRO4ALL_X86 ON)
endif()

# GyroLib SDK (pinned in tools/gyrolib-sdk.sh; x86: built by tools/build-gyrolib-x86.sh), passed with -DCMAKE_PREFIX_PATH
# by tools/build-gyro4all.sh
find_package(GyroLib 1.2 CONFIG REQUIRED COMPONENTS SDL Panel)

# MinHook (BSD-2), pinned in third_party/: inline hooks for protected exes whose import table is a stub.
set(MINHOOK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/minhook-1.3.4")
if(GYRO4ALL_X86)
    set(MINHOOK_HDE "${MINHOOK_DIR}/src/hde/hde32.c")
else()
    # MinHook moves AVX instructions too (core/hde64_vex.c), without changing its sources.
    set(MINHOOK_HDE "${MINHOOK_DIR}/src/hde/hde64.c" core/hde64_vex.c)
    set_source_files_properties(core/hde64_vex.c PROPERTIES INCLUDE_DIRECTORIES "${MINHOOK_DIR}/src/hde")
    set_source_files_properties("${MINHOOK_DIR}/src/trampoline.c" PROPERTIES COMPILE_DEFINITIONS "hde64_disasm=gyro_hde64_disasm")
endif()
add_library(minhook STATIC "${MINHOOK_DIR}/src/buffer.c" "${MINHOOK_DIR}/src/hook.c" "${MINHOOK_DIR}/src/trampoline.c"
            ${MINHOOK_HDE})
target_include_directories(minhook PUBLIC "${MINHOOK_DIR}/include")

# Build settings shared by the core and every engine module.
add_library(gyro_options INTERFACE)
target_compile_definitions(gyro_options INTERFACE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE
                           "GYRO4ALL_VERSION=\"${PROJECT_VERSION}\"")
target_compile_options(gyro_options INTERFACE /W4 /permissive- /utf-8 /Zi)
target_link_libraries(gyro_options INTERFACE GyroLib::gyrolib_sdl minhook)

# core/: engine-neutral (loader, hooks, GyroLib wiring, XInput, native pad, overlay, notices, the per-frame host).
# engines/<engine>/: one module per game engine, behind core/engine.hpp. Object libraries: every object is linked.
add_subdirectory(core)
# x86: only the engine modules ported to 32-bit games (src/engine_registry_x86.cpp), the rest read 64-bit layouts.
if(GYRO4ALL_X86)
    add_subdirectory(engines/cathode)
    add_subdirectory(engines/chrome)
    add_subdirectory(engines/dunia)
    add_subdirectory(engines/foundation)
    add_subdirectory(engines/gamebryo)
    add_subdirectory(engines/generic)
    add_subdirectory(engines/mtFramework)
    add_subdirectory(engines/platinum)
    add_subdirectory(engines/rage)
    add_subdirectory(engines/unrealEngine)
    add_subdirectory(engines/unrealEngine2)
    add_subdirectory(engines/unrealEngine3)
    add_subdirectory(engines/unity)
    set(GYRO4ALL_ENGINES gyro_cathode gyro_chrome gyro_dunia gyro_foundation gyro_gamebryo gyro_generic gyro_mt gyro_platinum gyro_rage gyro_unreal gyro_unreal2 gyro_unreal3 gyro_unity)
    set(GYRO4ALL_REGISTRY engine_registry_x86.cpp)
else()
    add_subdirectory(engines/unrealEngine)
    add_subdirectory(engines/reEngine)
    add_subdirectory(engines/frostbite)
    add_subdirectory(engines/idTech)
    add_subdirectory(engines/source)
    add_subdirectory(engines/unrealEngine3)
    add_subdirectory(engines/4aEngine)
    add_subdirectory(engines/swarm)
    add_subdirectory(engines/cryEngine)
    add_subdirectory(engines/glacier)
    add_subdirectory(engines/northlight)
    add_subdirectory(engines/asura)
    add_subdirectory(engines/rage)
    add_subdirectory(engines/redEngine)
    add_subdirectory(engines/platinum)
    add_subdirectory(engines/dawn)
    add_subdirectory(engines/decima)
    add_subdirectory(engines/toylogic)
    add_subdirectory(engines/foundation)
    add_subdirectory(engines/genome)
    add_subdirectory(engines/dunia)
    add_subdirectory(engines/illusion)
    add_subdirectory(engines/fusion)
    add_subdirectory(engines/halo)
    add_subdirectory(engines/insomniac)
    add_subdirectory(engines/naughtyDog)
    add_subdirectory(engines/kinetica)
    add_subdirectory(engines/mgs4)
    add_subdirectory(engines/creation)
    add_subdirectory(engines/noMansSky)
    add_subdirectory(engines/mgsv)
    add_subdirectory(engines/unity)
    add_subdirectory(engines/godot)
    set(GYRO4ALL_ENGINES gyro_unreal gyro_re gyro_frostbite gyro_idtech gyro_source gyro_unreal3 gyro_foura gyro_swarm
        gyro_cryengine gyro_glacier gyro_northlight gyro_asura gyro_rage gyro_red gyro_platinum gyro_dawn gyro_decima
        gyro_toylogic gyro_foundation gyro_genome gyro_dunia gyro_illusion gyro_fusion gyro_halo gyro_insomniac gyro_naughty_dog gyro_kinetica gyro_mgs4 gyro_creation gyro_nms gyro_mgsv gyro_unity gyro_godot)
    set(GYRO4ALL_REGISTRY engine_registry.cpp)
endif()
# panel/: gyro4all.dll, the settings panel for non-DX12 games (dynamic CRT, loaded by winmm.dll only when needed).
add_subdirectory(panel)

# Version resource (file properties: description, product name, version) from project() above.
configure_file(core/version.rc.in "${CMAKE_CURRENT_BINARY_DIR}/version.rc" @ONLY)
add_library(Gyro4All SHARED ${GYRO4ALL_REGISTRY} core/proxy.def "${CMAKE_CURRENT_BINARY_DIR}/version.rc")
set_target_properties(Gyro4All PROPERTIES OUTPUT_NAME winmm)
target_link_libraries(Gyro4All PRIVATE gyro_options gyro_core ${GYRO4ALL_ENGINES} delayimp dxguid)
# gyrolib.dll lives in the Gyro4All subfolder and is loaded by full path before first use.
target_link_options(Gyro4All PRIVATE /DELAYLOAD:gyrolib.dll)
# GyroLib's static SDL loader shim is built for the DLL CRT (/DEFAULTLIB:MSVCRT). On x86 that pulls MSVCRT.lib's SEH
# handler (__except_handler4), which needs vcruntime140.dll; winmm.dll keeps the static CRT, which has its own.
if(GYRO4ALL_X86)
    target_link_options(Gyro4All PRIVATE /NODEFAULTLIB:MSVCRT)
endif()
# Symbols for crash dumps (build/Gyro4All/Release/winmm.pdb; never shipped). /OPT keeps the release layout.
# /PDBALTPATH stores only the PDB file name in the DLL, not the build folder (by name: the VS generator turned %_PDB% into
# a literal "%%%winmm.pdb%%%", which debuggers never found).
target_link_options(Gyro4All PRIVATE /DEBUG /PDBALTPATH:$<TARGET_PDB_FILE_NAME:Gyro4All> /OPT:REF /OPT:ICF)

# Unit tests of the parts that need no game (the Unreal profile's views, the core's Match=Camera choice):
# tools/test-gyro4all.sh builds and runs them. Never shipped.
add_executable(gyro4all_tests ../tests/profile_tests.cpp ../tests/profile_trigger_tests.cpp ../tests/trigger_trace_tests.cpp ../tests/update_rotation_x86_tests.cpp ../tests/hooks_tests.cpp ../tests/gamebryo_tests.cpp ../tests/creation_tests.cpp core/hooks.cpp engines/unrealEngine/ue_profile.cpp engines/unity/unity_profile.cpp core/settings.cpp core/log.cpp core/stick_fallback.cpp core/stick_response.cpp core/stick_camera.cpp core/sensor_pacer.cpp)
# The Unreal disassembly tests decode x64 code (hde64) and x86 code (hde32) whatever the build's own architecture; MinHook
# brings the build's own decoder.
if(GYRO4ALL_X86)
    target_sources(gyro4all_tests PRIVATE ../tests/hde64_x86.c)
else()
    target_sources(gyro4all_tests PRIVATE ../tests/hde32_x64.c)
    target_include_directories(gyro4all_tests PRIVATE engines/glacier engines/insomniac engines/noMansSky engines/naughtyDog)
    # MinHook's own code, unchanged: its C4701 (a variable /W4 can't prove set) isn't ours.
    set_source_files_properties(../tests/hde32_x64.c PROPERTIES COMPILE_OPTIONS /wd4701)
endif()
target_include_directories(gyro4all_tests PRIVATE core engines/unrealEngine engines/unity engines/godot engines/decima engines/illusion engines/frostbite engines/fusion engines/gamebryo engines/creation engines/reEngine engines/rage "${MINHOOK_DIR}/src/hde")
target_link_libraries(gyro4all_tests PRIVATE minhook)
target_compile_definitions(gyro4all_tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE
                           "GYRO4ALL_VERSION=\"${PROJECT_VERSION}\"")
target_compile_options(gyro4all_tests PRIVATE /W4 /permissive- /utf-8)

# The system-DLL proxy's forwarding (tests/proxy_tests.cpp): a DLL from proxy.cpp and proxy.def alone, as winmm.dll and
# as version.dll, checked against the system DLLs (results, and on x86 the stack). Never shipped.
add_library(proxy_test_dll SHARED core/proxy.cpp core/proxy.def)
set_target_properties(proxy_test_dll PROPERTIES OUTPUT_NAME winmm RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/proxy-test"
                      ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/proxy-test")
add_custom_command(TARGET proxy_test_dll POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
                   "$<TARGET_FILE:proxy_test_dll>" "$<TARGET_FILE_DIR:proxy_test_dll>/version.dll")
add_executable(gyro4all_proxy_tests ../tests/proxy_tests.cpp)
add_dependencies(gyro4all_proxy_tests proxy_test_dll)
target_compile_definitions(gyro4all_proxy_tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE
                           "PROXY_TEST_DIR=\"$<TARGET_FILE_DIR:proxy_test_dll>\"")
target_compile_options(gyro4all_proxy_tests PRIVATE /W4 /permissive- /utf-8)
