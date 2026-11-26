# Cathode module (32-bit games): Alien: Isolation (the Follow camera controller's yaw and pitch written).
add_library(gyro_cathode OBJECT cathode_engine.cpp)
target_include_directories(gyro_cathode PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_cathode PRIVATE gyro_options gyro_core)
