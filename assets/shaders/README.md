# Shaders VYGO

Diretório para os shaders SPIR-V do pipeline Vulkan.

**Estado (Marco 1): vazio por princípio.** O pipeline gráfico chega no
Marco 2 (ver ROADMAP.md); adicionar shaders sem pipeline para os carregar
seria fingir progresso.

Plano quando existirem:
- `basic.vert` / `basic.frag` — primeiro pipeline (triângulo colorido).
- Fonte GLSL versionada em `src/`, compilados para SPIR-V via `glslc`
  no CMake (alvo custom), binários `.spv` versionados junto do runtime.
