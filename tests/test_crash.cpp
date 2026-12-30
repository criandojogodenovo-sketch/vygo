// VYGO — tests/test_crash.cpp
// Bloco 8 (captura de crash): relatório em ficheiro com data/causa/stack/
// log; incidentes sem crash (import/gravação/shaders via hub Warning+);
// aviso de arranque após fecho inesperado. A via do SINAL é testada com
// fork(): o FILHO morre com SIGSEGV DEPOIS de o capturador ter sido
// instalado — o PAI valida o ficheiro e que a morte continua a ser
// reportada pelo sistema (WIFSIGNALED). POSIX only (fork); em Windows o
// WriteReport/incidentos mantêm-se cobertos, a via do sinal fica NOT
// TESTED nessa plataforma.

#include "VDiagnostics/CrashCapture.hpp"
#include "VDiagnostics/Diagnostics.hpp"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <process.h>
#include <io.h>
#else
#include <unistd.h>
#endif

#if !defined(_WIN32) && !defined(__ANDROID__)
#include <sys/wait.h>
#endif

#include "vtest.hpp"

using namespace vygo;

namespace
{

std::string TestDir()
{
#if defined(_WIN32)
    const unsigned long pid = static_cast<unsigned long>(::_getpid());
#else
    const long pid = static_cast<long>(::getpid());
#endif
    return std::filesystem::temp_directory_path().string() +
           "/vygo_test_crash_" + std::to_string(pid % 100000);
}

/// limpa e cria a pasta de teste
void ResetDir()
{
    std::error_code ec;
    std::filesystem::remove_all(TestDir(), ec);
    std::filesystem::create_directories(TestDir(), ec);
}

/// Escreve o marcador de sessão ANTERIOR (simula um arranque prévio):
/// sem ele, StartupWarnings trata a sessão como 1.ª execução e não
/// avisa de nada.
void SeedSessionMarker(long secondsAgo)
{
    std::error_code ec;
    std::filesystem::create_directories(TestDir() + "/Crashes", ec);
    if (std::FILE* f = std::fopen(
            (TestDir() + "/Crashes/sessao.txt").c_str(), "w"))
    {
        const long t = static_cast<long>(std::time(nullptr)) - secondsAgo;
        std::fprintf(f, "%ld\n", t);
        std::fclose(f);
    }
}

bool FileContains(const std::string& path, const std::string& needle)
{
    std::string txt = vd::CrashCapture::ReadReport(path);
    return txt.find(needle) != std::string::npos;
}

} // namespace

// ---------------------------------------------------------------- suites

VTEST(crash_signal_report)
{
    // ordem IMPORTANTE: este teste corre antes de Initialize no PAI para
    // o marcador de sessão referir a hora do arranque do PAI (o crash do
    // filho tem de contar como "desde a última execução").
#if !defined(_WIN32) && !defined(__ANDROID__)
    ResetDir();
    SeedSessionMarker(10); // houve um arranque anterior: o crash conta
    auto hub = vd::DiagnosticsHub::CreateDefault(false);
    VTEST_CHECK(vd::CrashCapture::Initialize(TestDir(), hub.get()));

    // 1) filho morre com SIGSEGV — o handler escreve o relatório
    pid_t pid = ::fork();
    if (pid == 0)
    {
        // filho: herda handlers + pasta; crash REAL
        volatile int* bad = nullptr;
        *bad = 1; // SIGSEGV
        _exit(42); // não deve chegar aqui
    }
    VTEST_CHECK(pid > 0);
    int status = 0;
    VTEST_CHECK(::waitpid(pid, &status, 0) == pid);
    // o sinal é devolvido ao sistema: a morte continua visível como crash
    VTEST_CHECK(WIFSIGNALED(status));
    VTEST_CHECK_EQ(WTERMSIG(status), SIGSEGV);

    // 2) relatório gravado com as 4 secções pedidas.
    // P2: um crash gera 2 ficheiros (crash_*.txt + terminal_*.txt
    // arquivado da sessão) — o relatório é o 1.º (mtime desc)
    const auto reports = vd::CrashCapture::ListReports();
    VTEST_CHECK(reports.size() == 2);
    if (!reports.empty())
    {
        VTEST_CHECK(FileContains(reports[0].path, "VYGO CRASH REPORT"));
        VTEST_CHECK(FileContains(reports[0].path, "Data:"));
        VTEST_CHECK(FileContains(reports[0].path, "Causa: SIGSEGV"));
        VTEST_CHECK(FileContains(reports[0].path, "Stack:"));
        VTEST_CHECK(FileContains(reports[0].path, "Log ("));
    }
    // P2: o arquivo da sessão (terminal_*.txt) está lá também
    if (reports.size() >= 2)
        VTEST_CHECK(reports[1].name.rfind("terminal_", 0) == 0);

    // 3) aviso de arranque: o crash do filho é reportado (só o
    // RELATÓRIO conta como crash — o arquivo não é 2.º aviso)
    const auto warns = vd::CrashCapture::StartupWarnings();
    VTEST_CHECK(warns.size() == 1);
    VTEST_CHECK(!warns.empty() &&
                warns[0].find("crash_") != std::string::npos);
#else
    std::printf("    (via de sinal: NOT TESTED nesta plataforma — sem fork)\n");
#endif
}

