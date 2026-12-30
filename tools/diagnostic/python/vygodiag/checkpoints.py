"""Catálogo de checkpoints de arranque (Marco 5B.4, secção 4).

Cada checkpoint define como se evidencia. Regras:
- PASS    → evidência positiva e sem fatal associado;
- FAIL    → padrão fatal associado ao checkpoint encontrado;
- MISSING → checkpoint esperado mas sem evidência (não é PASS);
- INFO    → inferido/secundário sem log específico no código atual;
- SKIPPED → ambiente indisponível (sem dispositivo/emulador/APK).

Nunca se atribui PASS sem evidência.
"""
from __future__ import annotations

import re
from dataclasses import dataclass, field


@dataclass
class Checkpoint:
    cp_id: str
    title: str
    group: str
    kind: str                 # marker | gate | evidence | inferred
    patterns: list[str] = field(default_factory=list)
    fatal: list[str] = field(default_factory=list)
    note: str = ""
    fatal_subsystem: str = ""
    evidence_key: str | None = None

    def compile(self):
        self._re = [re.compile(p, re.IGNORECASE) for p in self.patterns]
        self._rf = [re.compile(p, re.IGNORECASE) for p in self.fatal]


# Ordem = ordem de arranque.
CATALOG: list[Checkpoint] = [
    # --- gates de build offline (avaliados por apkgate.py; evidência injetada)
    Checkpoint("cp-abi-arm64", "APK contém arm64-v8a", "build", "gate",
               evidence_key="abi_arm64"),
    Checkpoint("cp-abi-x86_64", "APK contém x86_64", "build", "gate",
               evidence_key="abi_x86_64"),
    Checkpoint("cp-dt-needed", "DT_NEEDED com liblog/libandroid/libvulkan/EGL/GLESv2/c++_shared",
               "build", "gate", evidence_key="dt_needed_ok"),
    Checkpoint("cp-stl-shared", "libc++_shared.so empacotada nos ABIs", "build", "gate",
               evidence_key="stl_shared_packed"),
    Checkpoint("cp-sdl-main-export", "símbolo SDL_main exportado (T)", "build", "gate",
               evidence_key="sdl_main_symbol"),
    Checkpoint("cp-jni-export", "símbolo JNI nativeSetProjectsTree exportado (T)", "build",
               "gate", evidence_key="jni_symbol"),
    Checkpoint("cp-launchable", "activity lançável declarada (MainActivity)", "build", "gate",
               evidence_key="launchable_activity"),

    # --- app / processo
    Checkpoint("cp-activity-start", "Android Activity (MainActivity) criada", "app", "marker",
               patterns=[r"ActivityManager.*Start proc.*com\.vygo\.engine",
                         r"START u0.*com\.vygo\.engine",
                         r"com\.vygo\.engine\.MainActivity"],
               fatal=[r"Process com\.vygo\.engine.*has died",
                      r"com\.vygo\.engine.*crash"],
               fatal_subsystem="app-processo",
               note="Sem esta linha, o processo nem chegou à Activity.") ,

    # --- carga da biblioteca nativa
    Checkpoint("cp-lib-vygo-loaded", "libvygo-editor.so carregada no processo", "lib", "evidence",
               patterns=[r"libvygo-editor\.so"],
               fatal=[r"UnsatisfiedLinkError", r"dlopen failed",
                      r"cannot locate symbol", r"library .* not found"],
               fatal_subsystem="linker/NDK",
               note="Evidência direta: entrada em /proc/<pid>/maps; fatal = loadLibrary."),
    Checkpoint("cp-sdl-bootstrap", "SDL3 Android bootstrap (nativeRunMain) executado", "sdl", "marker",
               patterns=[r"nativeRunMain", r"SDL_android", r"libSDL"],
               fatal=[r"Couldn't load library", r"Couldn't find function",
                      r"nativeRunMain.*fail"],
               fatal_subsystem="SDL3-bootstrap",
               note="SDL chama dlsym(SDL_main) depois de dlopen da .so."),

    # --- JNI
    Checkpoint("cp-jni-init", "JNI bridge inicializado (nativeSetProjectsTree disponível)",
               "jni", "inferred",
               patterns=[r"nativeSetProjectsTree", r"AndroidFilesDir: externo",
                         r"AndroidFilesDir: interno"],
               fatal=[r"JNI DETECTED ERROR", r"pending exception",
                      r"JNI .* error", r"GetMethodID.*fail",
                      r"NoSuchMethodError", r"NoSuchFieldError",
                      r"no non-static method"],
               fatal_subsystem="JNI",
               note="Evidência = símbolo exportado, logs de resolução da bridge e "
                    "ausência de NoSuchMethodError/Exceção pendente (5B.5)."),

    # --- ponto de entrada VYGO
    Checkpoint("cp-sdl-main", "SDL_main VYGO arranque (VYGO_BOOT_001)", "app", "marker",
               patterns=[r"VYGO_BOOT_001"],
               fatal=[r"SDL_main terminou \([1-9]"],
               fatal_subsystem="entrada",
               note="Primeiro marcador da app; a sua ausência antes de qualquer erro "
                    "indica falha ainda no loader/SDL."),
    Checkpoint("cp-filesystem", "Pasta de ficheiros/projeto resolvida (AndroidFilesDir)",
               "dados", "marker",
               patterns=[r"pasta de ficheiros", r"projeto criado", r"projeto aberto",
                         r"extraindo fixtures", r"AndroidFilesDir:"],
               fatal=[r"SAFE FOLDER", r"não gravável|nao gravavel|Permission denied",
                      r"criar projeto em.*falha", r"NoSuchMethodError"],
               fatal_subsystem="filesystem/projeto",
               note="Android 10+ usa scoped storage; cair em /data/data/<pkg>/files é aceitável. "
                    "5B.5: getExternalFilesDir exige assinatura (String) -> File; "
                    "NoSuchMethodError aqui derruba SDL_main antes do runtime."),
    Checkpoint("cp-runtime-init", "Runtime.Initialize (SDL3+Vulkan) chamado (VYGO_BOOT_005)",
               "engine", "marker",
               patterns=[r"VYGO_BOOT_005"],
               fatal=[r"FALHA CRITICA: runtime\.Initialize"],
               fatal_subsystem="runtime"),
    Checkpoint("cp-platform-window", "Janela SDL3/nativa criada", "sdl", "inferred",
               patterns=[r"runtime pronto", r"SDL_CreateWindow|janela nativa"],
               fatal=[r"falha.*janela|SDL_CreateWindow.*(fail|falhou|falha)|SDL_Vulkan_CreateSurface.*(fail|falhou|falha)"],
               fatal_subsystem="SDL3-video"),

    # --- Vulkan
    Checkpoint("cp-vulkan-instance", "Instância Vulkan criada", "vulkan", "marker",
               patterns=[r"instancia Vulkan|Vulkan instance|volkInitialize|volkLoadInstance"],
               fatal=[r"vkCreateInstance", r"VK_ERROR_INITIALIZATION_FAILED",
                      r"sem suporte Vulkan|Vulkan indispon"],
               fatal_subsystem="Vulkan-instance"),
    Checkpoint("cp-vulkan-device", "Dispositivo físico + render system pronto (VYGO_BOOT_007)",
               "vulkan", "marker",
               patterns=[r"VYGO_BOOT_007", r"render system pronto", r"dispositivo fisico|physical device"],
               fatal=[r"FALHA CRITICA: sem Vulkan", r"VkPhysicalDevice",
                      r"nenhum dispositivo fisico|nenhum com fila"],
               fatal_subsystem="Vulkan-device"),
    Checkpoint("cp-graphics-queue", "Fila gráfica selecionada", "vulkan", "inferred",
               fatal=[r"graphics queue.*NULL|sem fila grafica"],
               fatal_subsystem="Vulkan-filas"),
    Checkpoint("cp-present-queue", "Fila de apresentação selecionada (5B.2)", "vulkan", "inferred",
               fatal=[r"present queue.*NULL|sem fila de apresent"],
               fatal_subsystem="Vulkan-filas",
               note="Corrigido em 5B.2: fallthrough graphics family quando faltou apresentação."),
    Checkpoint("cp-logical-device", "Dispositivo lógico Vulkan criado", "vulkan", "marker",
               patterns=[r"vkCreateDevice"],
               fatal=[r"vkCreateDevice falhou|VK_ERROR_DEVICE"],
               fatal_subsystem="Vulkan-device"),
    Checkpoint("cp-surface", "Superfície Android (VkSurfaceKHR) criada", "vulkan", "marker",
               patterns=[r"VkSurfaceKHR|surface pronta"],
               fatal=[r"VRE-032", r"falha ao criar VkSurfaceKHR"],
               fatal_subsystem="Vulkan-superfície"),
    Checkpoint("cp-swapchain", "Swapchain criada com framebuffers ImGui alinhados", "vulkan", "marker",
               patterns=[r"swapchain"],
               fatal=[r"swapchain.*(falha|fail|erro)|VRE-00[0-9]"],
               fatal_subsystem="Vulkan-swapchain",
               note="5B.3: ImageCount usa SwapchainImageCount() real (Adreno/Mali: 3 imagens)."),
    Checkpoint("cp-renderpass", "Render pass compatível com a superfície", "vulkan", "inferred",
               fatal=[r"render pass.*(falha|fail)"]),
    Checkpoint("cp-descriptor-pool", "Descriptor pool criado", "vulkan", "inferred"),
    Checkpoint("cp-shaders", "Módulos de shader SPIR-V carregados", "vulkan", "inferred",
               fatal=[r"shader.*(falha|fail|erro)|VK_ERROR_SHADER"]),
    Checkpoint("cp-buffers-images", "Buffers e imagens de cena alocados", "engine", "inferred"),

    # --- ImGui
    Checkpoint("cp-imgui-init", "Dear ImGui inicializado (VYGO_BOOT_008)", "imgui", "marker",
               patterns=[r"VYGO_BOOT_008"],
               fatal=[r"FALHA CRITICA: ImGui_ImplVulkan_Init", r"ImGui-Vulkan: erro VkResult"],
               fatal_subsystem="ImGui-Vulkan"),
    Checkpoint("cp-imgui-sdl-backend", "Backend ImGui_SDL3 carregado", "imgui", "inferred",
               fatal=[r"ImGui_ImplSDL3_Init.*fail"]),
    Checkpoint("cp-imgui-vulkan-backend", "Backend ImGui_Vulkan carregado", "imgui", "inferred",
               fatal=[r"ImGui_ImplVulkan_Init.*fail"]),

    # --- script / dados
    Checkpoint("cp-lua-runtime", "Runtime Lua 5.4 disponível", "dados", "inferred",
               patterns=[r"lua|Lua|VYGO\."],
               fatal=[r"lua.*(falha|fail|erro)"]),
    Checkpoint("cp-asset-pipeline", "Pipeline de assets (GLB) importado quando aplicável",
               "dados", "inferred",
               patterns=[r"asset demo importado|importad"],
               fatal=[r"asset.*(falha|erro)|GLB.*(fail|erro)"]),

    # --- ciclo
    Checkpoint("cp-main-loop", "Ciclo principal iniciado (VYGO_BOOT_010)", "loop", "marker",
               patterns=[r"VYGO_BOOT_010"],
               fatal=[r"ciclo principal terminou \(([2-9]|\d{2,})"],
               fatal_subsystem="ciclo-principal"),
    Checkpoint("cp-first-frame", "Primeiro frame renderizado", "loop", "marker",
               patterns=[r"VYGO_BOOT_012 primeiro command buffer"],
               note="Evidência direta do primeiro vkQueueSubmit (5B.6)."),
    Checkpoint("cp-first-present", "Primeiro present à superfície", "loop", "marker",
               patterns=[r"VYGO_BOOT_011 primeiro present"],
               note="Evidência direta do primeiro vkQueuePresentKHR (5B.6)."),
]

