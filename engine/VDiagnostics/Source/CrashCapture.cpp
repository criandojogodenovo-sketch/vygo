// VYGO Engine — VDiagnostics/Source/CrashCapture.cpp
// Implementação da captura de crash (ver header). Duas vias de escrita:
//  - normal (WriteReport/RecordIncident): std::FILE/std::filesystem,
//    chamada de contexto comum (testes, incidents, listagem);
//  - handler de sinal (async-safe "best effort"): monta o relatório num
//    buffer estático com snprintf e escreve com write(2) — sem locks,
//    sem alocação. Depois devolve o sinal ao sistema (SIG_DFL + raise)
//    para o Android continuar a produzir tombstone e ApplicationExitInfo.
// Stack: glibc execinfo (Linux) · _Unwind_Backtrace (Android) ·
// CaptureStackBackTrace (Windows).

#include "VDiagnostics/CrashCapture.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <csignal>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include <sys/stat.h>
#include <sys/types.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <io.h>
#include <fcntl.h>   // _O_WRONLY/_O_CREAT/_O_TRUNC/_O_APPEND (MSVC)
#include <process.h>
#include <direct.h>
#define VYGO_OPEN_WRITE(p) ::_open((p), _O_WRONLY | _O_CREAT | _O_TRUNC, _S_IWRITE)
#define VYGO_OPEN_APPEND(p) ::_open((p), _O_WRONLY | _O_APPEND | _O_CREAT, _S_IWRITE)
#define VYGO_OPEN_READ(p) ::_open((p), _O_RDONLY)
#define VYGO_WRITE_FD(fd, b, n) ::_write((fd), (b), static_cast<unsigned>(n))
#define VYGO_READ_FD(fd, b, n) ::_read((fd), (b), static_cast<unsigned>(n))
#define VYGO_CLOSE_FD(fd) ::_close(fd)
#define VYGO_GETPID() ::_getpid()
#else
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#define VYGO_OPEN_WRITE(p) ::open((p), O_WRONLY | O_CREAT | O_TRUNC, 0644)
#define VYGO_OPEN_APPEND(p) ::open((p), O_WRONLY | O_APPEND | O_CREAT, 0644)
#define VYGO_OPEN_READ(p) ::open((p), O_RDONLY)
#define VYGO_WRITE_FD(fd, b, n) ::write((fd), (b), static_cast<isize>(n))
#define VYGO_READ_FD(fd, b, n) ::read((fd), (b), static_cast<isize>(n))
#define VYGO_CLOSE_FD(fd) ::close(fd)
#define VYGO_GETPID() ::getpid()
#endif

#if defined(__ANDROID__)
#include <unwind.h>
#include <dlfcn.h>
#elif !defined(_WIN32)
#include <execinfo.h>
#include <dlfcn.h>
#endif

