# MT Framework module (32-bit games): Resident Evil 5 (the player's yaw, the camera's or the aim's pitch) and
# Resident Evil 6 (the camera's yaw and pitch) written.
add_library(gyro_mt OBJECT mt_engine.cpp re6_engine.cpp)
target_include_directories(gyro_mt PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_mt PRIVATE gyro_options gyro_core)
