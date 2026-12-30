# FASE 4 — Física (VPhysics), V-Collisions e Modo Play

> Fase 4 completa. Este documento descreve **o que existe hoje**:
> núcleo de física partilhado (Jolt), corpos e colisores como
> componentes, wireframes no viewport, e o Modo Play nas duas UIs.

## Visão geral

```
┌────────────────────────────────────────────────────────────┐
│ UI ImGui (desktop)          UI Android Views (EditorUi.java)│
│        └────────────┬─────────────┘                        │
│              EditorCommands (fachada única)                 │
│              EnterPlay/PausePlay/ResumePlay/StopPlay/TickPlay│
│              + VBody/VCollider (inspector, comandos)        │
├────────────────────────────────────────────────────────────┤
│ ved::PlayMode ── fotografia da cena (JSON) + restauro exacto │
│ ved::Editor/SceneSerializer ── VBody/VCollider em .vscene   │
├────────────────────────────────────────────────────────────┤
│ vph::PhysicsWorld (VPhysics) — wrapper do Jolt Physics 5.3   │
│ third_party/jolt (MIT, CPU puro; NDK/MSVC/gcc/clang, C++20) │
└────────────────────────────────────────────────────────────┘
```

Regras de plataforma respeitadas: o núcleo (VPhysics/VEditor) é ÚNICO
para Android/Windows/Linux; as UIs (ImGui vs Android Views) só chamam
a fachada `EditorCommands`; o Jolt vive atrás de um pimpl (um único TU
da engine o inclui — nenhum header da VYGO espalha Jolt).

## Motor: Jolt Physics 5.3 (porquê)

- **Robustez comprovada** (usado em Horizon Forbidden West): contacto/
  dormência/estabilidade — o "cubo cai e assenta" funciona sem arte.
- **Tudo o que a fase pede** nativamente: corpos estáticos/dinâmicos/
  cinemáticos, massa/atrito/ressalto, gravidade por corpo
  (`gravityFactor`), formas caixa/esfera/cápsula/plano/malha (estática),
  sensores (triggers) com eventos entrar/sair, dormentes automáticos.
- **Compila nos 4 toolchains** exigidos: NDK r28 (arm64-v8a + x86_64),
  MSVC 2022 (/MD, runtime dinâmico como o resto da VYGO), gcc e clang.
- v5.3.0 em vez de 5.5+: a 5.5+ trouxe um pipeline GPU/Compute que
  a VYGO não usa; a API de corpos/formas/sensores é idêntica e a 5.3
  tem a menor superfície de integração. Vendorizada em
  `third_party/jolt` (MIT) — CI hermética, sem downloads.
- **Peso no APK** (medido na CI, APK debug, Jolt a `-O2`):
  `libvygo-editor.so` **arm64-v8a 6,65 → 8,86 MB (+2,21 MB)**;
  x86_64 +2,23 MB; APK debug completo **18,3 → 22,8 MB** (duas ABIs,
  `.so` não comprimidos no APK). Até ao bloco 3 eram ~0 KB — o linker
  só embute código referenciado e o Play Mode (bloco 4) é o primeiro
  a referenciar o VPhysics. Em Release o Jolt partilha LTO e fica
  abaixo disto.

## Passo fixo e gravidade

- Passo **FIXO 1/60 s** com acumulador (`PhysicsWorld::Advance`);
  `kMaxStepsPerAdvance = 8` descarta o excedente em vez de acumular
  dívida ("espiral da morte"); dt limitado a 0,25 s.
- Gravidade por defeito `(0, -9.81, 0)` (Y-up); por corpo: `gravityOn`
  liga/desliga (implementado com `gravityFactor` 0/1 do Jolt).

## Corpos (bloco 2) — `vo::VBody`

`type`: 0 estático / 1 rígido / 2 cinemático. `mass`, `friction`,
`restitution`, `gravityOn`. No inspector (ImGui e Android). Um por
objecto (arquitectura um-por-tipo). Sem `VCollider`, o corpo usa a
caixa da mesh (provider de bounds reais) no Play.

## V-Collisions (bloco 3) — `vo::VCollider`