namespace vygo::vd
{

namespace
{

// ---------------------------------------------------------------- estado
std::string g_filesDir;      // <filesDir>/Crashes (vazio = inactivo)
bool        g_active = false;
bool        g_shuttingDown = false;
u64         g_prevSessionStart = 0; // início da sessão ANTERIOR (avisos)
std::mutex  g_incidentMu;

constexpr usize kTailLines   = 64;  // últimas linhas do log no relatório
constexpr usize kTailLineLen = 240;
char  g_tail[kTailLines][kTailLineLen] = {};
usize g_tailCount = 0;
usize g_tailNext  = 0; // ring
std::mutex g_tailMu;

const char* const kIncidentsName = "incidentos.log";
const char* const kSessionMarker = "sessao.txt";

// -------------------------------------------------------------- UTC puro
/// time_t -> civil UTC sem gmtime (utilizável no handler; algoritmo de
/// Howard Hinnant). Escreve "YYYY-MM-DD HH:MM:SS UTC" em out (>= 24) e
/// "YYYYMMDD_HHMMSS" em outFile (>= 16; nullptr = ignorar).
void UtcFromTime(i64 t, char* out, usize outLen, char* outFile, usize fileLen)
{
    i64 days = t / 86400;
    i64 secs = t % 86400;
    if (secs < 0) { secs += 86400; --days; }
    const i64 z = days + 719468;
    const i64 era = (z >= 0 ? z : z - 146096) / 146097;
    const i64 doe = z - era * 146097;
    const i64 yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const i64 yy = yoe + era * 400;
    const i64 doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const i64 mp = (5 * doy + 2) / 153;
    const i64 dd = doy - (153 * mp + 2) / 5 + 1;
    const i64 mm = mp + (mp < 10 ? 3 : -9);
    const i64 year = yy + (mm <= 2 ? 1 : 0);
    const i64 hh = secs / 3600, mi = (secs / 60) % 60, ss = secs % 60;
    std::snprintf(out, outLen, "%04lld-%02lld-%02lld %02lld:%02lld:%02lld UTC",
                  static_cast<long long>(year), static_cast<long long>(mm),
                  static_cast<long long>(dd), static_cast<long long>(hh),
                  static_cast<long long>(mi), static_cast<long long>(ss));
    if (outFile != nullptr && fileLen > 0)
        std::snprintf(outFile, fileLen, "%04lld%02lld%02lld_%02lld%02lld%02lld",
                      static_cast<long long>(year), static_cast<long long>(mm),
                      static_cast<long long>(dd), static_cast<long long>(hh),
                      static_cast<long long>(mi), static_cast<long long>(ss));
}

i64 NowSeconds() { return static_cast<i64>(std::time(nullptr)); }

// ---------------------------------------------------------------- stack
#if defined(__ANDROID__)
/// contexto do unwinder (Android: sem execinfo; usa _Unwind_Backtrace)
struct UnwindCtx
{
    char*  buf = nullptr;
    usize  cap = 0;
    usize  n = 0;
    int    count = 0;
};

_Unwind_Reason_Code VygoUnwindTrace(struct _Unwind_Context* c, void* d)
{
    auto* k = static_cast<UnwindCtx*>(d);
    if (k->count >= 32 || k->n >= k->cap - 128) return _URC_END_OF_STACK;
    const uintptr_t ip = _Unwind_GetIP(c);
    Dl_info info{};
    char line[192];
    if (dladdr(reinterpret_cast<void*>(ip), &info) != 0 &&
        info.dli_sname != nullptr)
    {
        std::snprintf(line, sizeof(line), "#%d 0x%lx %s+%lx (%s)\n",
                      k->count, static_cast<unsigned long>(ip),
                      info.dli_sname,
                      static_cast<unsigned long>(
                          ip - reinterpret_cast<uintptr_t>(info.dli_saddr)),
                      info.dli_fname ? info.dli_fname : "?");
    }
    else if (dladdr(reinterpret_cast<void*>(ip), &info) != 0)
    {
        std::snprintf(line, sizeof(line), "#%d 0x%lx (%s)\n", k->count,
                      static_cast<unsigned long>(ip),
                      info.dli_fname ? info.dli_fname : "?");
    }
    else
    {
        std::snprintf(line, sizeof(line), "#%d 0x%lx (?+?)\n", k->count,
                      static_cast<unsigned long>(ip));
    }
    const usize len = std::strlen(line);
    if (k->n + len < k->cap)
    {
        std::memcpy(k->buf + k->n, line, len);
        k->n += len;
    }
    ++k->count;
    return _URC_NO_REASON;
}
#endif

/// Escreve o stack (best effort) no buffer; devolve bytes escritos.
usize AppendStackTrace(char* buf, usize cap)
{
    if (cap < 64) return 0;
    usize n = 0;
    n += static_cast<usize>(std::snprintf(buf + n, cap - n, "Stack:\n"));

#if defined(_WIN32)
    void* frames[32] = {};
    const USHORT count = CaptureStackBackTrace(0, 32, frames, nullptr);
    for (USHORT i = 0; i < count && n < cap - 96; ++i)
    {
        HMODULE mod = nullptr;
        char modName[MAX_PATH] = "?";
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                              GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          static_cast<LPCSTR>(frames[i]), &mod);
        if (mod != nullptr) GetModuleFileNameA(mod, modName, MAX_PATH);
        const char* base = (mod != nullptr) ? strrchr(modName, '\\') : nullptr;
        n += static_cast<usize>(std::snprintf(
            buf + n, cap - n, "#%u 0x%p (%s)\n", i, frames[i],
            base != nullptr ? base + 1 : modName));
    }
#elif defined(__ANDROID__)
    UnwindCtx ctx{buf, cap, n, 0};
    _Unwind_Backtrace(VygoUnwindTrace, &ctx);
    n = ctx.n;
#else // glibc execinfo
    void* frames[32] = {};
    const int count = backtrace(frames, 32);
    for (int i = 0; i < count && n < cap - 192; ++i)
    {
        Dl_info info{};
        char line[192];
        const auto addr = reinterpret_cast<uintptr_t>(frames[i]);
        if (dladdr(frames[i], &info) != 0 && info.dli_sname != nullptr)
        {
            std::snprintf(line, sizeof(line), "#%d 0x%lx %s+%lx (%s)\n", i,
                          static_cast<unsigned long>(addr), info.dli_sname,
                          static_cast<unsigned long>(
                              addr - reinterpret_cast<uintptr_t>(info.dli_saddr)),
                          info.dli_fname ? info.dli_fname : "?");
        }
        else
        {
            std::snprintf(line, sizeof(line), "#%d 0x%lx (?+?)\n", i,
                          static_cast<unsigned long>(addr));
        }
        const usize len = std::strlen(line);
        if (n + len < cap) { std::memcpy(buf + n, line, len); n += len; }
    }
#endif
    if (n < cap - 1) { buf[n] = '\n'; ++n; }
    if (n < cap) buf[n] = '\0';
    return n;
}

// --------------------------------------------------- escrita do relatório

// P2: arquiva a cópia da sessão do registo persistente do terminal
// junto do relatório de crash (definição na secção de sinks, depois
// da classe TerminalFileSink — é ela que guarda o caminho da sessão).
void WriteReportArchiveTerminal(const char* reportPath);
/// Abre (cria) o ficheiro do relatório e escreve o CABEÇALHO (data,
/// pid, causa, mensagem). Fase 1 — corre SEM nada arriscado; se as fases
/// seguintes falharem, o ficheiro já tem o essencial.
bool WriteReportBanner(const char* cause, const char* message, char* pathOut,
                       usize pathCap)
{
    if (!g_active || g_filesDir.empty())
    {
        if (pathOut != nullptr && pathCap > 0) pathOut[0] = '\0';
        return false;
    }
    char fname[24] = {};
    char date[32] = {};
    UtcFromTime(NowSeconds(), date, sizeof(date), fname, sizeof(fname));

    if (pathOut != nullptr && pathCap > 0)
        std::snprintf(pathOut, pathCap, "%s/crash_%s.txt",
                      g_filesDir.c_str(), fname);

    static char buf[1024];
    const usize n = static_cast<usize>(std::snprintf(
        buf, sizeof(buf),
        "VYGO CRASH REPORT\n"
        "Data: %s\n"
        "Processo: pid %d\n"
        "Causa: %s\n"
        "Mensagem: %s\n",
        date, VYGO_GETPID(), cause, message != nullptr ? message : ""));

    const char* path = (pathOut != nullptr && pathOut[0] != '\0')
        ? pathOut : buf; // pathOut sempre válido em uso real
    const int fd = VYGO_OPEN_WRITE(path);
    if (fd < 0) return false;
    VYGO_WRITE_FD(fd, buf, n);
    VYGO_CLOSE_FD(fd);
    return true;
}

/// Fase 2: acrescenta o stack (best effort — pode falhar sem dano).
void WriteReportAppendStack(const char* path)
{
    if (path == nullptr || path[0] == '\0') return;
    constexpr usize kBuf = 16 * 1024;
    static char buf[kBuf];
    const usize n = AppendStackTrace(buf, kBuf);
    if (n == 0) return;
    const int fd = VYGO_OPEN_APPEND(path);
    if (fd < 0) return;
    VYGO_WRITE_FD(fd, buf, n);
    VYGO_CLOSE_FD(fd);
}

/// Fase 3: acrescenta as últimas linhas do log (best effort).
void WriteReportAppendTail(const char* path)
{
    if (path == nullptr || path[0] == '\0') return;
    constexpr usize kBuf = 48 * 1024;
    static char buf[kBuf];
    usize n = static_cast<usize>(std::snprintf(
        buf, kBuf, "Log (ultimas %zu linhas):\n", kTailLines));
    const usize count = g_tailCount < kTailLines ? g_tailCount : kTailLines;
    for (usize i = 0; i < count && n < kBuf - kTailLineLen; ++i)
    {
        const usize idx = (g_tailNext + kTailLines - count + i) % kTailLines;
        n += static_cast<usize>(std::snprintf(buf + n, kBuf - n, "  %s\n",
                                              g_tail[idx]));
    }
    const int fd = VYGO_OPEN_APPEND(path);
    if (fd < 0) return;
    VYGO_WRITE_FD(fd, buf, n);
    VYGO_CLOSE_FD(fd);
}

/// Fase 4 (P2): arquiva a cópia da SESSÃO do registo persistente do
/// terminal junto do relatório de crash (terminal_<stamp>.txt —
/// mesma data/hora do relatório). Best effort: falha silenciosa (o
/// relatório já tem o tail de 64 linhas; isto dá o histórico COMPLETO
/// da sessão, com timestamps, para "ver a sessão anterior nas Capturas
/// de crash"). Corre no handler de sinal: só primitives async-safe
/// (open/read/write/close — SEM std::filesystem).

/// Escreve o relatório completo de uma vez (contexto normal — testes,
/// API pública). Chama as 3 fases em sequência no mesmo ficheiro.
bool WriteReportRaw(const char* cause, const char* message, char* pathOut,
                    usize pathCap)
{
    if (!WriteReportBanner(cause, message, pathOut, pathCap))
    {
        if (pathOut != nullptr && pathCap > 0) pathOut[0] = '\0';
        return false;
    }
    WriteReportAppendStack(pathOut);
    WriteReportAppendTail(pathOut);
    WriteReportArchiveTerminal(pathOut); // P2: sessão completa arquivada
    return true;
}

// ------------------------------------------------------------- handlers
// reentrância: um sinal que chegue DENTRO do handler (ex.: backtrace a
// crashear com stack corrompida) não volta a correr o caminho pesado.
volatile sig_atomic_t g_inHandler = 0;

void VygoCrashSignalHandler(int sig)
{
    if (g_shuttingDown) { /* encerramento limpo */ }
    else if (g_inHandler == 0)
    {
        g_inHandler = 1;
        char cause[24] = "sinal";
        switch (sig)
        {
        case SIGSEGV: std::snprintf(cause, sizeof(cause), "SIGSEGV"); break;
        case SIGABRT: std::snprintf(cause, sizeof(cause), "SIGABRT"); break;
#ifdef SIGBUS
        case SIGBUS:  std::snprintf(cause, sizeof(cause), "SIGBUS"); break;
#endif
        case SIGFPE:  std::snprintf(cause, sizeof(cause), "SIGFPE"); break;
        case SIGILL:  std::snprintf(cause, sizeof(cause), "SIGILL"); break;
        default: break;
        }
        char msg[64];
        std::snprintf(msg, sizeof(msg), "sinal fatal %d recebido", sig);
        // fase 1: cabeçalho (o mais cedo possível — se algo falhar
        // depois, o ficheiro já tem data/causa/mensagem)
        char path[512] = {};
        WriteReportBanner(cause, msg, path, sizeof(path));
        // fases 2 e 3 (stack + log): best effort; uma falha aqui não
        // impede a fase 1 nem o tratamento do sinal pelo sistema
        WriteReportAppendStack(path);
        WriteReportAppendTail(path);
        // fase 4 (P2): arquiva o registo persistente da sessão junto
        // do relatório (async-safe: open/read/write/close)
        WriteReportArchiveTerminal(path);
    }
    // devolve ao sistema: tombstone/ApplicationExitInfo continuam a existir
#if !defined(_WIN32)
    ::signal(sig, SIG_DFL);
    ::raise(sig);
#else
    ::signal(sig, SIG_DFL);
#endif
}

void VygoCrashTerminateHandler()
{
    const char* cause = "excepcao C++ nao tratada";
    char msg[256] = "(sem detalhe)";
    try
    {
        throw; // truque padrão: rethrow para apanhar tipo/what()
    }
    catch (const std::exception& e)
    {
        std::snprintf(msg, sizeof(msg), "%s", e.what());
    }
    catch (...)
    {
        std::snprintf(msg, sizeof(msg), "excepcao de tipo desconhecido");
    }
    WriteReportRaw(cause, msg, nullptr, 0);
    std::abort(); // SIGABRT -> o sistema regista a morte por crash
}

// ---------------------------------------------------------------- sinks
/// Registo PERSISTENTE do terminal (P2 do crash do Importar): cada
/// linha do terminal (o MESMO fluxo do RingBufferSink — todos os
/// registos do hub) vai também para ficheiro, com FLUSH POR LINHA.
/// Assim, depois de um fecho abrupto, a sessão anterior vê-se nas
/// Capturas de crash (o relatório arquiva a cópia da sessão — ver
/// ArchiveTerminalLog()). Camada PARTILHADA: Android, Windows, Linux.
/// Escrita com fd aberto (open/append) + write(2): sobrevive a um
/// crash a meio (nada fica em buffer do userspace). A abertura usa
/// o caminho da pasta Crashes (única camada de plataforma: filesDir
/// vem de vp::AppFilesDir() no Runtime).
class TerminalFileSink final : public IDiagSink
{
public:
    void Write(const Record& rec) override
    {
        if (m_fd < 0) return; // desligado (pasta indisponível)
        char line[kTermLineLen];
        char stamp[40] = {};
        // hora local legível por linha (o ficheiro sobrevive entre
        // sessões; o timestamp resolve "quando é que isto aconteceu")
        const std::time_t now = std::time(nullptr);
        std::tm tmv{};
#if defined(_WIN32)
        localtime_s(&tmv, &now);
#else
        localtime_r(&now, &tmv);
#endif
        std::snprintf(stamp, sizeof(stamp), "%04d-%02d-%02d %02d:%02d:%02d",
                      tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
                      tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
        const int n = std::snprintf(
            line, sizeof(line), "[%s] %s %s: %s%s%s\n",
            stamp, ToString(rec.severity), rec.code.ToString().c_str(),
            rec.message.c_str(),
            rec.detail.empty() ? "" : " | ",
            rec.detail.c_str());
        if (n <= 0) return;
        std::lock_guard<std::mutex> lk(m_mu);
        // write(2) directo: linha a linha, sem buffering — o que já
        // foi escrito está no disco mesmo que o processo morra a
        // seguir (era o requisito do "com flush")
        VYGO_WRITE_FD(m_fd, line,
                      static_cast<usize>(n) < sizeof(line)
                          ? static_cast<usize>(n)
                          : sizeof(line) - 1);
    }
    const char* Name() const override { return "TerminalFileSink"; }

    /// Abre o ficheiro da sessão (chamado no Initialize; falha =
    /// sink desligado, NUNCA impede a engine de arrancar).
    void Open(const std::string& dir)
    {
        std::lock_guard<std::mutex> lk(m_mu);
        CloseLocked();
        char stamp[24] = {};
        char date[40] = {};
        UtcFromTime(NowSeconds(), date, sizeof(date), stamp, sizeof(stamp));
        m_path = dir + "/terminal_" + std::string(stamp) + ".log";
        m_fd = VYGO_OPEN_APPEND(m_path.c_str());
    }
    /// Fecha (encerramento limpo).
    void Close()
    {
        std::lock_guard<std::mutex> lk(m_mu);
        CloseLocked();
    }
    /// Caminho do ficheiro da sessão ("" se desligado).
    [[nodiscard]] const std::string& Path() const { return m_path; }
    /// true se o sink está activo (fd aberto).
    [[nodiscard]] bool Active() const { return m_fd >= 0; }

private:
    void CloseLocked()
    {
        if (m_fd >= 0) { VYGO_CLOSE_FD(m_fd); m_fd = -1; }
    }
    static constexpr usize kTermLineLen = 512;
    std::mutex m_mu;
    int        m_fd = -1;
    std::string m_path;
};

/// Mantém as últimas linhas do log (para o relatório) — TODOS os níveis.
class CrashTailSink final : public IDiagSink
{
public:
    void Write(const Record& rec) override
    {
        char line[kTailLineLen];
        std::snprintf(line, sizeof(line), "%s %s: %s%s%s",
                      ToString(rec.severity), rec.code.ToString().c_str(),
                      rec.message.c_str(),
                      rec.detail.empty() ? "" : " | ",
                      rec.detail.c_str());
        line[kTailLineLen - 1] = '\0';
        std::lock_guard<std::mutex> lk(g_tailMu);
        std::memcpy(g_tail[g_tailNext], line, kTailLineLen);
        g_tailNext = (g_tailNext + 1) % kTailLines;
        if (g_tailCount < kTailLines) ++g_tailCount;
    }
    const char* Name() const override { return "CrashTailSink"; }
};

/// Falhas SEM crash (Warning+) -> incidentos.log (persistente).
class CrashIncidentSink final : public IDiagSink
{
public:
    void Write(const Record& rec) override
    {
        if (rec.severity < Severity::Warning) return;
        CrashCapture::RecordIncident(
            std::string("diag ") + ToString(rec.severity) + " " +
            rec.code.ToString(),
            rec.detail.empty() ? rec.message
                               : rec.message + " | " + rec.detail);
    }
    const char* Name() const override { return "CrashIncidentSink"; }
};

std::shared_ptr<CrashTailSink>     g_tailSink;
std::shared_ptr<CrashIncidentSink> g_incidentSink;
std::shared_ptr<TerminalFileSink>  g_terminalFileSink; // P2: registo persistente

/// P2: definição (declaração no topo, antes do WriteReportRaw) — copia
/// o ficheiro da sessão para junto do relatório. Async-safe: só open/
/// read/write/close (sem std::filesystem, sem alocação pesada).
void WriteReportArchiveTerminal(const char* reportPath)
{
    if (reportPath == nullptr || reportPath[0] == '\0') return;
    if (g_terminalFileSink == nullptr || !g_terminalFileSink->Active())
        return;
    const std::string& src = g_terminalFileSink->Path();
    if (src.empty()) return;
    // destino: troca "crash_" por "terminal_" no nome (mesma pasta)
    const char* base = std::strrchr(reportPath, '/');
    const char* sep2 = std::strrchr(reportPath, '\\');
    if (sep2 != nullptr && (base == nullptr || sep2 > base)) base = sep2;
    if (base == nullptr) return;
    std::string dst(reportPath, static_cast<usize>(base - reportPath) + 1);
    dst += "terminal_";
    dst += (std::strncmp(base + 1, "crash_", 6) == 0)
        ? std::string(base + 7) : std::string(base + 1);

    const int in = VYGO_OPEN_READ(src.c_str()); // leitura do registo
    if (in < 0) return;
    char buf[4096];
    usize total = 0;
    const int out = VYGO_OPEN_WRITE(dst.c_str());
    if (out < 0) { VYGO_CLOSE_FD(in); return; }
    for (;;)
    {
        const isize rd = VYGO_READ_FD(in, buf, sizeof(buf));
        if (rd <= 0) break;
        VYGO_WRITE_FD(out, buf, static_cast<usize>(rd));
        total += static_cast<usize>(rd);
    }
    VYGO_CLOSE_FD(in);
    VYGO_CLOSE_FD(out);
    (void)total;
}

bool ReadSmallText(const std::string& path, std::string* out)
{
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) return false;
    char buf[4096];
    usize n = 0;
    while ((n = static_cast<usize>(std::fread(buf, 1, sizeof(buf), f))) > 0)
        out->append(buf, n);
    std::fclose(f);
    return true;
}

} // namespace

