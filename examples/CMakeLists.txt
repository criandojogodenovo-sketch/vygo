# =============================================================================
# VYGO — exemplos
# =============================================================================
# Exemplo mínimo: usa o runtime com um script próprio.
add_executable(vygo-example-minimal minimal/main.cpp)
target_link_libraries(vygo-example-minimal PRIVATE vygo_engine)

add_custom_command(TARGET vygo-example-minimal POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_SOURCE_DIR}/examples/minimal/rotating_cube.lua
            $<TARGET_FILE_DIR:vygo-example-minimal>/rotating_cube.lua
    COMMENT "copiando script do exemplo"
)
