"""Parser forense de logcat e de saída nativa (secção 3 do 5B.4).

Categoriza linhas sem descartar evidência: uma linha pode entrar numa
categoria e, se fizer parte de stack trace, fica anexada ao erro anterior.
"""
from __future__ import annotations

import re
from dataclasses import dataclass, field

# Ordem = prioridade (primeira categoria vencedora, mas todas as tags
# relevantes são preservadas em "also").
CATEGORIES: list[tuple[str, list[str], str]] = [
    ("native_signal",
     [r"SIGSEGV", r"SIGABRT", r"SIGBUS", r"SIGILL", r"SIGFPE",
      r"signal \d+", r"abort message", r"\*\*\* ", r"libc\s*:\s*"],
     "Crash nativo (sinal/libc)"),
    ("tombstone",
     [r"/data/tombstones/", r"tombstone_\d+", r"backtrace:"],
     "Tombstone nativo"),
    ("fatal_exception",
     [r"FATAL EXCEPTION", r"AndroidRuntime\s*:\s*E", r"Process: .*PID"],
     "Exceção fatal Java/ART"),
    ("unsatisfied_link",
     [r"UnsatisfiedLinkError", r"dlopen failed", r"cannot locate symbol",
      r"NoClassDefFoundError", r"Library .* not found", r"loadLibrary"],
     "Falha de carregamento ELF/nativo"),
    ("vulkan_error",
     [r"VK_ERROR_[A-Z_]+", r"VRE-\d+", r"VkResult=-?\d+",
      r"vkCreate(Instance|Device|Swapchain|Surface).*(fail|falha|erro)",
      r"falha ao criar Vk(Surface|Swapchain|Device|Instance)",
      r"(falhou|failed).*(Vulkan|swapchain|surface|device)"],
     "Erro Vulkan (apenas linhas com falha; 'Vulkan ativo' informativo não conta)"),
    ("sdl_error",
     [r"SDL Error", r"SDL_Error", r"nativeRunMain", r"Couldn't (load|find|create|init)",
      r"SDL_Init falhou", r"SDL_CreateWindow falhou",
      r"SDL_Vulkan_CreateSurface falhou", r"SDL_GetError"],
     "Erro SDL3"),
    ("jni_error",
     [r"JNI DETECTED ERROR", r"JNI\s+", r"pending exception",
      r"FindClass", r"GetMethodID", r"ExceptionClear|ExceptionCheck",
      r"NoSuchMethodError", r"NoSuchFieldError",
      r"no non-static method", r"no static method"],
     "Erro JNI"),
    ("elf_loader",
     [r"dlopen", r"DT_NEEDED", r"linker\s*:", r"cannot locate",
      r"needs \".*\"", r"shared library"],
     "Resolução de bibliotecas ELF"),
    ("memory",
     [r"OutOfMemoryError", r"low memory", r"onTrimMemory", r"trim-memory",
      r"malloc", r"brk", r"heap", r"OOM"],
     "Memória"),
    ("anr",
     [r"ANR ", r"Application Not Responding", r"not responding"],
     "ANR"),
    ("permission",
     [r"Permission Denial", r"SecurityException", r"android\.permission\.[A-Z_]+",
      r"not granted"],
     "Permissões"),
    ("service_lifecycle",
     [r"ActivityManager", r"BroadcastQueue", r"Service ", r"START u0",
      r"Process .* has died", r"died"],
     "Ciclo de vida de componentes"),
    ("vygo_boot",
     [r"VYGO_BOOT_\d+", r"\[VYGO\]", r"FALHA CRITICA", r"render system pronto",
      r"ImGui"],
     "Marcadores VYGO"),
]

LINE_RE = re.compile(
    r"^(?P<ts>\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d{3})\s+"
    r"(?:(?P<pid>\d+)\s+(?P<tid>\d+)\s+)?"
    r"(?P<level>[VDIWEF])\s+(?P<tag>[^:]+?)\s*:\s*(?P<msg>.*)$"
)
# Linhas sem cabeçalho (continuação de stack / tombstone).
CONTINUATION_HINTS = re.compile(
    r"^\s*(at |#\d{1,2} pc|backtrace|signal|Abort|>>>|"\
    r"\s*\[.*\]\s*|java\.|android\.|com\.vygo|\|\s*)", re.IGNORECASE)


@dataclass
class Record:
    ts: str | None
    pid: str | None
    level: str | None
    tag: str | None
    msg: str
    categories: list[str] = field(default_factory=list)
    raw: str = ""


def _classify(msg: str, tag: str | None) -> list[str]:
    hay = f"{tag or ''} {msg}"
    hits = []
    for cat, patterns, _desc in CATEGORIES:
        if any(re.search(p, hay, re.IGNORECASE) for p in patterns):
            hits.append(cat)
    return hits


def parse_text(text: str) -> list[Record]:
    records: list[Record] = []
    prev: Record | None = None
    for raw in text.splitlines():
        m = LINE_RE.match(raw.rstrip())
        if m:
            rec = Record(
                ts=m.group("ts"), pid=m.group("pid"), level=m.group("level"),
                tag=(m.group("tag") or "").strip(), msg=m.group("msg").strip(),
                raw=raw.rstrip(),
            )
            rec.categories = _classify(rec.msg, rec.tag)
            records.append(rec)
            prev = rec
        else:
            # Continuação: anexa ao erro anterior se parecer stack.
            if prev and (prev.categories or CONTINUATION_HINTS.search(raw)):
                prev.msg += "\n" + raw.strip()
                prev.raw += "\n" + raw.rstrip()
                for cat in _classify(raw, None):
                    if cat not in prev.categories:
                        prev.categories.append(cat)
            # linhas soltas fora de erros são descartadas do índice mas
            # permanecem no ficheiro bruto (startup_logcat.txt).
    return records


def summarize(records: list[Record]) -> dict:
    summary: dict[str, list[dict]] = {}
    for r in records:
        for cat in r.categories:
            summary.setdefault(cat, []).append({
                "ts": r.ts, "pid": r.pid, "level": r.level, "tag": r.tag,
                "msg": r.msg[:600],
            })
    return summary


def first_error(records: list[Record]) -> Record | None:
    priority = ["native_signal", "tombstone", "fatal_exception",
                "unsatisfied_link", "anr", "vulkan_error", "sdl_error",
                "jni_error", "permission", "memory", "service_lifecycle"]
    by_cat = {c: [r for r in records if c in r.categories] for c in priority}
    for c in priority:
        if by_cat[c]:
            return by_cat[c][0]
    return None


# Mapeia categoria -> subsistema (para hipótese inicial do relatório).
SUBSYSTEM_HINT = {
    "unsatisfied_link": "linker NDK / DT_NEEDED (liblog/libandroid/libvulkan/EGL/GLESv2)",
    "native_signal": "código nativo (Vulkan/ImGui/SDL) — ver tombstone/backtrace",
    "tombstone": "processo nativo abortado — ver tombstone",
    "fatal_exception": "camada Java/ART (Activity/SAF/AndroidX)",
    "vulkan_error": "Vulkan (instance/device/surface/swapchain/queue)",
    "sdl_error": "SDL3 (vídeo/input/bootstrap Android)",
    "jni_error": "bridge JNI (env/FindClass/exceção pendente)",
    "memory": "pressão de memória / assets",
    "permission": "permissões de armazenamento/SAF",
    "anr": "bloqueio no thread de UI",
    "service_lifecycle": "Activity/process management",
    "elf_loader": "resolução de dependências ELF",
}