// ------------------------------------------------------------ ciclo de vida

bool CrashCapture::Initialize(const std::string& filesDir,
                              DiagnosticsHub* hub)
{
    const std::string dir = filesDir.empty() ? std::string(".") : filesDir;
    // separadores GENÉRICOS ('/') desde o início: os caminhos construídos
    // por WriteReport/ListReports têm de COMPARAR bem em todas as
    // plataformas (no MSVC o path de entrada vinha com '')
    g_filesDir = (std::filesystem::path(dir) / "Crashes").generic_string();

    // pasta dos relatórios (filesystem: contexto normal; erros ignorados —
    // a existência é verificada logo a seguir)
    std::error_code ec;
    std::filesystem::create_directories(g_filesDir, ec);
    if (!std::filesystem::is_directory(std::filesystem::path(g_filesDir), ec))
    {
        g_filesDir.clear();
        g_active = false;
        return false;
    }

    // marcador da sessão anterior (para os avisos de arranque)
    std::string prev;
    g_prevSessionStart = 0;
    if (ReadSmallText(g_filesDir + "/" + kSessionMarker, &prev))
        g_prevSessionStart = static_cast<u64>(std::atoll(prev.c_str()));
    if (std::FILE* f = std::fopen((g_filesDir + "/" + kSessionMarker).c_str(), "w"))
    {
        std::fprintf(f, "%lld\n", static_cast<long long>(NowSeconds()));
        std::fclose(f);
    }

    // handlers (uma vez por processo)
    if (!g_active)
    {
        std::signal(SIGABRT, VygoCrashSignalHandler);
        std::signal(SIGFPE,  VygoCrashSignalHandler);
        std::signal(SIGILL,  VygoCrashSignalHandler);
        std::signal(SIGSEGV, VygoCrashSignalHandler);
#ifdef SIGBUS
        std::signal(SIGBUS,  VygoCrashSignalHandler);
#endif
        std::set_terminate(VygoCrashTerminateHandler);
    }

    // sinks: liga ao canal principal do hub. Dedupe POR NOME — nunca por
    // ponteiro: o endereço de um hub destruído pode ser reciclado por um
    // hub novo (unique_ptr em testes/Activity recriada) e a comparação
    // de ponteiros saltava o registo (bug apanhado pelo teste crash).
    if (hub != nullptr)
    {
        if (g_tailSink == nullptr)
        {
            g_tailSink = std::make_shared<CrashTailSink>();
            g_incidentSink = std::make_shared<CrashIncidentSink>();
        }
        Channel& main = hub->Main();
        if (!main.HasSink(g_tailSink->Name()))
            main.AddSink(g_tailSink);
        if (!main.HasSink(g_incidentSink->Name()))
            main.AddSink(g_incidentSink);
        // P2: registo persistente do terminal — mesma via do ring (o
        // que aparece no Terminal do editor vai para o ficheiro com
        // flush por linha). Falha na abertura = sink desligado (a
        // engine segue; só não há ficheiro).
        if (g_terminalFileSink == nullptr)
            g_terminalFileSink = std::make_shared<TerminalFileSink>();
        g_terminalFileSink->Open(g_filesDir);
        if (g_terminalFileSink->Active() &&
            !main.HasSink(g_terminalFileSink->Name()))
            main.AddSink(g_terminalFileSink);
    }

    g_active = true;
    g_shuttingDown = false;
    return true;
}

