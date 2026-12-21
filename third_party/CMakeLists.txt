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
    set(SDL_AUDIO OFF CACHE BOOL "" FORCE)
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
