# Roadmap da VYGO Engine

Cada marco só é declarado concluído quando: compila, passa os testes e corre
no ambiente aplicável. Nada é declarado antecipadamente.

## Marco 1 — Fundação (CONCLUÍDO 2026-12-20)

- [x] VCore: tipos, ObjectId estável (índice+geração), ObjectPool, Clock,
      EventBus, matemática (Vec3/Quat/Mat4).
- [x] VDiagnostics: severidades, 15 módulos, códigos VXX-NNN, contexto,
      ConsoleSink + RingBufferSink, contadores.
- [x] VPlatform: interface completa + backend Headless (ciclo de vida,
      input, quit).
- [x] VRenderer: Vulkan via volk — instância, validação opcional, seleção
      pontuada de GPU, dispositivo lógico, fila gráfica; degradação honesta.
- [x] VScene/VObjects: hierarquia, destruição de subárvore, reparenting com
      deteção de ciclos, câmara ativa, componentes (Transform/Camera/
      MeshRenderer).
- [x] VScript: Lua 5.4, API `VYGO.Objects/Scene/Diagnostics/Time`,
      circuit breaker de erros.
- [x] VRuntime + `vygo-bootstrap` executável; 20 testes em CTest
      (9 core + 11 integração) a passar com ASan+UBSan.

## Marco 2 — Janela e viewport 3D (CONCLUÍDO 2026-12-21)

- [x] Auditoria do Marco 1: corrigidos 3 bugs reais (reset de `g_hub`,
      defines de plataforma do volk, contagem `m_aliveCount`) + colisões
      de nomes X11 (`DestroyAll`, `Status`) descobertas ao integrar SDL3.
- [x] Backend SDL3 da VPlatform: janela, eventos, input com códigos
      lógicos próprios, resize, ciclo de vida, `VkSurfaceKHR` (ADR-0005).
- [x] Swapchain completa: formatos/caps, FIFO/MAILBOX, imagens+views,
      depth D32→D24, framebuffers, recriação em resize.
- [x] Render pass + **2 pipelines** (sólido + linhas) com shaders GLSL→
      SPIR-V embutidos (ADR-0007), iluminação lambert + rim.
- [x] Geometria 3D real: cubo (24 vértices/normais/índices — testado
      unitariamente), grelha 10×10, eixos XYZ — **nada de triângulo
      solto apresentado como cubo**.
- [x] Câmara orbital (órbita/pan/zoom/WASD) com projeção Vulkan correta
      (Y-flip + depth 0..1, testada) e pitch limitado.
- [x] Integração cena→renderer: `SceneRenderer` consume VObjects; GizmoLayer
      (overlay) pronta para gizmos do editor.
- [x] 2 frames in flight, sync fences/semáforos, shutdown idempotente
      (double-free real apanhado e corrigido).
- [x] Modo offscreen + readback: testes de renderização real sem display.
- [x] Validado com ICD lavapipe/llvmpipe localmente (30 frames limpos em
      janela X11 virtual) e 29 testes em 4 suítes (ASan incluído).
- [x] CI com lavapipe+xvfb para validar Vulkan ponta a ponta.

## Marco 3 — Núcleo do Editor 3D (CONCLUÍDO 2026-12-21)

- [x] VEditor como módulo próprio: core sem UI (`Editor`, testável),
  UI ImGui com tema grafite/vermelho VYGO (ADR-0008/0010).
- [x] Hierarquia funcional: árvore, seleção, renomeação (duplo-clique),
  criar/apagar/duplicar (subárvore com " (copy)"), reparenting por
  drag&drop com rejeição de ciclos, tornar raiz.
- [x] Inspector: posição/rotação Euler/escala com validação de finitos,
  edição imediata na cena, componentes (VMeshRenderer, VCamera).
- [x] Gizmos 3D interativos REAIS: Move/Rotate/Scale com picking por
  raio, drag por projeção em plano, Local/Global, cancelamento,
  undo/redo; eixos XYZ coloridos + destaque âmbar; alvos ×1.8 em toque.
- [x] Sistema de componentes: consulta/adicionar/remover com unicidade;
  janela add-component com pesquisa e categorias (futuras previstas).
- [x] Projetos: criação da estrutura padrão, abrir/gravar/validar
  (`project.vygo`); cenas `.vscene` JSON versionado com escrita
  atómica e validação completa (corrompidos, IDs duplos, órfãos,
  ciclos, componentes futuros) — ADR-0009.
- [x] Picking no viewport (raycast AABB) sincronizado com hierarquia.
- [x] Integração por hooks (ADR-0010): overlay ImGui no render pass
  existente (sem 2º renderer), eventos SDL encaminhados, ciclo do
  Runtime preservado; `VYGO_BUILD_EDITOR=OFF` = engine sem UI.
- [x] Correções de fundação: `InputState::EndFrame` no ciclo (bug real
  M2), `Mat4::Inverse`, `Quat::ToEulerDegrees`, `SetParent`→raiz,
  `SetName`, `MutableInput`.
- [x] 50 testes em 6 suítes (21 novos: editor 11 + serialização 10),
  Release e ASan; editor validado end-to-end com janela real
  (lavapipe+xvfb) e screenshot validado por regiões.

## Marco 4 — Assets e materiais

- [ ] VAssets: carregamento de `.vscene` (JSON legível) + cache.
- [ ] Formato `.v3d` v1: header de metadados + blob binário (posições,
      normais, índices).
- [ ] Uniform buffers + descriptor sets (materiais dinâmicos, luzes).
- [ ] Texturas/samplers; meshes externas no VMeshRenderer; GLTF/GLB.
- [ ] Sandboxing de scripts (ambiente por script) + `VYGO.Input.*`.
- [ ] Editor: undo estrutural (criar/apagar/reparent), snap, consola.

## Marco 5 — Android

- [ ] Toolchain NDK no CMake (presets); backend ANativeActivity.
- [ ] Ciclo de vida Android real (Paused/Stopped testados).
- [ ] Editor mobile horizontal (layout compacto já existe; pinch, DPI,
      fontes próprias).
- [ ] Storage Access Framework para pasta de projetos (sem permissões
      irrestritas), cache privada, escrita atómica.
- [ ] APK de demonstração.

## Marco 6 — Física e gameplay

- [ ] VPhysics: corpos estáticos/dinâmicos, gravidade, colisores.
- [ ] `VYGO.Physics.*` + eventos `VYGO_OnCollision` reais.

## Marco 7+ (ordenar à medida da necessidade)

- VAnimation (timeline/tracks/keyframes/esquelética).
- VAudio (fontes, espacial, efeitos).
- Partículas; iluminação/sombras/HDRI/skybox/fog.
- VUI (biblioteca de interface própria) para o jogo em runtime.
- Exportação APK a partir do editor.
