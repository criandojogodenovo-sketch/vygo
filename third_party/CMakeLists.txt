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
target_compile_definitions(volk PUBLIC VK_USE_PLATFORM_WIN32_KHR=0) # placeholder; plataformas definem as suas
if(MSVC)
    target_compile_options(volk PRIVATE /W0)
else()
    target_compile_options(volk PRIVATE -w)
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
