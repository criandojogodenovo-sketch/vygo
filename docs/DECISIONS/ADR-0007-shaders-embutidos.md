# ADR-0007 — Shaders embutidos em headers C++ (SPIR-V pré-compilado)

**Estado**: aceite · **Data**: 2026-12-21

## Contexto

O Marco 2 precisa de shaders reais compilados para SPIR-V. Opções:
compilar em build-time (requer glslc/glslang no sistema) ou pré-compilar
e embutir.

## Decisão

Fontes GLSL versionadas em `assets/shaders/src/`; o script
`scripts/compile_shaders.sh` compila com glslang (`--target-env vulkan1.1`)
e gera headers C++ (`assets/shaders/generated/*.spv.h`) com arrays
`uint32_t` constexpr. A engine inclui os headers — **zero dependência de
shaderc no build**.

## Justificação

- O CI Windows/Linux não precisa de SDK de shaders (o glslang só corre
  quando se altera um shader, em dev).
- SPIR-V versionado no repositório = builds 100% reproduzíveis.
- Binários `.spv` também ficam ao lado (para inspeção com spirv-dis).

## Regras

1. Editar **só** `assets/shaders/src/*.vert|frag`.
2. Correr `bash scripts/compile_shaders.sh [glslang]` após editar.
3. Os headers gerados são commitados (não gitignorados) — são fonte de
   verdade do build.
4. Shaders ativos: `basic` (sólido iluminado), `line` (linhas overlay).
