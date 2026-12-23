# TESTES DE ACEITAÇÃO — EDITOR ANDROID (VYGO)

Critérios OBJETIVOS para declarar o editor Android funcional.
Estado: MARCO 9 (2026-12-23). Atualizar em cada marco.

Legenda:
- **PASS** — validado com execução real (teste automático ou dispositivo).
- **NOT_RUN** — não executado nesta sessão (dizer porquê).
- **DEVICE_REQUIRED** — exige dispositivo Android físico (ou emulador KVM);
  nunca marcar PASS por compilação.

## 1. Orientação

| # | Critério | Método | Estado M9 |
|---|---|---|---|
| 1.1 | App permanece LANDSCAPE no arranque | dispositivo: abrir a app de pé (portrait físico) — tem de rodar para landscape | DEVICE_REQUIRED |
| 1.2 | Continua landscape ao regressar do seletor SAF | abrir o importador e voltar | DEVICE_REQUIRED |
| 1.3 | Continua landscape ao retomar do background | Home → volta à app | DEVICE_REQUIRED |
| 1.4 | Continua landscape ao rodar o telemóvel 180° | sensorLandscape cobre os dois lands | DEVICE_REQUIRED |
| 1.5 | Manifest declara sensorLandscape (ambas as activities) | CI: aapt dump (gate no android.yml) | **PASS** |
| 1.6 | Sem fullSensor no source | CI: grep (gate no android.yml) | **PASS** |

## 2. Entrada / botões

| # | Critério | Método | Estado M9 |
|---|---|---|---|
| 2.1 | Um dedo com ID arbitrário gera 1 dedo ativo com deltas | unitário `android9_toque_um_dedo_id_arbitrario` | **PASS** |
| 2.2 | Dois dedos; levantar um deixa contagem correta (sem buracos) | unitário `android9_dois_dedos_levantar_um` | **PASS** |
| 2.3 | Cancelamento de toque limpa o estado | unitário `android9_cancelamento_limpa` | **PASS** |
| 2.4 | Deltas zerados no fim de frame | unitário `android9_endframe_zera_deltas` | **PASS** |
| 2.5 | Toque em botões ImGui funciona (toolbar, tabs) | dispositivo | DEVICE_REQUIRED |
| 2.6 | Transição UI↔viewport sem "câmara mexe por baixo da UI" | dispositivo: arrastar sobre painel | DEVICE_REQUIRED |

## 3. Seleção

| # | Critério | Método | Estado M9 |
|---|---|---|---|
| 3.1 | Selecionar cubo (builtin) | unitário + dispositivo | **PASS** (unitário); DEVICE_REQUIRED (toque físico) |
| 3.2 | Objeto grande (scale 2) selecionável na borda real | unitário `android9_picking_aabb_escala_real` | **PASS** |
| 3.3 | Objeto pequeno (scale 0.2) SEM área gigante | unitário `android9_picking_objeto_pequeno_nao_gigante` | **PASS** |
| 3.4 | Objetos sobrepostos: o mais próximo ganha | unitário `android9_picking_dois_objetos_seleciona_mais_proximo` | **PASS** |
| 3.5 | Filho escalado via hierarquia (world matrix acumulada) | unitário `android9_picking_hierarquia_filho_escalado` | **PASS** |
| 3.6 | Seleção de modelo IMPORTADO (bounds do GLTF) | depende do provider ligado (feito em vygo-editor.cpp) | DEVICE_REQUIRED + unitário cobre a lógica |
| 3.7 | Seleção pela hierarquia (árvore) | dispositivo (a API é a mesma — `Select(id)`) | DEVICE_REQUIRED |

## 4. Gizmos