void CrashCapture::Shutdown()
{
    // sessão LIMPA: apaga o marcador de arranque para a próxima execução
    // não avisar de crashes antigos (a sessão corrente terminou bem).
    if (!g_active) return;
    g_shuttingDown = true;
    if (!g_filesDir.empty())
        std::remove((g_filesDir + "/" + kSessionMarker).c_str());
    // P2: fechar o registo persistente do terminal (flush final; o
    // ficheiro da sessão FICA em disco — é o histórico completo)
    if (g_terminalFileSink != nullptr) g_terminalFileSink->Close();
    // a captura durante o encerramento continua (g_active mantém-se)
}

bool CrashCapture::IsActive() { return g_active; }

// ------------------------------------------------------------- relatórios

std::string CrashCapture::WriteReport(const std::string& cause,
                                      const std::string& message)
{
    char path[512] = {};
    if (WriteReportRaw(cause.c_str(), message.c_str(), path, sizeof(path)))
        return path;
    return {};
}

std::vector<CrashReportEntry> CrashCapture::ListReports()
{
    std::vector<CrashReportEntry> out;
    if (!g_active || g_filesDir.empty()) return out;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(
             std::filesystem::path(g_filesDir), ec))
    {
        const std::string name = entry.path().filename().string();
        // P2: além dos relatórios (crash_*), a lista mostra também os
        // ARQUIVOS de terminal das sessões que crashearam
        // (terminal_<stamp>.txt — cópia do registo persistente feita
        // pelo handler). O terminal_<stamp>.log da sessão CORRENTE
        // (histórico vivo) não entra: só se torna captura quando um
        // crash o arquiva como .txt.
        const bool isReport = name.rfind("crash_", 0) == 0;
        const bool isArchivedTerminal =
            name.rfind("terminal_", 0) == 0 &&
            name.size() > 4 && name.substr(name.size() - 4) == ".txt";
        if (!isReport && !isArchivedTerminal) continue;
        if (name.size() < 4 || name.substr(name.size() - 4) != ".txt") continue;
        if (!entry.is_regular_file(ec)) continue;
        CrashReportEntry e;
        e.name = name;
        e.path = entry.path().generic_string(); // "/" em TODAS as plataformas
        // mtime em SEGUNDOS time_t (stat — a época do file_time_type do
        // std::filesystem não é portável entre plataformas)
        struct stat st{};
        e.mtime = (::stat(e.path.c_str(), &st) == 0)
            ? static_cast<u64>(st.st_mtime) : 0;
        out.push_back(e);
    }
    std::sort(out.begin(), out.end(),
              [](const CrashReportEntry& a, const CrashReportEntry& b)
              {
                  // mtime desc; desempate: o RELATÓRIO (crash_*) vem
                  // antes do arquivo de sessão (terminal_*) do mesmo
                  // segundo — o par nasce do MESMO crash (P2)
                  if (a.mtime != b.mtime) return a.mtime > b.mtime;
                  const bool aCrash = a.name.rfind("crash_", 0) == 0;
                  const bool bCrash = b.name.rfind("crash_", 0) == 0;
                  if (aCrash != bCrash) return aCrash;
                  return a.name < b.name;
              });
    return out;
}

