# ADR-0002 — Camada de plataforma: SDL3 para desktop, ANativeActivity para Android

**Estado**: aceite (SDL3 adiado para o Marco 2) · **Data**: 2026-12-20

## Contexto

A VYGO precisa de janelas/input em Windows e Linux, integração com o ciclo
de vida Android, e criação de `VkSurfaceKHR`. Escrever 3 backends de SO à
mão é custo enorme sem benefício.

## Decisão

- **Desktop (Windows/Linux)**: SDL3. Licença Zlib; mantida ativamente;
  suporte Vulkan first-class (`SDL_Vulkan_CreateSurface`); input/áudio/
  janelas num pacote só; API C estável para o NDK também.
- **Android**: apesar de SDL3 compilar para Android, a integração com
  ANativeActivity + Storage Access Framework + ciclo de vida fino será
  direta (código Java/Kotlin mínimo + glue C), porque as exigências do
  editor Android (SAF, permissões, persistência URI) ultrapassam o que o
  SDL cobre confortavelmente.
- O backend **Headless** (já implementado) serve CI, testes e ferramentas.

## Por que não GLFW / raylib / SFML

- GLFW: sem suporte Android e sem áudio.
- raylib: é uma engine completa, não uma camada de plataforma — conflito
  de arquitetura.
- SFML: foco OpenGL, suporte Vulkan inexistente.

## Consequências

+ Uma API de janela para os dois desktops; Vulkan sem código de SO à mão.
- Dois caminhos de plataforma a manter (SDL3 + Android nativo) — aceito
  porque as exigências Android (SAF, lifecycle, APK) justificam via própria.
