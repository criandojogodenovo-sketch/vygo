# =============================================================================
# VYGO Engine — biblioteca estática com todos os módulos
# =============================================================================
# VEditor (Marco 3): core sempre compilado; EditorUI (ImGui) apenas quando
# VYGO_BUILD_EDITOR=ON (headless de jogo dispensa a UI).
option(VYGO_BUILD_EDITOR "Compilar módulo VEditor (UI ImGui + editor)" ON)

set(VYGO_ENGINE_SOURCES
    # VCore
    VCore/Source/Time.cpp
    VCore/Source/EventBus.cpp
    # VDiagnostics
    VDiagnostics/Source/Diagnostics.cpp
    VDiagnostics/Source/CrashCapture.cpp
    VDiagnostics/Source/StdioCapture.cpp
    # VPlatform
    VPlatform/Source/Platform.cpp
    VPlatform/Source/PlatformSDL3.cpp
    VPlatform/Source/PlatformAndroid.cpp
    # VRenderer
    VRenderer/Source/Renderer.cpp
    VRenderer/Source/Swapchain.cpp
    VRenderer/Source/RenderSystem.cpp
    VRenderer/Source/Geometry.cpp
    VRenderer/Source/Gizmos.cpp
    VRenderer/Source/SceneRenderer.cpp
    # VScene
    VScene/Source/Scene.cpp
    # VObjects
    VObjects/Source/CameraController.cpp
    # VScript
    VScript/Source/ScriptRuntime.cpp
    # VRuntime
    VRuntime/Source/Runtime.cpp
    # VAssets (Marco 4)
    VAssets/Source/AssetPath.cpp
    VAssets/Source/MeshData.cpp
    VAssets/Source/GltfImporter.cpp
    VAssets/Source/AssetManager.cpp
    VAssets/Source/V3dFormat.cpp
    VAssets/Source/AsyncLoader.cpp
    VAssets/Source/AudioPreview.cpp
    # VRenderer M4: pool de texturas
    VRenderer/Source/TexturePool.cpp
    # VEditor (Marco 3) — core independente de UI
    VEditor/Source/Gizmo.cpp
    VEditor/Source/Editor.cpp
    VEditor/Source/EditorCommands.cpp
    VEditor/Source/SceneSerializer.cpp
    VEditor/Source/ProjectManager.cpp
    VEditor/Source/ColliderDrawing.cpp
    VEditor/Source/PlayMode.cpp
    # VPhysics (FASE 4) — wrapper do Jolt, escondido num pimpl
    VPhysics/Source/PhysicsWorld.cpp
)

if(VYGO_BUILD_EDITOR)
    list(APPEND VYGO_ENGINE_SOURCES VEditor/Source/EditorUI.cpp)
endif()

add_library(vygo_engine STATIC ${VYGO_ENGINE_SOURCES})

# shaders SPIR-V embutidos (headers gerados por scripts/compile_shaders.sh)
target_include_directories(vygo_engine PRIVATE
    ${CMAKE_SOURCE_DIR}/assets/shaders/generated
)

target_include_directories(vygo_engine PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/VCore/Include
    ${CMAKE_CURRENT_SOURCE_DIR}/VDiagnostics/Include
    ${CMAKE_CURRENT_SOURCE_DIR}/VPlatform/Include
    ${CMAKE_CURRENT_SOURCE_DIR}/VRenderer/Include
    ${CMAKE_CURRENT_SOURCE_DIR}/VScene/Include
    ${CMAKE_CURRENT_SOURCE_DIR}/VObjects/Include
    ${CMAKE_CURRENT_SOURCE_DIR}/VScript/Include
    ${CMAKE_CURRENT_SOURCE_DIR}/VRuntime/Include
    ${CMAKE_CURRENT_SOURCE_DIR}/VEditor/Include
    ${CMAKE_CURRENT_SOURCE_DIR}/VAssets/Include
    ${CMAKE_CURRENT_SOURCE_DIR}/VPhysics/Include
)

target_link_libraries(vygo_engine PUBLIC lua54 volk vulkan-headers nlohmann-json cgltf stb Jolt)

if(VYGO_BUILD_EDITOR)
    target_link_libraries(vygo_engine PUBLIC imgui)
    target_compile_definitions(vygo_engine PUBLIC VYGO_WITH_EDITOR=1)
endif()

# no Linux o loader Vulkan é carregado dinamicamente pelo volk (dlopen),
# mas linkamos dl para garantir os símbolos
if(UNIX AND NOT ANDROID)
    target_link_libraries(vygo_engine PUBLIC ${CMAKE_DL_LIBS})
endif()

# 5B.3: bibliotecas de sistema NDK que têm de constar no DT_NEEDED da
# libvygo-editor.so. A SDL3 static liga log/android/dl apenas como PRIVATE
# (third_party/sdl3/cmake/sdltargets.cmake) e essa dependência NÃO propaga
# para quem liga a archive; a bridge JNI (runtime/android/vygo_android_jni.cpp)
# também chama __android_log_print diretamente. Sem este bloco o
# System.loadLibrary("vygo-editor") falha com UnsatisfiedLinkError
# (__android_log_print / ANativeWindow_* / AAssetManager_*) e a app fecha
# logo ao abrir, antes de qualquer ecrã.
if(ANDROID)
    # log: __android_log_print (bridge JNI + SDL core)
    # android: ANativeWindow_* / AAssetManager_* (SDL Android video/filesystem)
    # dl: dlopen/dlsym (volk e SDL)
    # vulkan: entrada Vulkan (além do dlopen do volk)
    # EGL/GLESv2: objetos EGL da SDL Android podem ser puxados pela archive
    #   mesmo usando só Vulkan; sem DT_NEEDED equivalem a símbolos indefinidos.
    find_library(VYGO_NDK_LOG_LIB     log)
    find_library(VYGO_NDK_ANDROID_LIB android)
    find_library(VYGO_NDK_DL_LIB      dl)
    find_library(VYGO_NDK_VULKAN_LIB  vulkan)
    find_library(VYGO_NDK_EGL_LIB     EGL)
    find_library(VYGO_NDK_GLES2_LIB   GLESv2)
    target_link_libraries(vygo_engine PUBLIC
        ${VYGO_NDK_LOG_LIB}
        ${VYGO_NDK_ANDROID_LIB}
        ${VYGO_NDK_DL_LIB}
        ${VYGO_NDK_VULKAN_LIB}
        ${VYGO_NDK_EGL_LIB}
        ${VYGO_NDK_GLES2_LIB})
endif()

# backend SDL3 (quando vendorizada em third_party/sdl3)
if(VYGO_SDL3_AVAILABLE)
    target_sources(vygo_engine PRIVATE VPlatform/Source/PlatformSDL3.cpp)
    target_compile_definitions(vygo_engine PUBLIC VYGO_PLATFORM_SDL3)
    target_link_libraries(vygo_engine PUBLIC VYGO::SDL3)
    if(UNIX AND NOT APPLE AND NOT ANDROID)
        find_package(X11 REQUIRED)
        target_link_libraries(vygo_engine PUBLIC X11::X11 pthread)
    elseif(WIN32)
        target_link_libraries(vygo_engine PUBLIC user32 gdi32 shell32 ole32 uuid advapi32 setupapi)
    endif()
endif()