VTEST(crash_write_and_list)
{
    ResetDir();
    auto hub = vd::DiagnosticsHub::CreateDefault(false);
    VTEST_CHECK(vd::CrashCapture::Initialize(TestDir(), hub.get()));

    // algumas linhas de log para o tail
    hub->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, 21),
                "linha de log 1");
    hub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Assets, 2),
                "import falhou", {}, "x.glb — formato inválido");

    const std::string path = vd::CrashCapture::WriteReport(
        "teste unitário", "mensagem do teste");
    VTEST_CHECK(!path.empty());
    VTEST_CHECK(FileContains(path, "Causa: teste unitário"));
    VTEST_CHECK(FileContains(path, "Mensagem: mensagem do teste"));
    VTEST_CHECK(FileContains(path, "Data:"));
    VTEST_CHECK(FileContains(path, "Stack:"));
    // o tail do log vai no relatório (a última linha reportada acima)
    VTEST_CHECK(FileContains(path, "import falhou"));

    // lista: relatórios (não conta o incidentos.log). P2: o crash
    // arquiva a sessão => 2 entradas (crash_*.txt + terminal_*.txt)
    const auto list = vd::CrashCapture::ListReports();
    VTEST_CHECK(list.size() == 2);
    VTEST_CHECK(!list.empty() && list[0].path == path);

    // apagar um a um
    VTEST_CHECK(vd::CrashCapture::DeleteReport(path));
    VTEST_CHECK(vd::CrashCapture::ListReports().size() == 1);
    VTEST_CHECK(vd::CrashCapture::DeleteAll() == 1);
    VTEST_CHECK(vd::CrashCapture::ListReports().empty());
}

VTEST(crash_incidents_no_crash)
{
    ResetDir();
    auto hub = vd::DiagnosticsHub::CreateDefault(false);
    VTEST_CHECK(vd::CrashCapture::Initialize(TestDir(), hub.get()));

    // falhas SEM crash chegam pelo hub (import, gravação, shaders)
    hub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Assets, 2),
                "import falhou", {}, "Assets/Imported/x.glb — bin ausente");
    hub->Report(vd::Severity::Warning, VYGO_DIAG_CODE(Editor, 1),
                "aviso de gravação");
    hub->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, 3),
                "isto NÃO é incidente (Info)");
    vd::CrashCapture::RecordIncident("shader", "pbr.frag não compilou: X");

    const std::string inc = vd::CrashCapture::ReportsDir() + "/incidentos.log";
    VTEST_CHECK(FileContains(inc, "import falhou"));
    VTEST_CHECK(FileContains(inc, "aviso de gravação"));
    VTEST_CHECK(FileContains(inc, "pbr.frag não compilou"));
    VTEST_CHECK(!FileContains(inc, "NÃO é incidente"));

    // incidentos não entra na lista de relatórios nem é apagável à unha
    VTEST_CHECK(vd::CrashCapture::ListReports().empty());
    VTEST_CHECK(!vd::CrashCapture::DeleteReport(inc));

    // DeleteAll limpa tudo (relatórios + arquivos de sessão + incidentes)
    vd::CrashCapture::WriteReport("x", "y");
    VTEST_CHECK(vd::CrashCapture::DeleteAll() == 2); // crash + terminal arquivado
    VTEST_CHECK(vd::CrashCapture::ListReports().empty());
    VTEST_CHECK(vd::CrashCapture::ReadReport(inc).empty());
}

