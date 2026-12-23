# Dependências da VYGO Engine

Todas as dependências estão **vendorizadas** em `third_party/` — o build é
reproduzível sem gestor de pacotes e funciona offline após o clone.

| Dependência | Versão | Licença | Papel | Por que esta |
|---|---|---|---|---|
| Lua | 5.4.7 | MIT | Linguagem de scripting dos jogos | Requisito do projeto; 5.4 é a versão atual estável; fonte C ANSI trivial de compilar em qualquer plataforma (incl. NDK) |
| volk | 1.3.296.0 | MIT | Meta-loader Vulkan | Carrega o loader e os entrypoints em runtime; remove a dependência de linkar `libvulkan`; usada por engines de produção |
| Vulkan-Headers | 1.3.296 | Apache-2.0 / MIT | Definições da API Vulkan | Headers oficiais Khronos; versão pinada para reprodutibilidade |
| SDL3 | 3.2.20 | Zlib | Janela/input/eventos desktop | Suporte Vulkan first-class (`SDL_Vulkan_CreateSurface`); mantida ativamente; uma camada para Win+Linux (ADR-0002/0005) |
| Dear ImGui | 1.92.5 | MIT | UI do editor | Padrão de facto para ferramentas de engines; backends SDL3+Vulkan oficiais; tema VYGO aplicado. Apenas no editor — `VYGO_BUILD_EDITOR=OFF` remove-a do build de jogo (ADR-0008) |
| nlohmann/json | 3.11.3 | MIT | Serialização `.vscene`/`project.vygo` | Header único, zero deps, multiplataforma (NDK/MSVC/GCC), erros com posição do byte (ADR-0009) |
| cgltf | 1.14 | MIT | Parser GLTF 2.0/GLB | C99 single-header; compila em qualquer toolchain (NDK incl.); validação própria; accessors tipados (ADR-0011) |
| stb_image | 2.30 | Domínio público / MIT | Descodificação de texturas | Header único; formatos comuns (PNG/JPG/TGA); zero deps; usado apenas com validação de tamanho |

## Avaliadas e rejeitadas (por agora)

| Opção | Decisão | Motivo |
|---|---|---|
| sol2 (bindings C++/Lua) | Rejeitada (ADR-0003) | Header-only mas pesada em tempo de compilação e binário; a API VYGO é pequena e o controlo direto da Lua C API dá contratos de erro exatos |
| GLM | Rejeitada | A matemática necessária é pequena e própria; rever quando shaders precisarem de headers partilhados |
| VulkanMemoryAllocator | Adiada | Sem alocações em volume ainda (buffers host-visible diretos); entra com meshes/materiais do Marco 3 |
| GLFW | Rejeitada | Sem Android e sem o pacote de eventos/gamas de SDL3 |
| Catch2/GTest | Rejeitadas | Micro-framework próprio (~60 linhas) suficiente; zero dependência extra |
| shaderc/glslc no build | Rejeitada (ADR-0007) | SPIR-V pré-compilado embutido em headers C++; glslang só em dev quando um shader muda |

## Licenças

- Código da VYGO: ver `LICENSE` (MIT).
- Lua 5.4.7: MIT — © 1994–2024 Lua.org, PUC-Rio (fonte em `third_party/lua54/`).
- volk: MIT — © 2018-2024 Arseny Kapoulkine.
- Vulkan-Headers: Apache-2.0 WITH LLVM-exception / MIT — Khronos Group.
- SDL3: Zlib — © 1997-2024 Sam Lantinga (fonte em `third_party/sdl3/`).

- Android (5B): NDK r28b (28.1.13356709), SDK platform 34,
  build-tools 34.0.0, cmake;3.31.6 (SDK), Gradle 8.9 + AGP 8.5.2,
  JDK 21 completo, androidx.core 1.13.1, documentfile 1.0.1.
  Vulkan via dispositivo (uses-feature vulkan.version required).
  libc++_shared; STL c++_shared.
