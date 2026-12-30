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

# Marco 4: fixtures GLTF/GLB (geradas por script — CC0)
add_custom_command(OUTPUT ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/generated/duas_caixas.glb
    COMMAND ${CMAKE_COMMAND} -E env python3 ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/make_fixtures.py
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/make_fixtures.py)
add_custom_target(vygo_fixtures ALL
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/generated/duas_caixas.glb)

# Marco 4: pipeline de assets (import/load/v3d/cache/render offscreen)
add_executable(vygo_test_assets test_assets.cpp)
target_link_libraries(vygo_test_assets PRIVATE vygo_engine)
target_compile_definitions(vygo_test_assets PRIVATE
    VYGO_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/generated")
add_dependencies(vygo_test_assets vygo_fixtures)
add_test(NAME assets COMMAND vygo_test_assets
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

# FASE1/F2 DIAG (Windows): crash 0xc0000409 na suite assets — gerar linker
# map + PDB para simbolizar o dump WER (CI faz upload como artefacto).
if(MSVC)
    target_compile_options(vygo_test_assets PRIVATE /Zi)
    target_link_options(vygo_test_assets PRIVATE
        /DEBUG
        "/MAP:$<TARGET_FILE_DIR:vygo_test_assets>/vygo_test_assets.map")
endif()

# 5B.7 (VRT-002): plataforma — dupla inicialização, uma janela; shutdown +
# reabertura (Activity no mesmo processo); adoção de janela entre backends.
add_executable(vygo_test_platform test_platform.cpp)
target_link_libraries(vygo_test_platform PRIVATE vygo_engine)
add_test(NAME platform COMMAND vygo_test_platform)

# MARCO 7: harness de validação (unitários+integração+interação)
add_executable(vygo_test_m7 test_m7.cpp)
target_link_libraries(vygo_test_m7 PRIVATE vygo_engine)
add_test(NAME m7 COMMAND vygo_test_m7)

# MARCO 8: correção vkCreateDevice (features suportadas vs pedidas)
add_executable(vygo_test_m8 test_m8.cpp)
target_link_libraries(vygo_test_m8 PRIVATE vygo_engine)
add_test(NAME m8 COMMAND vygo_test_m8)

# MARCO 9 (FASE C): comportamento do editor Android — entrada (slots,
# pinch), picking AABB real, gizmos sem diagonais, câmara, layout
add_executable(vygo_test_android9 test_android9.cpp)
target_link_libraries(vygo_test_android9 PRIVATE vygo_engine)
add_test(NAME android9 COMMAND vygo_test_android9)

# MARCO 10 (T6): regressão dos pontos 1-7 — PNUT/PNC, pré-rotação
# (NdcRotation/MapBufferToContent), cena mínima, cápsula (+Objeto)
add_executable(vygo_test_m10 test_m10.cpp)
target_link_libraries(vygo_test_m10 PRIVATE vygo_engine)
add_test(NAME m10 COMMAND vygo_test_m10)

# FASE 1: estabilização — rotate por eixos, import crash, seleção,
# move/scale, winding/fechamento, SUBOPTIMAL, layout persistente
add_executable(vygo_test_fase1 test_fase1.cpp)
target_compile_definitions(vygo_test_fase1 PRIVATE
    VYGO_TEST_SRC_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../engine/VRenderer/Source")
target_link_libraries(vygo_test_fase1 PRIVATE vygo_engine)
add_test(NAME fase1 COMMAND vygo_test_fase1)

# ETAPA 4: suites das etapas 1-3 (comandos, objectos, serialização,
# retro-compatibilidade). Testes que exigem dispositivo saem como NOT
# TESTED (VTEST_SKIP) — nunca PASS.
add_executable(vygo_test_etapas test_etapas.cpp)
target_link_libraries(vygo_test_etapas PRIVATE vygo_engine)
add_test(NAME etapas COMMAND vygo_test_etapas)

# A4 (evidência local): cenas de iluminação do gen_light_shots.sh
# carregam no serializer (a CI gera as capturas reais com lavapipe).
# O teste gera as cenas com o MESMO script da CI e valida-as.
add_executable(vygo_test_light_scenes test_light_scenes.cpp)
target_link_libraries(vygo_test_light_scenes PRIVATE vygo_engine)
add_test(NAME light_scenes COMMAND vygo_test_light_scenes
         ${CMAKE_CURRENT_BINARY_DIR}/light_scenes)
add_custom_command(TARGET vygo_test_light_scenes PRE_BUILD
    COMMAND ${CMAKE_COMMAND} -E env BASH_ENV= bash ${CMAKE_CURRENT_SOURCE_DIR}/../scripts/gen_light_shots.sh
            ${CMAKE_CURRENT_BINARY_DIR}/light_scenes $<TARGET_FILE:vygo-editor> || true)

# Bloco 8 (captura de crash): relatório em ficheiro, incidentes sem
# crash, aviso de arranque; via do sinal com fork+SIGSEGV (POSIX only).
add_executable(vygo_test_crash test_crash.cpp)
target_link_libraries(vygo_test_crash PRIVATE vygo_engine)
add_test(NAME crash COMMAND vygo_test_crash)

# FASE 4 (bloco 1): núcleo VPhysics (Jolt) — passo fixo, gravidade,
# corpos estático/rígido/cinemático, formas, triggers. Headless.
add_executable(vygo_test_fase4 test_fase4.cpp)
target_link_libraries(vygo_test_fase4 PRIVATE vygo_engine)
add_test(NAME fase4 COMMAND vygo_test_fase4)
