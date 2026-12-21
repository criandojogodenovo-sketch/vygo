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

# Marco 3: editor (seleção/CRUD/gizmos/picking)
add_executable(vygo_test_editor test_editor.cpp)
target_link_libraries(vygo_test_editor PRIVATE vygo_engine)
add_test(NAME editor COMMAND vygo_test_editor)

# Marco 3: serialização .vscene + projetos
add_executable(vygo_test_scene_serialization test_scene_serialization.cpp)
target_link_libraries(vygo_test_scene_serialization PRIVATE vygo_engine)
add_test(NAME scene_serialization COMMAND vygo_test_scene_serialization)
