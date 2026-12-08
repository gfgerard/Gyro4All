# Fusion Engine module (Hangar 13): Mafia: Definitive Edition. The camera's input evaluator, hooked through its vtable
# (code signatures).
add_library(gyro_fusion OBJECT fusion_engine.cpp)
target_include_directories(gyro_fusion PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gyro_fusion PRIVATE gyro_options gyro_core)
