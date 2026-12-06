# Gyro4AllManager.exe: finds the installed games and installs, updates or removes Gyro4All in them, from the payload
# folder beside it (tools/package-manager.sh). x64 only: it installs the x86 build into 32-bit games too.
# Its window is ImGui on its own D3D11 device, with the in-game panel's font and style. Our own build of the ImGui tag
# the panel uses (static CRT, like winmm.dll: no Visual C++ runtime to install).
set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/imgui-1.92.9b")
add_library(manager_imgui STATIC "${IMGUI_DIR}/imgui.cpp" "${IMGUI_DIR}/imgui_draw.cpp" "${IMGUI_DIR}/imgui_tables.cpp"
            "${IMGUI_DIR}/imgui_widgets.cpp" "${IMGUI_DIR}/backends/imgui_impl_win32.cpp"
            "${IMGUI_DIR}/backends/imgui_impl_dx11.cpp")
target_include_directories(manager_imgui PUBLIC "${IMGUI_DIR}" "${IMGUI_DIR}/backends")
target_compile_options(manager_imgui PRIVATE /W3 /utf-8)

add_executable(gyro4all_manager WIN32 manager_main.cpp manager_core.cpp)
set_target_properties(gyro4all_manager PROPERTIES OUTPUT_NAME Gyro4AllManager)
target_compile_definitions(gyro4all_manager PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(gyro4all_manager PRIVATE /W4 /permissive- /utf-8)
target_link_libraries(gyro4all_manager PRIVATE manager_imgui d3d11 d3dcompiler dxgi)
