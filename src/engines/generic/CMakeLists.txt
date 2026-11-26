# Generic module: no camera knowledge. The x86 build's fallback until its engines are ported: the gyro goes to the game
# as right-stick input (the core's stick fallback), through the XInput translation.
add_library(gyro_generic OBJECT generic_engine.cpp)
target_include_directories(gyro_generic PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_generic PRIVATE gyro_options gyro_core)
