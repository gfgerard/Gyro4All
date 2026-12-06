# Illusion Engine module (2K Czech): Mafia II: Definitive Edition. The player camera state's yaw and pitch, found through
# the game camera singleton (code signatures).
add_library(gyro_illusion OBJECT illusion_engine.cpp)
target_include_directories(gyro_illusion PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_illusion PRIVATE gyro_options gyro_core)
