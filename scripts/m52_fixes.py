#!/usr/bin/env python3
"""Marco 5B.2 FASE C — correções cirúrgicas (aplicadas via substituição exata)."""
import sys

def patch(path, old, new, tag):
    s = open(path, encoding='utf-8').read()
    if old not in s:
        print(f"ERRO [{tag}]: padrão não encontrado em {path}")
        return False
    if new in s and old != new:
        print(f"SKIP [{tag}]: já aplicado")
        return True
    open(path, 'w', encoding='utf-8').write(s.replace(old, new, 1))
    print(f"OK [{tag}]")
    return True

ok = True

# ---- FIX 1 (A.1, ALTO): present queue — preferir a família gráfica se suporta
# present (a única com fila garantidamente criada no vkCreateDevice); caso
# contrário falhar LIMPO com diagnóstico (nunca SIGSEGV com queue nula).
ok &= patch('engine/VRenderer/Source/RenderSystem.cpp', '''        m_presentFamily = VK_QUEUE_FAMILY_IGNORED;
        for (u32 i = 0; i < familyCount; ++i)
        {
            VkBool32 present = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(pd, i, m_surfaceKHR, &present);
            if (present == VK_TRUE) { m_presentFamily = i; break; }
        }
        if (m_presentFamily == VK_QUEUE_FAMILY_IGNORED)
        {
            if (g_rsHub)
                g_rsHub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Renderer, 33),
                                "RenderSystem: nenhuma fila apresenta na superficie");
            return false;
        }
        vkGetDeviceQueue(ctx->Device(), m_presentFamily, 0, &m_presentQueue);''',
'''        m_presentFamily = VK_QUEUE_FAMILY_IGNORED;
        for (u32 i = 0; i < familyCount; ++i)
        {
            VkBool32 present = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(pd, i, m_surfaceKHR, &present);
            if (present == VK_TRUE) { m_presentFamily = i; break; }
        }
        if (m_presentFamily == VK_QUEUE_FAMILY_IGNORED)
        {
            if (g_rsHub)
                g_rsHub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Renderer, 33),
                                "RenderSystem: nenhuma fila apresenta na superficie");
            return false;
        }
        // 5B.2 (A.1): o device lógico só criou fila para a família GRÁFICA
        // (RendererContext::CreateLogicalDevice). Se a família de apresentação
        // for outra, vkGetDeviceQueue devolveria NULL e o primeiro
        // vkQueuePresentKHR seria SIGSEGV (ecrã preto + crash). Preferir a
        // família gráfica quando suporta present (caso esmagador em Adreno/
        // Mali); senão falhar limpo com diagnóstico.
        VkBool32 graphicsPresents = VK_FALSE;
        const u32 g = ctx->GraphicsQueueFamily();
        if (g < familyCount)
            vkGetPhysicalDeviceSurfaceSupportKHR(pd, g, m_surfaceKHR, &graphicsPresents);
        if (graphicsPresents == VK_TRUE)
        {
            m_presentFamily = g;
            m_presentQueue = ctx->GraphicsQueue();
        }
        else
        {
            if (g_rsHub)
                g_rsHub->Report(vd::Severity::Critical, VYGO_DIAG_CODE(Renderer, 41),
                    "present suportado so por familia sem fila criada no device; "
                    "recriar device com ambas as familias (nao implementado) — "
                    "encerrando com diagnostico em vez de SIGSEGV");
            return false;
        }
        if (m_presentQueue == VK_NULL_HANDLE)
            vkGetDeviceQueue(ctx->Device(), m_presentFamily, 0, &m_presentQueue);''',
'fix-present-queue')

