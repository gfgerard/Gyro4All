# Kinetica module (Santa Monica Studio): God of War (2018). The camera blender's own yaw and pitch, found by a code
# signature.
add_library(gyro_kinetica OBJECT kinetica_engine.cpp)
target_include_directories(gyro_kinetica PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_kinetica PRIVATE gyro_options gyro_core)
