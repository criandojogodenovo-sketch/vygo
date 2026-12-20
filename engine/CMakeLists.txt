# =============================================================================
# VYGO Engine — biblioteca estática com todos os módulos do marco 1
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
    # VScene
    VScene/Source/Scene.cpp
    # VScript
    VScript/Source/ScriptRuntime.cpp
    # VRuntime
    VRuntime/Source/Runtime.cpp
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
