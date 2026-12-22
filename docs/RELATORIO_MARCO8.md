# RELATÓRIO TÉCNICO — MARCO 8
## Auditoria forense da falha vkCreateDevice no Android

Data: 2026-12-22 · Base: `df3e5cf` (Marco 7) · Entrega: este commit (ver final)

---

## 1. Sintoma (mensagem real do dispositivo)

```
VYGO: sem Vulkan/superfície
Estado Vulkan: falhou na inicialização
camada de validação indisponível (seguir sem ela)
vkCreateDevice falhou: VK_ERROR_(desconhecido)
```

Mapeamento forense (runtime/vygo-editor.cpp:470-494 + Renderer.cpp):
- "sem Vulkan/superfície" → `vygo-editor.cpp:490` (RenderSystem nulo após Initialize)
- "Estado Vulkan: falhou na inicialização" → `RendererState::Failed` → `DescribeState()`
- "camada de validação indisponível (seguir sem ela)" → `CreateInstance` nota benigna (sem camadas no Android — normal, não é erro)
- "vkCreateDevice falhou: VK_ERROR_(desconhecido)" → `CreateLogicalDevice` (Renderer.cpp:421-429): **o `VkResultToString` não tinha `VK_ERROR_FEATURE_NOT_PRESENT` no switch** → caía no `default`. O código numérico real (-9) nunca foi mostrado.

## 2. Causa-raiz (comprovada)

**`pEnabledFeatures` pedia `wideLines=VK_TRUE` sem consultar o suporte do driver.**

Cadeia de evidências:
1. **Auditoria de todas as entradas do `vkCreateDevice`**:
   - `queueFamilyIndex`: obtida de `vkGetPhysicalDeviceQueueFamilyProperties` com `VK_QUEUE_GRAPHICS_BIT` (Renderer.cpp:346-353) — sempre válida.
   - `VK_KHR_swapchain`: verificada antes (Renderer.cpp:401-410); se faltasse, a falha seria ANTES, com a nota "dispositivo sem VK_KHR_swapchain" — não é a mensagem do utilizador.
   - **`pEnabledFeatures`**: a única entrada NÃO validada.
2. **`git diff be27748..a88d915`** (M6→M7): a única alteração nesta função foi `features.wideLines = VK_TRUE` (M7 FIX B — commit a88d915).
3. **Especificação Vulkan**: pedir feature não suportada em `pEnabledFeatures` → `vkCreateDevice` devolve `VK_ERROR_FEATURE_NOT_PRESENT` (-9). GPUs móveis Mali reportam frequentemente `wideLines=false` (device real do utilizador: RMX3624/Android 13); o lavapipe (desktop/CI) suporta-a — **por isso a CI passou e o dispositivo falhou**.
4. **`VK_ERROR_FEATURE_NOT_PRESENT` ausente do switch** de `VkResultToString` → "VK_ERROR_(desconhecido)" — exatamente a mensagem reportada. O `-9` foi escondido pelo fallback genérico (a falha de diagnóstico que este marco também manda corrigir).

Nota: o APK do **Marco 6** corria no dispositivo (features zeradas); a regressão entrou no **Marco 7** e manifestou-se no APK "mais recente" testado pelo utilizador.

## 3. Correções (ficheiros: `engine/VRenderer/Source/Renderer.cpp`)

| O quê | Antes | Depois |
|---|---|---|
| Features pedidas | `wideLines=TRUE` incondicional | `vkGetPhysicalDeviceFeatures` consultado; `wideLines` ativado **só se suportado**; sem suporte → nota de degradação + gizmos a 1px (clamp `lineWidthRange[1]`, já existente no RenderSystem M7) |
| `VkResultToString` | 9 códigos; `-9` → "(desconhecido)" | ~25 códigos (1.0→1.3); desconhecidos mostram o **número**: `"VK_ERROR_(desconhecido -1000)"` |
| Falha de vkCreateDevice | "vkCreateDevice falhou: VK_ERROR_(desconhecido)" | `VkResult=<n> (<SIMBÓLICO>) [gpu='…' familia=… ext=VK_KHR_swapchain wideLines=…]` |
| Config enviada (pré-chamada) | — | log `vkCreateDevice config: gpu/api/driver/familia/filas/ext/features/layers/pNext` (logcat Android + terminal) |

Separação obrigatório/opcional (FASE 3):
- **Obrigatório**: nenhum feature; extensão `VK_KHR_swapchain` (verificada).
- **Opcional**: `wideLines` (degradação graciosa para 1px).
- Instância: API 1.1 com fallback 1.0 (já existia); sem API superior pedida.
- Nenhuma funcionalidade Vulkan removida; renderer Vulkan intacto (sem fallback falso).

## 4. Testes (FASE 4)

- **Novo `tests/test_m8.cpp` (suíte `m8`, 4/4)**:
  - `m8_vkresult_to_string_completo` — `-9` mapeado; desconhecidos com número
  - `m8_device_features_nunca_excedem_suportadas` — invariante da correção (DeviceReady; sem "vkCreateDevice falhou" nas notas)
  - `m8_widelines_degradacao_graciosa` — device cria-se mesmo sem wideLines (clamp 1px)
  - `m8_instancia_api_fallback` — API 1.1→1.0
- **ctest completo: 10/10 suítes (100%)** — sem regressões (m1..m8)
- **E2E desktop (xvfb+lavapipe)**: "VYGO_BOOT_007 Vulkan ativo" — o caminho completo com o novo logging

## 5. APK (FASE 5) — validado

- `assembleDebug` local: **arm64-v8a + x86_64**, `aapt dump badging` OK
  (launchable-activity MainActivity), `DT_NEEDED` correto (liblog/libandroid/
  libdl/libvulkan/libEGL), `SDL_main` presente, e a string nova
  `vkCreateDevice config` embutida nos 2 ABIs (a correção está DENTRO do APK).
- Commit: `51b52b9` (correção) + `6521b9f` (testes ambiente-conscientes).
- Artefacto CI: `vygo-editor-debug-apk` (upload-artifact@v4 no android.yml).

## 5b. Resultados CI

- android (51b52b9): **SUCCESS** — APK publicado. Em 6521b9f houve uma falha
  TRANSITÓRIA de resolução de dependências no runner
  (kotlin-stdlib-jdk8:1.9.20 — o mesmo código passou no commit anterior);
  re-run solicitado.
- build (6521b9f): Linux gcc **SUCCESS** · Linux ASan+UBSan **SUCCESS** ·
  Windows: `m8` agora **PASSA** (4/4 em runner sem GPU, como validado
  localmente sem-ICD); resta apenas `assets 0xc0000409` — pré-existente
  desde antes do M6 (declarado no relatório do M7; investigação para o
  próximo marco).

## 6. Limitações (declaração explícita)

1. **Sem dispositivo físico neste ambiente**: a confirmação de que o RMX3624
   reporta `wideLines=false` (e de que o device agora se cria) exige o APK no
   telemóvel — o novo logging (`vkCreateDevice config: …`) imprimirá a
   configuração exata no logcat/terminal. Não declaro validação física que
   não fiz.
2. O diagnóstico "Mali sem wideLines" é a explicação consistente com TODAS as
   evidências (diff, especificação, mensagem exata, CI lavapipe a passar);
   a forma de o confirmar/refutar em 1 minuto está no próprio APK (sec. 3).
