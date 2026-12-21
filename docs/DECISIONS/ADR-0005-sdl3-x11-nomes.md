# ADR-0005 — SDL3 como camada de janela desktop; X11 colisões de nomes

**Estado**: aceite · **Data**: 2026-12-21

## Contexto

O Marco 2 exige janela real + eventos + superfície Vulkan em Windows/Linux.
A SDL3 3.2.20 foi vendorizada (`third_party/sdl3`, licença Zlib).

## Decisão

1. **Backend SDL3 na VPlatform** (`PlatformSDL3.cpp`): todo o SDL vive num
   único ficheiro; a interface `IPlatform` + `ISDL3Surface` esconde o backend
   do resto da engine. Nenhum `#include <SDL3/...>` fora da VPlatform.
2. **Nomes VYGO blindados contra X11**: `X11/X.h` define macros `DestroyAll`,
   `Status`, `Bool`, `None`, `True`, `False` que colidem com métodos VYGO
   quando volk ativa `VK_USE_PLATFORM_XLIB_KHR` (vulkan.h → Xlib.h → X.h).
   Renomeámos `ObjectPool::DestroyAll` → `DestroyAllSlots` e
   `Runtime::Status()` → `Runtime::SubsystemState()`. Regra: **nunca usar
   estes identificadores** em headers VYGO.
3. **SDL3 3.2.20 removeu `SDL_TRUE/SDL_FALSE`** — usar `bool` de C++.

## Consequências

+ Uma única dependência de janela para Win/Linux; `SDL_Vulkan_CreateSurface`
  elimina código de SO manual.
+ Superfície Vulkan pedida via `ISDL3Surface` (inversão de dependência).
- Fuga de 50 bytes **dentro da libX11** (caches internos de XOpenDisplay,
  reportada pelo ASan no encerramento): conhecida da biblioteca, não do
  código VYGO. Registada aqui para não ser "caçada" de novo.
