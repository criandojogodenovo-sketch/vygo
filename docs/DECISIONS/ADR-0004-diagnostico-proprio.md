# ADR-0004 — Diagnóstico próprio em vez de log genérico

**Estado**: aceite · **Data**: 2026-12-20

## Contexto

O pedido é explícito: "evitar uma API de logs genérica". Um `Log(msg)` não
identifica módulo, código, severidade nem contexto — inútil para diagnosticar
uma engine em produção.

## Decisão

`VDiagnostics` com:
- Severidade (5 níveis), **módulo** (15 módulos VYGO com prefixo VXX),
  **código** `VXX-NNN` declarável por macro, mensagem, contexto de código
  (`__FILE__/__LINE__/__func__` opcionais) e campo `detail` (ex.: asset).
- Carimbo de tempo/frame (`Stamp`) para correlacionar com o gameplay.
- Sinks: consola (ANSI opcional) + ring buffer 2048 (editor/testes).
- Contadores por severidade com resumo no encerramento.

## Consequências

+ Qualquer registo identifica responsável e momento; o editor futuro filtra
  por módulo/severidade sem mudar a API.
- Registo um pouco mais verboso que um log — compensado pelo ganho de
  diagnóstico.
