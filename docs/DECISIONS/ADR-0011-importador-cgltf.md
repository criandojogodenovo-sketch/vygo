# ADR-0011 — Importador GLTF: cgltf

**Estado**: aceite · **Data**: 2026-12-21

## Contexto

O Marco 4 exige importar GLTF 2.0 e GLB com meshes, materiais, texturas
e hierarquia, sem inventar um parser. Avaliação antes de escolher.

## Decisão

**cgltf v1.14** (vendorizada, MIT) — parser C99 single-header.

## Análise

| Critério | cgltf | tinygltf | fastgltf |
|---|---|---|---|
| Licença | MIT | MIT | MIT |
| C++20/NDK | C99 puro — trivial em qualquer toolchain | C++17, ok | C++20, requer mais |
| Peso | 1 header (~7k linhas) | 2 headers + stb | header + cpp |
| GLB | sim | sim | sim |
| Malformados | cgltf_validate + códigos de resultado | exceções/bool | exceções |
| Memória | alocação por callback configurável (arena possível) | usa vectors internos | vectors |
| Dependências | zero | embute stb (imagem) | zero |

- **cgltf** vence em peso/compatibilidade: C99 puro compila no NDK/MSVC
  sem esforço, e o callback de alocação permite arenas no futuro
  (streaming). A leitura de accessors (`cgltf_accessor_read_float`) já
  converte tipos/componentes — sem decodificação manual.
- **tinygltf** rejeitado: peso maior, decodifica imagens (não queremos
  — stb_image já existe para isso com melhor controlo de erros).
- **fastgltf** rejeitado: exige C++20 estrito e mais superfície de
  integração sem ganho para o nosso caso.

## Regras de integração (GltfImporter.cpp)

1. `cgltf_parse` → `cgltf_load_buffers(&opts, data, gltf_path)` — o
   3º parâmetro **é** o diretório base para uris relativas (bug real
   corrigido: passar nullptr não carrega .bin externos).
2. `cgltf_validate` antes de confiar em qualquer campo.
3. Todo accessor lido com validação de tipo/count; POSITION com NaN
   rejeitado; índices validados contra o intervalo de vértices.
4. Node → `ModelNode` com TRS extraído da matriz local da cgltf
   (`cgltf_node_transform_local` devolve 4x4; extraímos TRS — escala
   pelas colunas, quaternion pela 3x3).
5. Uma submesh por primitive; materiais por índice; texturas como
   `TextureRef` (path relativo — imagens incorporadas ficam
   `embedded://` e **não** são suportadas no M4 (documentado)).
6. Erros com `[ficheiro] import 'etapa': causa` — estágio sempre presente.

## Consequências

+ Import testável sem ficheiros (buffer em memória).
+ Fixtures de teste geradas por script (CC0) — sem assets de terceiros.
- Imagens incorporadas em GLB exigem o importador de disco (M5): a
  fixture de teste usa uri externo; embedded:// devolve "ausente".