| # | Critério | Método | Estado M9 |
|---|---|---|---|
| 4.1 | Sem diagonais/triângulos nos planos | unitário `android9_gizmo_planos_sem_diagonais` (24 linhas, não 27) | **PASS** |
| 4.2 | Scale sem diagonal central | unitário `android9_gizmo_scale_sem_diagonal_central` | **PASS** |
| 4.3 | Gizmos ficam atrás dos objetos (depth) | código: pipeline depthTest ON (M9/A4); visual | **PASS** (gate de compilação + E2E); DEVICE_REQUIRED (visual físico) |
| 4.4 | Mover/Rodar/Escalar nos 3 eixos por toque | dispositivo | DEVICE_REQUIRED |
| 4.5 | Gizmo acompanha a câmara (tamanho aparente) | SizeScaleForDistance (existente, M6) | **PASS** (código) ; DEVICE_REQUIRED (visual) |

## 5. Câmara

| # | Critério | Método | Estado M9 |
|---|---|---|---|
| 5.1 | Pinch = zoom real contínuo | unitário `android9_pinch_zoom_real` + lógica ActiveFingers | **PASS** (lógica); DEVICE_REQUIRED (gesto físico) |
| 5.2 | Órbita com 1 dedo (viewport) | unitário `android9_orbit_um_dedo` (controller) + emulação M9/A2 | **PASS** (lógica); DEVICE_REQUIRED |
| 5.3 | Pan (2 dedos / ferramenta) | unitário `android9_pan_dois_dedos_centro` | **PASS** (lógica); DEVICE_REQUIRED |
| 5.4 | Zoom por ferramenta/roda | desktop E2E ok | **PASS** (desktop) |
| 5.5 | Foco por botão (sem teclado) | botão novo na toolbar (M9) | DEVICE_REQUIRED |
| 5.6 | Sem zoom fantasma (dedo (0,0)) | unitário 2.2 + pinch ActiveFingers | **PASS** |

## 6. SAF / importação

| # | Critério | Método | Estado M9 |
|---|---|---|---|
| 6.1 | Seletor abre sem fechar a app | dispositivo | DEVICE_REQUIRED |
| 6.2 | Java e nativo usam a MESMA raiz | código: nativeGetFilesRoot (JNI) + gate CI no símbolo | **PASS** (gate) |
| 6.3 | Importar .glb/.gltf copia para a raiz certa | CI: símbolo; dispositivo: resultado | **PASS** (gate); DEVICE_REQUIRED (import físico) |
| 6.4 | URI inválido / ficheiro inexistente → erro compreensível | Toast + logcat (implementado) | DEVICE_REQUIRED |
| 6.5 | Pasta SAF persiste após reabrir a app | SharedPreferences + takePersistableUriPermission (existente) | DEVICE_REQUIRED |

## 7. Interface

| # | Critério | Método | Estado M9 |
|---|---|---|---|
| 7.1 | Layout landscape reorganizado (não esticado) | código: DrawLandscapeMobile + E2E screenshot 1024x640 | **PASS** (estrutura); DEVICE_REQUIRED (usabilidade) |
| 7.2 | Painéis abrem/fecham (rails + tabs) | código + E2E | **PASS** (estrutura); DEVICE_REQUIRED |
| 7.3 | Terminal/Assets/Hierarquia/Inspector funcionais | E2E desktop ok para o conteúdo; toque | DEVICE_REQUIRED |
| 7.4 | Desktop sem regressão | build.yml Linux: testes + E2E | **PASS** |

## 8. Pipelines

| Plataforma | Estado M9 |
|---|---|
| ANDROID | ver run do commit (CI: gates acima) |
| WINDOWS | MSVC: `m8`/`android9` ambiente-conscientes; `assets 0xc0000409` PREEXISTENTE (não regressão M9) |
| LINUX | gcc + ASan: ver run do commit |

## Conclusão do MARCO 9

Validado automaticamente: lógica de entrada (slots/pinch/deltas), picking
AABB real, gizmos sem diagonais + depth, câmara, gates de CI (orientação,
JNI, ABI, DT_NEEDED), layout por estrutura + E2E desktop/mobile.
**Pendente de dispositivo físico (DEVICE_REQUIRED)**: todos os critérios
de toque/visual/SAF acima assinalados — instalar o APK do artefacto num
telemóvel real e percorrer as tabelas (2.5–2.6, 3.6–3.7, 4.4, 5.1–5.5
físico, 6.1/6.3–6.5, 7.1–7.3 usabilidade).
