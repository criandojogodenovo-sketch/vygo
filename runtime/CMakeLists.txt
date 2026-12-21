# =============================================================================
# VYGO — aplicações executáveis (runtime)
# =============================================================================
add_executable(vygo-bootstrap vygo-bootstrap.cpp)
target_link_libraries(vygo-bootstrap PRIVATE vygo_engine)

# instalar junto do executável: script de arranque padrão
add_custom_command(TARGET vygo-bootstrap POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_SOURCE_DIR}/scripts/main.lua
            $<TARGET_FILE_DIR:vygo-bootstrap>/main.lua
    COMMENT "copiando script de arranque"
)

if(WIN32)
    set_target_properties(vygo-bootstrap PROPERTIES WIN32_EXECUTABLE OFF)
endif()

# Marco 2: aplicação de viewport 3D (janela + Vulkan + câmara orbital)
add_executable(vygo-viewport vygo-viewport.cpp)
target_link_libraries(vygo-viewport PRIVATE vygo_engine)

# Marco 3/4: o EDITOR 3D (viewport + hierarquia + inspector + gizmos + assets)
if(VYGO_BUILD_EDITOR)
    add_executable(vygo-editor vygo-editor.cpp)
    target_link_libraries(vygo-editor PRIVATE vygo_engine)
    # caminho absoluto das fixtures (asset demo da 1ª execução)
    target_compile_definitions(vygo-editor PRIVATE
        VYGO_EDITOR_FIXTURES="${CMAKE_SOURCE_DIR}/tests/fixtures/generated")
    if(WIN32)
        set_target_properties(vygo-editor PROPERTIES WIN32_EXECUTABLE OFF)
    endif()
endif()