VTEST(crash_shutdown_clears_warning)
{
    // sessão com crash + encerramento LIMPO: o marcador é apagado e a
    // execução seguinte NÃO volta a avisar (a sessão terminou bem)
    ResetDir();
    SeedSessionMarker(10);
    auto hub = vd::DiagnosticsHub::CreateDefault(false);
    VTEST_CHECK(vd::CrashCapture::Initialize(TestDir(), hub.get()));
    vd::CrashCapture::WriteReport("x", "y");
    vd::CrashCapture::Shutdown();
    VTEST_CHECK(vd::CrashCapture::Initialize(TestDir(), hub.get()));
    VTEST_CHECK(vd::CrashCapture::StartupWarnings().empty());

    // sessão que CRASHEOU (sem Shutdown): o marcador fica e a
    // execução seguinte AVISA do ficheiro criado durante a sessão
    vd::CrashCapture::WriteReport("z", "w"); // crash a meio da sessão
    // (sem Shutdown — o processo morreu antes de o chamar)
    VTEST_CHECK(vd::CrashCapture::Initialize(TestDir(), hub.get()));
    const auto warns = vd::CrashCapture::StartupWarnings();
    VTEST_CHECK(warns.size() >= 1);
    vd::CrashCapture::DeleteAll();
}

VTEST(crash_terminal_persistente_flush_por_linha)
{
    // P2 (registo persistente do terminal): cada linha do terminal
    // (hub) vai TAMBÉM para ficheiro com flush imediato — depois de um
    // fecho abrupto a sessão anterior vê-se nas Capturas de crash.
    ResetDir();
    auto hub = vd::DiagnosticsHub::CreateDefault(false);
    VTEST_CHECK(vd::CrashCapture::Initialize(TestDir(), hub.get()));

    // 1) o caminho do registo da sessão existe e é na pasta Crashes
    const std::string term = vd::CrashCapture::TerminalLogPath();
    VTEST_CHECK(!term.empty());
    VTEST_CHECK(term.find("Crashes") != std::string::npos);
    VTEST_CHECK(term.find("terminal_") != std::string::npos);

    // 2) linhas reportadas ao hub aparecem NO FICHEIRO (flush imediato:
    // sem Shutdown, sem fclose — o write(2) já pôs os bytes no disco)
    hub->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, 21),
                "sessão de teste P2 linha 1");
    hub->Report(vd::Severity::Warning, VYGO_DIAG_CODE(Renderer, 41),
                "SURFACE_LOST simulada", {}, "frame saltado");
    VTEST_CHECK(FileContains(term, "sessão de teste P2 linha 1"));
    VTEST_CHECK(FileContains(term, "SURFACE_LOST simulada"));
    VTEST_CHECK(FileContains(term, "frame saltado"));
    // com timestamp por linha (o ficheiro sobrevive entre sessões)
    VTEST_CHECK(FileContains(term, "[20"));

    // 3) o crash ARQUIVA a cópia da sessão junto do relatório:
    // crash_<stamp>.txt => terminal_<stamp>.txt (mesmo stamp)
    const std::string report = vd::CrashCapture::WriteReport(
        "teste P2", "arquivo da sessão");
    VTEST_CHECK(!report.empty());
    const std::string base = report.substr(
        report.find_last_of("/\\") + 1);
    const std::string stamp = base.substr(6, // "crash_".len
        base.size() - 6 - 4);                 // ".txt".len
    const std::string archived = vd::CrashCapture::ReportsDir() +
                                 "/terminal_" + stamp + ".txt";
    VTEST_CHECK(std::filesystem::exists(archived));
    // o arquivo TEM as linhas da sessão (era o requisito: "após um
    // fecho, a sessão anterior vê-se nas Capturas de crash")
    VTEST_CHECK(FileContains(archived, "sessão de teste P2 linha 1"));
    VTEST_CHECK(FileContains(archived, "SURFACE_LOST simulada"));

    // 4) o arquivo aparece na LISTA de capturas (a UI mostra-o)
    bool listed = false;
    for (const auto& e : vd::CrashCapture::ListReports())
        if (e.path == archived) listed = true;
    VTEST_CHECK(listed);

    // 5) o ficheiro da SESSÃO (não-arquivado) NÃO entra na lista (só
    // capturas de crash/reports; o terminal_<stamp>.log da sessão
    // corrente é histórico, não captura)
    bool sessionListed = false;
    for (const auto& e : vd::CrashCapture::ListReports())
        if (e.path == term) sessionListed = true;
    VTEST_CHECK(!sessionListed);

    vd::CrashCapture::Shutdown();
    vd::CrashCapture::DeleteAll();
}

int main()
{
    for (const auto& t : vtest::Registry()) t.fn();
    if (vtest::FailureCount() == 0) std::printf("crash: todos os testes passaram\n");
    else std::printf("crash: %d FALHAS\n", vtest::FailureCount());
    std::error_code ec;
    std::filesystem::remove_all(TestDir(), ec);
    return vtest::FailureCount() == 0 ? 0 : 1;
}
