# ADR-0009 — Serialização .vscene em JSON (nlohmann/json)

**Estado**: aceite · **Data**: 2026-12-21

## Contexto

Cenas e projetos têm de ser **texto legível**, versionados, validáveis
e seguros contra interrupções. Formatos avalizados: JSON (nlohmann),
TOML (toml++), YAML (yaml-cpp), parser próprio.

## Decisão

**JSON via nlohmann/json 3.11.3** (header-only, MIT, vendorizada como
`third_party/nlohmann/json.hpp`) para `.vscene` e `project.vygo`.

## Justificação

- **Requisito do produto**: texto legível — todos os candidatos servem;
  JSON tem o melhor equilíbrio.
- **Biblioteca**: nlohmann/json é o padrão de facto C++ (MIT, header
  único ~25k linhas, zero dependências, compila em Android NDK/MSVC/
  GCC/Clang, parse com posição de erro).
- **yaml-cpp** rejeitado: licença MIT ok mas API mais frágil, erros de
  indentação silenciosos (pior para hand-editing por utilizadores).
- **toml++** rejeitado: ótimo para config, sem vantagem para dados
  hierárquicos de cena; ecossistema menor.
- **Parser próprio** rejeitado explicitamente (o marco pede para não
  improvisar um parser frágil).

## Regras do formato (ver PROJECT_FORMAT.md)

1. Marcadores `vygo_scene`/`vygo_project` rejeitam ficheiros errados.
2. `version` u32; builds recusam versões superiores com mensagem clara.
3. IDs do ficheiro são **locais ao ficheiro** (relações); IDs runtime
   são regenerados no load — o bug do mapeamento id-ficheiro→id-novo
   foi apanhado pelos testes (ciclo A↔B rejeitado corretamente).
4. Componentes desconhecidos **ignorados** (compatibilidade futura).
5. Gravação **atómica**: `.tmp` + `rename()` POSIX.
6. Validação antes de mutação: load falho nunca deixa cena meia-carregada.

## Consequências

+ Diffs git legíveis; hand-editing seguro (erros reportados com byte).
+ Testes cobrem: round-trip, corrompidos, IDs duplicados, órfãos,
  ciclos, versão futura, componentes desconhecidos.
- Números float com precisão completa (1.200000047...) — aceitável
  (exatidão de round-trip > estética); arredondamento no futuro se
  necessário.