for _c in CATALOG:
    _c.compile()

BY_ID = {c.cp_id: c for c in CATALOG}


def evaluate(records_text: str, evidence: dict | None = None,
             available: dict | None = None) -> list[dict]:
    """Avalia todos os checkpoints.

    records_text  -> texto cru do logcat/crash (ou ficheiro concatenado).
    evidence      -> resultados de gates offline / coleção de arquivos.
    available     -> {"device": bool, "emulator": bool, "apk": bool}
    """
    evidence = evidence or {}
    available = available or {}
    text_l = records_text or ""
    results: list[dict] = []

    for c in CATALOG:
        hits = []
        fatal_hits = []

        if c.kind == "gate":
            val = evidence.get(c.evidence_key)
            if val is True:
                status = "PASS"
                hits.append(f"gate:{c.evidence_key}=true")
            elif val is False:
                status = "FAIL"
                fatal_hits.append(f"gate:{c.evidence_key}=false")
            else:
                status = "SKIPPED"
                hits.append("gate sem evidência (APK não analisado)")
        elif not available.get("runtime", True) and c.group not in {"build"}:
            status = "SKIPPED"
            hits.append("ambiente de runtime indisponível")
        else:
            for rx in c._re:
                m = rx.search(text_l)
                if m:
                    hits.append(m.group(0)[:160])
            for rx in c._rf:
                m = rx.search(text_l)
                if m:
                    fatal_hits.append(m.group(0)[:200])
            if fatal_hits:
                status = "FAIL"
            elif hits:
                status = "PASS"
            elif c.kind == "marker":
                status = "MISSING"
            elif c.kind in ("evidence", "inferred"):
                status = "INFO"
            else:
                status = "MISSING"

        results.append({
            "cp_id": c.cp_id,
            "title": c.title,
            "group": c.group,
            "kind": c.kind,
            "status": status,
            "evidence": hits,
            "fatal": fatal_hits,
            "fatal_subsystem": c.fatal_subsystem,
            "note": c.note,
        })
    return results


def last_passed(results: list[dict]) -> dict | None:
    for r in reversed(results):
        if r["status"] == "PASS":
            return r
    return None


def first_failure(results: list[dict]) -> dict | None:
    for r in results:
        if r["status"] == "FAIL":
            return r
    return None
