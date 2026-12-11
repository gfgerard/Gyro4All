# Metal Gear Solid 4 (Master Collection) module: the two aiming cameras, hooked through their RTTI vtables.
add_library(gyro_mgs4 OBJECT mgs4_engine.cpp)
target_include_directories(gyro_mgs4 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_mgs4 PRIVATE gyro_options gyro_core)
