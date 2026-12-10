# RAGE module (Rockstar). x64: Red Dead Redemption 2 (the camera's stored front), GTA V Enhanced (the cameras' updates
# hooked through their vtables),
# Red Dead Redemption (the on-foot orbit camera's update hooked through its vtable).
# x86: Max Payne 3 (camControlHelper::Update hooked), GTA IV (CCamFollowPed's update hooked).
if(GYRO4ALL_X86)
    add_library(gyro_rage OBJECT mp3_engine.cpp gta4_engine.cpp)
else()
    add_library(gyro_rage OBJECT rage_engine.cpp gta5_engine.cpp rdr_engine.cpp)
endif()
target_include_directories(gyro_rage PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_rage PRIVATE gyro_options gyro_core)
