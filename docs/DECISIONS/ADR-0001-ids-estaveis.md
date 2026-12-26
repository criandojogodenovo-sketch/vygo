# ADR-0001 — IDs estáveis (handle índice+geração) em vez de ponteiros

**Estado**: aceite · **Data**: 2026-12-20

## Contexto

Objetos são criados/destruídos continuamente (cena, scripts Lua, futuros
assets). Guardar ponteiros crus gera dangling pointers; índices simples em
arrays confundem objeto novo com objeto reciclado.

## Decisão

`ObjectId` de 8 bytes: `{u32 index, u32 generation}`. Slots são reciclados e
a geração incrementa a cada reciclagem; handles antigos falham validação.
Geração 0 é reservada ao handle inválido.

## Consequências

+ Acesso O(1) via índice; validação O(1); tamanho fixo atravessa a fronteira
  Lua/C++ como inteiro packed (u64) — nunca ponteiros.
+ ObjectPool genérico reutilizável (cena hoje, assets/entities depois).
- Overhead de 4 bytes por handle vs. ponteiro cru — irrelevante.
- Ponteiros internos em cache (ex.: `m_transformCache`) têm de ser
  revalidados após mutações estruturais do pool (aceitável no marco 1;
  rever se pools começarem a realocar durante iteração).
