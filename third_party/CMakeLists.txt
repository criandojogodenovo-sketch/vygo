# =============================================================================
# VYGO — third_party: Lua 5.4, volk, Vulkan-Headers (vendorizados)
# =============================================================================
# Lua 5.4 (MIT) — runtime de scripting
add_library(lua54 STATIC
    lua54/lapi.c
    lua54/lcode.c
    lua54/lctype.c
    lua54/ldebug.c
    lua54/ldo.c
    lua54/ldump.c
    lua54/lfunc.c
    lua54/lgc.c
    lua54/llex.c
    lua54/lmem.c
    lua54/lobject.c
    lua54/lopcodes.c
    lua54/lparser.c
    lua54/lstate.c
    lua54/lstring.c
    lua54/ltable.c
    lua54/ltm.c
    lua54/lundump.c
    lua54/lvm.c
    lua54/lzio.c
    lua54/lauxlib.c
    lua54/lbaselib.c
    lua54/lcorolib.c
    lua54/ldblib.c
    lua54/liolib.c
    lua54/lmathlib.c
    lua54/loslib.c
    lua54/lstrlib.c
    lua54/ltablib.c
    lua54/lutf8lib.c
    lua54/loadlib.c
    lua54/linit.c
)
target_include_directories(lua54 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lua54)
if(MSVC)
    target_compile_options(lua54 PRIVATE /W0)
else()
    target_compile_options(lua54 PRIVATE -w)
endif()

# volk (MIT) — meta-loader Vulkan
add_library(volk STATIC volk/volk.c)
target_include_directories(volk PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/volk
    ${CMAKE_CURRENT_SOURCE_DIR}/vulkan-headers/include
)
# plataformas Vulkan: só os backends de superfície realmente usados (via SDL3)
if(WIN32)
    target_compile_definitions(volk PUBLIC VK_USE_PLATFORM_WIN32_KHR)
elseif(ANDROID)
    target_compile_definitions(volk PUBLIC VK_USE_PLATFORM_ANDROID_KHR)
elseif(APPLE)
    target_compile_definitions(volk PUBLIC VK_USE_PLATFORM_METAL_EXT)
elseif(UNIX)
    target_compile_definitions(volk PUBLIC
        VK_USE_PLATFORM_XLIB_KHR VK_USE_PLATFORM_WAYLAND_KHR)
endif()
if(MSVC)
    target_compile_options(volk PRIVATE /W0)
else()
    target_compile_options(volk PRIVATE -w)
endif()

# ------------------------------------------------------------- SDL3 (Zlib)
# Opção 1 (default): usar SDL3 vendorizada em third_party/sdl3 se existir
# (CI e dev clonam-na; ver docs/BUILD_INSTRUCTIONS.md).
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/sdl3/CMakeLists.txt)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
    set(SDL_VULKAN ON CACHE BOOL "" FORCE)
    set(SDL_RENDER OFF CACHE BOOL "" FORCE)
    # Bloco 3: áudio LIGADO — a pré-audição (OGG/WAV) vive no NÚCLEO
    # (AudioPreview, VAssets) e usa a SDL AudioStream nas 3 plataformas;
    # as UIs (ImGui/Android Views) só chamam Play/Stop.
    set(SDL_AUDIO ON CACHE BOOL "" FORCE)
    set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
    set(SDL_JOYSTICK OFF CACHE BOOL "" FORCE)
    set(SDL_HAPTIC OFF CACHE BOOL "" FORCE)
    set(SDL_HIDAPI OFF CACHE BOOL "" FORCE)
    set(SDL_SENSOR OFF CACHE BOOL "" FORCE)
    set(SDL_POWER OFF CACHE BOOL "" FORCE)
    set(SDL_DIALOG OFF CACHE BOOL "" FORCE)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    add_subdirectory(sdl3 EXCLUDE_FROM_ALL)
    # SDL3::* são ALIAS no 3.2.20 — alias direto ao alvo concreto SDL3-static
    add_library(VYGO::SDL3 ALIAS SDL3-static)
    set(VYGO_SDL3_AVAILABLE ON PARENT_SCOPE)
    message(STATUS "VYGO: SDL3 vendorizada em third_party/sdl3")
else()
    message(STATUS "VYGO: SDL3 ausente — build headless (backend SDL3 desativado)")
    set(VYGO_SDL3_AVAILABLE OFF PARENT_SCOPE)
endif()

# Vulkan-Headers — header-only; interface para include path
add_library(vulkan-headers INTERFACE)
target_include_directories(vulkan-headers INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/vulkan-headers/include)

# ------------------------------------------------------- Dear ImGui (MIT)
# UI do editor (ADR-0008): núcleo + backends SDL3 (input) e Vulkan (render).
set(VYGO_IMGUI_SRC
    imgui/imgui.cpp
    imgui/imgui_draw.cpp
    imgui/imgui_tables.cpp
    imgui/imgui_widgets.cpp
    imgui/imgui_demo.cpp   # demo: útil para referência; ~400KB de binário
    imgui/backends/imgui_impl_vulkan.cpp
)
if(TARGET SDL3-static) # SDL3 vendorizada no mesmo configure
    list(APPEND VYGO_IMGUI_SRC imgui/backends/imgui_impl_sdl3.cpp)
