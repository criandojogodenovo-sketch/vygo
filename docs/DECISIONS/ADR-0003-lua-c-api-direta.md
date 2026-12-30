# ADR-0003 — Lua C API direta em vez de sol2

**Estado**: aceite · **Data**: 2026-12-20

## Contexto

A VYGO expõe a API `VYGO.*` a scripts Lua 5.4. As opções: sol2 (bindings
C++ idiomáticos, header-only, MIT) ou a Lua C API diretamente.

## Decisão

Lua C API direta. As funções da API VYGO são poucas, com contratos exatos
documentados (SCRIPTING_API.md); o registo manual (`lua_pushcfunction` +
`lua_setfield`) é ~1 linha por função e mantém o binário pequeno —
relevante para Android.

## Motivação contra sol2 (neste momento)

- Binário/tempo de compilação: sol2 é notória por templates pesados.
- Contratos de erro: queremos `nil, msg` em Create/Destroy e `luaL_error`
  nas transformações — controlo explícito, não conversões automáticas.
- A API é estável e pequena; o custo de manutenção manual é baixo.

## Consequências

+ Zero dependência extra; compilação rápida; binário mínimo.
- Mais código manual à medida que a API crescer — se passar de ~50 funções,
  reavaliar sol2 ou um gerador de bindings.