# ---- FIX 2 (CRÍTICO): OOB em FINGER_UP + CANCELED não tratado
ok &= patch('engine/VPlatform/Source/PlatformSDL3.cpp', '''                case SDL_EVENT_FINGER_UP:
                {
                    const usize finger = static_cast<usize>(e.tfinger.fingerID);
                    m_input.SetTouch(finger, m_input.touchX[finger],
                                     m_input.touchY[finger], false);
                    if (finger == 0)
                        m_input.mouseDown[static_cast<usize>(MouseButton::Left)] = false;
                    break;
                }''',
'''                case SDL_EVENT_FINGER_UP:
                case SDL_EVENT_FINGER_CANCELED: // 5B.2: cancelamento = UP
                {
                    // 5B.2: fingerID e opaco (Android: >=1 e arbitrario) —
                    // NUNCA indexar arrays sem guardar (era OOB -> SIGSEGV).
                    const usize finger = static_cast<usize>(e.tfinger.fingerID);
                    if (finger >= kMaxTouches)
                    {
                        // fora dos limites: so limpar via SetTouch (ignora);
                        // nao ha estado valido para este id
                        break;
                    }
                    m_input.SetTouch(finger, m_input.touchX[finger],
                                     m_input.touchY[finger], false);
                    if (finger == 0)
                        m_input.mouseDown[static_cast<usize>(MouseButton::Left)] = false;
                    break;
                }''',
'fix-finger-oob')

# o DOWN/MOTION também precisa do guarda antes de SetTouch? SetTouch já guarda
# internamente; mas o branch finger==0 e a leitura pos-guarda fica ok.

# ---- FIX 3 (MÉDIO 3.1): ImGui Init verificado + CheckVkResultFn
ok &= patch('runtime/vygo-editor.cpp', '''    initInfo.DescriptorPoolSize = 128;
    ImGui_ImplVulkan_Init(&initInfo);
    g_app.imguiReady = true;
    VYGO_STAGE("ImGui Vulkan pronto");''',
'''    initInfo.DescriptorPoolSize = 128;
    initInfo.CheckVkResultFn = [](VkResult r) // 5B.2: erros Vulkan do backend
    {                          // deixam de ser silenciosos
        if (r != VK_SUCCESS)
        {
            std::fprintf(stderr, "[VYGO] ImGui-Vulkan erro VkResult=%d\\n", (int)r);
            VYGO_STAGE_UNSAFE("ImGui-Vulkan: erro VkResult %d", (int)r);
        }
    };
    if (!ImGui_ImplVulkan_Init(&initInfo))
    {
        VYGO_STAGE("FALHA CRITICA: ImGui_ImplVulkan_Init() — encerrando (exit 4)");
        std::fprintf(stderr, "VYGO Editor: ImGui Vulkan init falhou\\n");
        runtime.Shutdown();
        return 4;
    }
    g_app.imguiReady = true;
    VYGO_STAGE("VYGO_BOOT_008 ImGui Vulkan pronto");''',
'fix-imgui-init')

# ---- FIX 4 (MÉDIO 4.1): bounds check materialId
ok &= patch('engine/VRenderer/Source/RenderSystem.cpp', '''            if (it.materialId < 0) continue;''',
'''            if (it.materialId < 0) continue; // 5B.2: bounds check abaixo
            if (static_cast<usize>(it.materialId) >= m_materials.size()) continue;''',
'fix-material-bounds')

# ---- FIX 5: checkpoints BOOT numerados nas etapas-chave existentes
ok &= patch('runtime/vygo-editor.cpp', '''    VYGO_STAGE("arranque: inicializar runtime (SDL3 + Vulkan)");''',
'''    VYGO_STAGE("VYGO_BOOT_005 Inicializar runtime (SDL3+Vulkan)");''',
'boot-005')
ok &= patch('runtime/vygo-editor.cpp', '''    VYGO_STAGE("Vulkan ativo: render system pronto");''',
'''    VYGO_STAGE("VYGO_BOOT_007 Vulkan ativo: render system pronto (swapchain ok)");''',
'boot-007')
ok &= patch('runtime/vygo-editor.cpp', '''    VYGO_STAGE("ciclo principal iniciado");''',
'''    VYGO_STAGE("VYGO_BOOT_010 ciclo principal iniciado (primeiro frame a seguir)");''',
'boot-010')
ok &= patch('runtime/vygo-editor.cpp', '''    VYGO_STAGE("SDL_main: arranque VYGO Editor 0.1 (Android)");''',
'''    VYGO_STAGE("VYGO_BOOT_001 SDL_main: arranque VYGO Editor 0.1 (Android)");''',
'boot-001')

sys.exit(0 if ok else 1)
