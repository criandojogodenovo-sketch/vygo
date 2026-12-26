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

    // 2) relatório gravado com as 4 secções pedidas
    const auto reports = vd::CrashCapture::ListReports();
    VTEST_CHECK(reports.size() == 1);
    if (!reports.empty())
    {
        VTEST_CHECK(FileContains(reports[0].path, "VYGO CRASH REPORT"));
        VTEST_CHECK(FileContains(reports[0].path, "Data:"));
        VTEST_CHECK(FileContains(reports[0].path, "Causa: SIGSEGV"));
        VTEST_CHECK(FileContains(reports[0].path, "Stack:"));
        VTEST_CHECK(FileContains(reports[0].path, "Log ("));
    }

    // 3) aviso de arranque: o crash do filho é reportado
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

    // lista: relatórios (não conta o incidentos.log)
    const auto list = vd::CrashCapture::ListReports();
    VTEST_CHECK(list.size() == 1);
    VTEST_CHECK(!list.empty() && list[0].path == path);

    // apagar um a um
    VTEST_CHECK(vd::CrashCapture::DeleteReport(path));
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

    // DeleteAll limpa tudo (relatórios + incidentes)
    vd::CrashCapture::WriteReport("x", "y");
    VTEST_CHECK(vd::CrashCapture::DeleteAll() == 1);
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

int main()
{
    for (const auto& t : vtest::Registry()) t.fn();
    if (vtest::FailureCount() == 0) std::printf("crash: todos os testes passaram\n");
    else std::printf("crash: %d FALHAS\n", vtest::FailureCount());
    std::error_code ec;
    std::filesystem::remove_all(TestDir(), ec);
    return vtest::FailureCount() == 0 ? 0 : 1;
}
