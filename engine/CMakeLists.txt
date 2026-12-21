# =============================================================================
# VYGO Engine — biblioteca estática com todos os módulos
# =============================================================================
add_library(vygo_engine STATIC
    # VCore
    VCore/Source/Time.cpp
    VCore/Source/EventBus.cpp
    # VDiagnostics
    VDiagnostics/Source/Diagnostics.cpp
    # VPlatform
    VPlatform/Source/Platform.cpp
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
)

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
)

target_link_libraries(vygo_engine PUBLIC lua54 volk vulkan-headers)

# no Linux o loader Vulkan é carregado dinamicamente pelo volk (dlopen),
# mas linkamos dl para garantir os símbolos
if(UNIX AND NOT ANDROID)
    target_link_libraries(vygo_engine PUBLIC ${CMAKE_DL_LIBS})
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