- Formas: **caixa** (meia-largura por eixo), **esfera** (raio),
  **cápsula** (raio + meia-altura do cilindro), **plano** (quadrado
  finito, normal +Y local) e **malha** (asset builtin/importado —
  **só estática**; corpo rígido é rebaixado com aviso no terminal).
- `offset` + `offsetEulerDeg`: posição/rotação LOCAL do colisor.
- `trigger`: sensor — não bloqueia, dispara eventos entrar/sair.
- Escala: caixa/plano/malha seguem a escala do objecto POR EIXO;
  esfera/cápsula usam escala uniforme (maior eixo) — a MESMA regra no
  wireframe e no Play (WYSIWYG).
- Viewport (partilhado): **roxo** nas linhas comuns (2px, depth test);
  **seleccionado em roxo claro e GROSSO** (overlay 3px, sempre visível);
  **triggers amarelos**; botão para esconder (toolbar ImGui + ícone da
  topbar Android); **invisíveis no jogo**.
- Objectos só-com-colisor (ex. volumes de trigger) são apanhados pelo
  picking (AABB do colisor).

## Modo Play (bloco 4)

- **Play** (`EditorCommands::EnterPlay`): fotografia a cena (JSON em
  memória) e cria o mundo Jolt a partir de `VBody`+`VCollider`
  (triggers sem corpo entram como sensores estáticos; corpos
  desactivados ficam de fora).
- **Tick**: passo fixo + sincronização física→`VTransform` (corpos
  RÍGIDOS; hierarquias via inversa da world matrix do pai); triggers
  reportados no terminal (`VPH-210/211`).
- **Pausa/Continuar**: congela a simulação (acumulador incluído).
- **Parar**: destrói a física e **repõe a cena EXACTA** do snapshot —
  **sem marcar alterações** (o `dirty` da camada de comandos não muda;
  nada do play é gravado; o undo limpa-se porque os ids reciclam —
  decisão documentada no código).
- **Câmara da cena**: no play, o Runtime renderiza pela `VCamera`
  activa (fallback: orbital do editor se a cena não tiver câmara);
  grelha/eixos/gizmos/colisores invisíveis; sem órbita (a vista volta
  igual ao parar).
- **Segundo plano**: lifecycle != Running ⇒ a simulação PAUSA
  (Android `onPause`/minimizada). Autosave ignorado a jogar (a cena
  está em estado transitório).
- **Android**: botão ▶ na topbar; a jogar esconde topbar/barras/
  painéis — **ecrã inteiro na mesma janela, sem nova Activity** — e
  fica um overlay com Pausar/Parar/**Terminal** (os triggers VPH-2xx
  aparecem lá ao vivo). `EditorJni.play/pausePlay/stopPlay`.
- **Desktop**: separador **Edição | Jogo** na toolbar; a jogar resta
  só o overlay JOGO (Pausar/Continuar F6, Parar Esc, estatísticas).

## Serialização (bloco 5)

`VBody` e `VCollider` gravam/carregam em `.vscene` (JSON, v1 — campos
aditivos; **cenas antigas continuam a abrir**, campos em falta usam os
defeitos). Gravação atómica inalterada. Testes de ida-e-volta em disco
(hierarquia, câmara activa, todos os campos) na suite `fase4`.

## Testes (evidência)

- `tests/test_fase4.cpp` (30 testes, headless, 3 plataformas):
  gravidade, passo fixo/acumulador, **cubo cai e assenta**, assentar no
  plano/malha, formas, offset do colisor, **trigger dispara**,
  ressalto configurável, remoção/reciclagem, componente+serializer,
  cenas antigas, cores/camadas dos wireframes, picking, **play: assentar
  + trigger + restauro exacto com dirty igual + pausa + gravidade por
  corpo + malha rebaixada**, gravar/reabrir em disco.
- CI Linux (`build.yml`): passo `playtest E2E` — `--playtest` corre o
  editor com xvfb+lavapipe, entra em play, 5 s determinísticos a 60 Hz
  + 40 frames reais pela câmara da cena (screenshot), para e valida
  `PLAYTEST PASS` (assentou + disparou + cena idêntica + dirty igual).
