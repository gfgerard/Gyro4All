# RAGE module (Rockstar). x64: Red Dead Redemption 2 (no camera hook yet: the gyro as right stick, XInput).
# x86: Max Payne 3 (camControlHelper::Update hooked), GTA IV (CCamFollowPed's update hooked).
if(GYRO4ALL_X86)
    add_library(gyro_rage OBJECT mp3_engine.cpp gta4_engine.cpp)
else()
    add_library(gyro_rage OBJECT rage_engine.cpp)
endif()
target_include_directories(gyro_rage PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_rage PRIVATE gyro_options gyro_core)
