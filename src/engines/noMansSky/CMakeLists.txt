add_library(gyro_nms OBJECT nms_engine.cpp)
target_include_directories(gyro_nms PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_nms PRIVATE gyro_options gyro_core)
