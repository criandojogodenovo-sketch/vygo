# VYGO Android Diagnostic (Marco 5B.4)

Infraestrutura **permanente e reprodutível** para diagnosticar o arranque da
app Android da VYGO. Não é um atalho sobre `adb logcat`: combina gate estático
do APK, catálogo de checkpoints de arranque, captura forense (logcat/crash/
tombstones/GPU/mapas de processo), matriz de testes de ciclo de vida e relatório
por execução.

Princípios (regras 8–9 do marco):

- **Compilação ≠ funcionamento**: o gate estático verifica `DT_NEEDED`,
  símbolos exportados e ABIs antes de qualquer claims de runtime.
- **Sem invenção**: sem dispositivo/emulador, os testes ficam `SKIPPED` com
  motivo; checkpoints sem evidência ficam `MISSING`/`INFO`, nunca `PASS`.
- **Emulação ≠ device físico**: o modo `physical` via ADB é separado;
  resultados de um não são atribuídos ao outro.
- O motor continua Vulkan/ImGui/C++; esta suite não altera a arquitetura.

## Comandos

```bash
./tools/diagnostic/vygo-android-diagnostic doctor          # inventário do ambiente
./tools/diagnostic/vygo-android-diagnostic emulator-start   # SDK+AVD+boot (KVM)
./tools/diagnostic/vygo-android-diagnostic emulator-stop
./tools/diagnostic/vygo-android-diagnostic install --apk caminho/app.apk
./tools/diagnostic/vygo-android-diagnostic launch --wait 20
./tools/diagnostic/vygo-android-diagnostic capture
./tools/diagnostic/vygo-android-diagnostic analyze --apk app.apk
./tools/diagnostic/vygo-android-diagnostic test --repeat 5
./tools/diagnostic/vygo-android-diagnostic report
./tools/diagnostic/vygo-android-diagnostic all --mode offline  --apk app.apk
./tools/diagnostic/vygo-android-diagnostic all --mode emulator --apk app.apk --repeat 3
./tools/diagnostic/vygo-android-diagnostic all --mode physical --apk app.apk --repeat 5
```

Códigos de saída: `0` ok · `10` bloqueio de infraestrutura (sem KVM/device) ·
`20` gate estático FAIL · `21` teste/checkpoint FAIL em runtime.

## Modos

| Modo | Requisito | O que executa | Veredito possível |
|---|---|---|---|
| `offline` | APK + ferramentas host | gate estático, parser, checkpoints sem runtime | `STATIC_ONLY` |
| `emulator` | `/dev/kvm`, SDK, RAM ≥ 2 GiB | AVD x86_64 (API 34, SwiftShader), instala, arranque, matriz | `BOOT_OK` / `CRASHED_AT_*` / `LOAD_FAILED_NATIVE_LIB` |
| `physical` | telemóvel em ADB (`ANDROID_SERIAL` opcional) | mesma matriz no dispositivo real | idem, com marca `physical` |

## Estrutura por run (`reports/<timestamp>_<modo>/`)

| Ficheiro | Conteúdo |
|---|---|
| `startup_logcat.txt` | `logcat -b all -d` completo (não filtrado) |
| `native_crash.txt` | buffer `crash` + sinais libc/DEBUG |
| `tombstones/` | `/data/tombstones/*` extraídos (emulador userdebug) |
| `device_info.txt` | props, densidade/resolução, versão do pacote |
| `gpu_info.txt` | SurfaceFlinger, ICDs Vulkan, linhas do renderer |
| `loaded_libraries.txt` | `.so` em `/proc/<pid>/maps` (libvygo-editor, Vulkan, EGL, SDL…) |
| `initialization_timeline.txt` | marcadores `VYGO_BOOT_*` ordenados com Δ entre marcos |
| `test_results.json` | 13 testes com duração/evidência/estado |
| `forensic_report.md` | veredito, último checkpoint, primeiro erro, stack, hipóteses, limitações |
| `apk_gate.json` · `checkpoints.json` · `errors.json` · `verdict.json` · `doctor.json` | dados estruturados |

## Checkpoints (secção 4 do marco)

Build: ABIs, `DT_NEEDED`, `libc++_shared`, `SDL_main`, símbolo JNI, atividade
lançável. Runtime: Activity, `loadLibrary`, bootstrap SDL3, JNI, `SDL_main`,
filesystem/projeto, Runtime.Initialize, janela SDL, instance/device/filas/
device lógico/superfície/swapchain/render pass/pools/shaders/buffers, ImGui
(init + backends SDL3/Vulkan), Lua, pipeline de assets, main loop, primeiro
frame/present. Estado por checkpoint: `PASS / FAIL / MISSING / INFO / SKIPPED`.

## Testes automáticos (secção 5)

`first_run_no_project`, `cold_start`, `warm_start`, `restart_app`,
`pause_resume`, `orientation_change`, `focus_loss`, `low_memory_pressure`,
`vulkan_init_evidence`, `second_launch_state`, `first_frame_present`,
`normal_exit`, `repeat_cold_start_xN` (intermitências).

## CI (`.github/workflows/android-diagnostic.yml`)

1. Job `static-gate-and-unit-tests`: testes do parser/checkpoints (11 casos).
2. Job `android-diag`: compila `assembleDebug`; se `/dev/kvm` existe →
   `all --mode emulator` strict; senão → `all --mode offline` com
   `::warning::` e relatório `STATIC_ONLY`; gate `GATE_PASS` é obrigatório;
   artefacto `vygo-diagnostic-reports` com a run mais recente.

Validação em dispositivo físico é manual (USB) e nunca é assinalada como
executada por esta CI.

## Limitações conhecidas

- Sem `/dev/kvm` neste container local (2 vCPU, ~3.9 GiB RAM): emulador não
  arranca; só o gate offline é demonstrado localmente.
- Imagens ARM64 não são emuladas neste host x86_64; `arm64-v8a` é validado em
  device físico.
- Alguns checkpoints internos (filas, pools, render pass) não têm marcador no
  código atual → `INFO`; futuras versões podem adicionar logs sem mudar a
  arquitetura.
