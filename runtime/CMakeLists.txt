# =============================================================================
# VYGO — aplicações executáveis (runtime)
# =============================================================================
# 5B.3: no Android apenas a biblioteca partilhada vygo-editor (SDL_main) é
# empacotada; os executáveis desktop não têm uso no APK e puxariam símbolos
# NDK não resolvidos no link. Compilam só em desktop.
if(NOT ANDROID)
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
endif() # NOT ANDROID (executáveis desktop)

# Marco 3/4: o EDITOR 3D (viewport + hierarquia + inspector + gizmos + assets)
if(VYGO_BUILD_EDITOR)
    if(ANDROID)
        # 5B: biblioteca nativa carregada pela SDLActivity (Java) — o entry
        # é SDL_main exportado (gerado por SDL_main.h a partir do main())
        add_library(vygo-editor SHARED vygo-editor.cpp)
    else()
        add_executable(vygo-editor vygo-editor.cpp)
    endif()
    target_link_libraries(vygo-editor PRIVATE vygo_engine)
    # caminho absoluto das fixtures (asset demo da 1ª execução)
    target_compile_definitions(vygo-editor PRIVATE
        VYGO_EDITOR_FIXTURES="${CMAKE_SOURCE_DIR}/tests/fixtures/generated")
    if(WIN32)
        set_target_properties(vygo-editor PROPERTIES WIN32_EXECUTABLE OFF)
    endif()

    # -------------------------------------------------- Android (5B)
    if(ANDROID)
        # no Android o main entra por SDL_main (SDLActivity); biblioteca
        # partilhada com o runtime do editor + backend touch
        target_sources(vygo-editor PRIVATE
            android/vygo_android_jni.cpp
            android/vygo_android_editor_jni.cpp) # ETAPA 2: UI nativa
        target_compile_definitions(vygo-editor PRIVATE
            VYGO_ANDROID=1
            VYGO_EDITOR_FIXTURES="assets_fixtures")
        set_target_properties(vygo-editor PROPERTIES
            OUTPUT_NAME "vygo-editor"
            PREFIX "lib"     # libvygo-editor.so (esperado por getLibraries)
            SUFFIX ".so"
        )
        # assets: shaders + fixtures + scripts empacotados no APK
        # (copiados pelo Gradle para src/main/assets)
    endif()
endif()