endif()
add_library(imgui STATIC ${VYGO_IMGUI_SRC})
target_include_directories(imgui PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/imgui
    ${CMAKE_CURRENT_SOURCE_DIR}/imgui/backends
)
target_link_libraries(imgui PUBLIC vulkan-headers)
target_compile_features(imgui PUBLIC cxx_std_20)
# backend Vulkan usa os function pointers do volk (carregados pela engine):
# evita o loader próprio (ponteiros NULL => crash em vkGetPhysicalDeviceProperties)
target_compile_definitions(imgui PRIVATE
    IMGUI_IMPL_VULKAN_USE_VOLK
    "IMGUI_IMPL_VULKAN_VOLK_FILENAME=<volk.h>")
target_include_directories(imgui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/volk)
if(TARGET SDL3-static)
    target_link_libraries(imgui PUBLIC SDL3-static)
    set(VYGO_IMGUI_HAS_SDL3 ON)
else()
    set(VYGO_IMGUI_HAS_SDL3 OFF)
    message(STATUS "VYGO: ImGui sem backend SDL3 (build headless)")
endif()

# ------------------------------------------------------ nlohmann/json (MIT)
# Serialização .vscene (ADR-0009): header-only.
add_library(nlohmann-json INTERFACE)
target_include_directories(nlohmann-json INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})

# ---------------------------------------------------- cgltf v1.14 (MIT)
# Parser GLTF 2.0/GLB em C99 header-only (ADR-0011): implementação num TU
# próprio (cgltf_impl.cpp) para não poluir os TUs da engine.
add_library(cgltf INTERFACE)
target_include_directories(cgltf INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/cgltf)

# -------------------------------------------------------------- stb (cont.)
# Descodificação de texturas (PNG/JPG/TGA...) para o pipeline de assets.
add_library(stb INTERFACE)
target_include_directories(stb INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})

# ------------------------------------------------------- Jolt Physics (MIT)
# FASE 4 (VPhysics): motor de física 3D partilhado Android/Windows/Linux.
# v5.3.0 — CPU puro (o pipeline GPU/Compute da 5.5+ não é necessário; a API
# de corpos/formas/sensores é idêntica). Compila com NDK r28, MSVC 2022,
# gcc e clang (C++20). Opções OBRIGATÓRIAS:
# - ENABLE_ALL_WARNINGS OFF: o Jolt compila-se com -Wall -Werror (e
#   herdava o -Wpedantic/-Wextra da raiz => ruído/falha);
# - USE_STATIC_MSVC_RUNTIME_LIBRARY OFF: runtime /MD como o resto da
#   VYGO (misturar /MT com /MTd dava LNK2038 no MSVC);
# - JPH_ENABLE_VULKAN OFF: o Jolt não abre Vulkan próprio (volk da vygo);
# - FLOATING_POINT_EXCEPTIONS_ENABLED OFF: sem FPE activas no Debug;
# - DEBUG_RENDERER/PROFILER_IN_DEBUG_AND_RELEASE OFF: código extra que
#   só serve quem usa o JoltViewer — peso a menos no APK;
# - ENABLE_OBJECT_STREAM OFF: serialização RTTI própria do Jolt, não usada.
set(ENABLE_ALL_WARNINGS                     OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MSVC_RUNTIME_LIBRARY         OFF CACHE BOOL "" FORCE)
set(JPH_ENABLE_VULKAN                       OFF CACHE BOOL "" FORCE)
set(FLOATING_POINT_EXCEPTIONS_ENABLED       OFF CACHE BOOL "" FORCE)
set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE     OFF CACHE BOOL "" FORCE)
set(PROFILER_IN_DEBUG_AND_RELEASE           OFF CACHE BOOL "" FORCE)
set(ENABLE_OBJECT_STREAM                    OFF CACHE BOOL "" FORCE)
set(ENABLE_INSTALL                          OFF CACHE BOOL "" FORCE)
set(USE_AVX512                              OFF CACHE BOOL "" FORCE)
# (os alvos UnitTests/Samples/Viewer do Jolt desligam-se sozinhos quando
#  o CMakeLists dele é incluído como subdirectório — ver guarda no topo)
add_subdirectory(jolt/Build jolt-build EXCLUDE_FROM_ALL)
# warnings de terceiros silenciados: -w vem DEPOIS de -Wall/-Wextra/
# -Wpedantic da raiz e vence (MSVC: /w vem depois de /W4 e vence)
if(MSVC)
    target_compile_options(Jolt PRIVATE /w)
else()
    target_compile_options(Jolt PRIVATE -w)
endif()
# APK debug: Jolt OTIMIZADO mesmo em Debug. O Jolt 5.3 força -O0 no
# CMAKE_CXX_FLAGS_DEBUG (OVERRIDE_CXX_FLAGS) e um Jolt -O0 multiplica o
# peso do libvygo-editor.so por várias vezes sem depurar código VYGO.
# -O2 depois de -O0 vence (última flag de optimização manda).
if(MSVC)
    target_compile_options(Jolt PRIVATE $<$<CONFIG:Debug>:/O2>)
else()
    target_compile_options(Jolt PRIVATE $<$<CONFIG:Debug>:-O2>)
endif()

# no Linux, o loader real do sistema é usado em runtime (libvulkan.so.1)
if(UNIX AND NOT ANDROID)
    find_library(VULKAN_LOADER vulkan)
    if(VULKAN_LOADER)
        message(STATUS "Vulkan loader do sistema: ${VULKAN_LOADER}")
    else()
        message(STATUS "Vulkan loader do sistema nao encontrado (volk fara fallback)")
    endif()
    # nada a linkar: volk carrega dinamicamente via dlopen
endif()
