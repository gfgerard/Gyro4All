# Dunia engine module (Ubisoft): Far Cry 3 (32-bit) and Far Cry 4 (64-bit). Detection, the game modules (FC3*.dll, FC64.dll) and the on-foot camera
# (its angle integrator hooked).
add_library(gyro_dunia OBJECT dunia_engine.cpp)
target_include_directories(gyro_dunia PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_dunia PRIVATE gyro_options gyro_core)
