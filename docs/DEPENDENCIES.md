# Dependências da VYGO Engine

Todas as dependências estão **vendorizadas** em `third_party/` — o build é
reproduzível sem gestor de pacotes e funciona offline após o clone.

| Dependência | Versão | Licença | Papel | Por que esta |
|---|---|---|---|---|
| Lua | 5.4.7 | MIT | Linguagem de scripting dos jogos | Requisito do projeto; 5.4 é a versão atual estável; fonte C ANSI trivial de compilar em qualquer plataforma (incl. NDK) |
| volk | 1.3.296.0 | MIT | Meta-loader Vulkan | Carrega o loader e os entrypoints em runtime; remove a dependência de linkar `libvulkan`; usada por engines de produção |
| Vulkan-Headers | 1.3.296 | Apache-2.0 / MIT | Definições da API Vulkan | Headers oficiais Khronos; versão pinada para reprodutibilidade |

## Avaliadas e rejeitadas (por agora)

| Opção | Decisão | Motivo |
|---|---|---|
| sol2 (bindings C++/Lua) | Rejeitada (ADR-0003) | Header-only mas pesada em tempo de compilação e binário; a API VYGO é pequena e o controlo direto da Lua C API dá contratos de erro exatos |
| GLM | Rejeitada | A matemática necessária no marco 1 é pequena e própria; rever quando shaders precisarem de headers partilhados |
| VulkanMemoryAllocator | Adiada | Não há alocação de buffers/images ainda; adicionar sem uso é dependência morta (entra no Marco 3) |
| SDL3 | Adiada (ADR-0002) | Escolhida para janelas desktop no Marco 2; adicionar agora seria código não exercitado |
| Catch2/GTest | Rejeitadas | Micro-framework próprio (~60 linhas) suficiente; zero dependência extra |

## Licenças

- Código da VYGO: ver `LICENSE` (MIT).
- Lua 5.4.7: MIT — © 1994–2024 Lua.org, PUC-Rio (fonte em `third_party/lua54/`).
- volk: MIT — © 2018-2024 Arseny Kapoulkine.
- Vulkan-Headers: Apache-2.0 WITH LLVM-exception / MIT — Khronos Group.
