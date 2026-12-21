# =============================================================================
# VYGO — testes automatizados (CTest)
# =============================================================================
add_executable(vygo_test_core test_core.cpp)
target_link_libraries(vygo_test_core PRIVATE vygo_engine)
add_test(NAME core COMMAND vygo_test_core)

add_executable(vygo_test_scene_script test_scene_script.cpp)
target_link_libraries(vygo_test_scene_script PRIVATE vygo_engine)
add_test(NAME scene_script COMMAND vygo_test_scene_script)

add_executable(vygo_test_renderer test_renderer.cpp)
target_link_libraries(vygo_test_renderer PRIVATE vygo_engine)
add_test(NAME renderer COMMAND vygo_test_renderer)

# Marco 2: render offscreen (exige ICD Vulkan; auto-ignora sem GPU)
add_executable(vygo_test_render_offscreen test_render_offscreen.cpp)
target_link_libraries(vygo_test_render_offscreen PRIVATE vygo_engine)
add_test(NAME render_offscreen COMMAND vygo_test_render_offscreen)
