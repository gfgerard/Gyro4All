add_library(gyro_insomniac OBJECT insomniac_engine.cpp)
target_include_directories(gyro_insomniac PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_insomniac PRIVATE gyro_options gyro_core)