std::string CrashCapture::ReadReport(const std::string& path)
{
    std::string out;
    ReadSmallText(path, &out);
    return out;
}

bool CrashCapture::DeleteReport(const std::string& path)
{
    const usize slash = path.find_last_of("/\\");
    const std::string base = (slash == std::string::npos)
        ? path : path.substr(slash + 1);
    if (base == kIncidentsName || base == kSessionMarker) return false;
    std::error_code ec;
    return std::filesystem::remove(std::filesystem::path(path), ec) > 0;
}

u32 CrashCapture::DeleteAll()
{
    u32 n = 0;
    for (const CrashReportEntry& e : ListReports())
        if (DeleteReport(e.path)) ++n;
    if (!g_filesDir.empty())
    {
        std::error_code ec;
        std::filesystem::remove(
            std::filesystem::path(g_filesDir + "/" + kIncidentsName), ec);
    }
    return n;
}

// -------------------------------------------------------------- incidentes

void CrashCapture::RecordIncident(const std::string& kind,
                                  const std::string& message)
{
    if (!g_active || g_filesDir.empty()) return;
    char stamp[32];
    UtcFromTime(NowSeconds(), stamp, sizeof(stamp), nullptr, 0);
    std::lock_guard<std::mutex> lk(g_incidentMu);
    if (std::FILE* f = std::fopen((g_filesDir + "/" + kIncidentsName).c_str(), "a"))
    {
        std::fprintf(f, "[%s] %s: %s\n", stamp, kind.c_str(), message.c_str());
        std::fclose(f);
    }
}

std::vector<std::string> CrashCapture::StartupWarnings()
{
    std::vector<std::string> out;
    if (!g_active || g_prevSessionStart == 0) return out; // 1.ª execução
    for (const CrashReportEntry& e : ListReports())
    {
        if (e.mtime < g_prevSessionStart) break; // ordenado por mtime desc
        // P2: um crash gera 2 ficheiros (crash_*.txt + terminal_*.txt
        // arquivado) — o AVISO aponta para o RELATÓRIO (o arquivo de
        // sessão é material de apoio, não um 2.º crash)
        if (e.name.rfind("crash_", 0) != 0) continue;
        out.push_back("crash detectado: " + e.name);
    }
    return out;
}

std::string CrashCapture::ReportsDir() { return g_filesDir; }

std::string CrashCapture::TerminalLogPath()
{
    return (g_terminalFileSink != nullptr) ? g_terminalFileSink->Path()
                                           : std::string();
}

} // namespace vygo::vd
