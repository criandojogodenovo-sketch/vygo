# =============================================================================
# VYGO Engine — CMake raiz
# Plataformas: Android (NDK), Windows, Linux. C++20. Vulkan (volk).
# =============================================================================
cmake_minimum_required(VERSION 3.24)

project(VYGO VERSION 0.1.0
        DESCRIPTION "VYGO Engine — engine 3D multiplataforma (Android/Windows/Linux)"
        LANGUAGES C CXX)

# ------------------------------------------------------------------- opções
option(VYGO_BUILD_TESTS    "Construir testes automatizados" ON)
option(VYGO_BUILD_EXAMPLES "Construir exemplos" ON)
option(VYGO_ENABLE_ASAN    "AddressSanitizer + UBSan (desktop, debug)" OFF)

# ------------------------------------------------------------------ padrões
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

if(MSVC)
    add_compile_options(/W4 /permissive- /MP)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

if(VYGO_ENABLE_ASAN AND NOT ANDROID)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

# ---------------------------------------------------------------- plataforma
if(ANDROID)
    add_compile_definitions(VYGO_PLATFORM_ANDROID)
elseif(WIN32)
    add_compile_definitions(VYGO_PLATFORM_WINDOWS)
elseif(UNIX)
    add_compile_definitions(VYGO_PLATFORM_LINUX)
endif()

# ============================================================== third_party
add_subdirectory(third_party)

# ================================================================== engine
add_subdirectory(engine)

# ================================================================ runtime
add_subdirectory(runtime)

# ================================================================= tests
if(VYGO_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# ============================================================== exemplos
if(VYGO_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

# resumo
message(STATUS "==============================================")
message(STATUS "VYGO Engine ${PROJECT_VERSION}")
message(STATUS "  plataforma : ${CMAKE_SYSTEM_NAME}")
message(STATUS "  build type : ${CMAKE_BUILD_TYPE}")
message(STATUS "  testes     : ${VYGO_BUILD_TESTS}")
message(STATUS "  exemplos   : ${VYGO_BUILD_EXAMPLES}")
message(STATUS "==============================================")
