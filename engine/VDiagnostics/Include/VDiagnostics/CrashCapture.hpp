// VYGO Engine — VDiagnostics/CrashCapture.hpp
// Captura de crash (bloco 8 do PR #4):
//  - excepções C++ não tratadas (std::set_terminate) e sinais nativos
//    (SIGSEGV/SIGABRT/SIGBUS/SIGFPE/SIGILL) gravam um RELATÓRIO em
//    ficheiro: data, causa, stack e as últimas linhas do log.
//  - falhas SEM crash (import, gravação, shaders — Severity>=Warning do
//    hub de diagnóstico) ficam registadas em <dir>/Crashes/incidentos.log.
//  - no arranque seguinte, StartupWarnings() devolve os crashes novos
//    desde a última execução (aviso "a app fechou inesperadamente").
// Camada PARTILHADA: corre em Android, Windows e Linux (a UI de listagem
// é que é por plataforma — Definições no Android; consola no desktop).
// O tratamento do sinal é "best effort" (como todos os capturadores):
// escreve com write(2), devolve o sinal ao tratamento do sistema (o
// Android continua a produzir tombstone/ApplicationExitInfo).

#pragma once

#include "VCore/Fundamental.hpp"
#include "VDiagnostics/Diagnostics.hpp"

#include <string>
#include <vector>

namespace vygo::vd
{

/// Um relatório de crash em disco (crash_*.txt ou crash_java_*.txt).
struct CrashReportEntry
{
    std::string path;  // absoluto
    std::string name;  // nome do ficheiro
    u64         mtime = 0; // segundos (ordenação: mais recente primeiro)
};

/// Captura de crash (singleton de processo; Initialize idempotente).
class CrashCapture
{
public:
    /// Instala handlers + cria <filesDir>/Crashes + liga o sink de
    /// incidentes ao hub. filesDir: pasta PRIVADA da app (nunca dentro do
    /// projecto — os crashes sobrevivem a trocas de projecto). hub pode
    /// ser nullptr (só ficheiros, sem incidentes/ring).
    /// Devolve false se a pasta não for criável (captura desligada).
    static bool Initialize(const std::string& filesDir,
                           DiagnosticsHub* hub);

    /// Encerramento limpo: escreve o marcador da sessão (não é chamado
    /// quando o processo morre a crashe — é exactamente o que distingue).
    static void Shutdown();

    [[nodiscard]] static bool IsActive();

    // ---------------------------------------------------------- relatórios

    /// Escreve um relatório de crash (CAUSA + mensagem livres). Chamado
    /// pelo handler de sinal (best-effort) e pelos testes (determinístico).
    /// Devolve o caminho escrito ("" se falhou).
    static std::string WriteReport(const std::string& cause,
                                   const std::string& message);

    /// Relatórios em disco, mais recente primeiro (crash_* apenas; o
    /// incidentos.log não é um relatório).
    [[nodiscard]] static std::vector<CrashReportEntry> ListReports();

    /// Lê um relatório (texto completo). "" se ilegível.
    [[nodiscard]] static std::string ReadReport(const std::string& path);

    /// Apaga um relatório (true se apagou). incidentos.log recusa-se.
    static bool DeleteReport(const std::string& path);

    /// Apaga TODOS os relatórios (inclui incidentos.log).
    static u32 DeleteAll();

    // -------------------------------------------------------- incidentes

    /// Registo imediato de falha SEM crash (import/gravação/shader...).
    /// Escreve em <dir>/Crashes/incidentos.log (anexa; nunca perde).
    static void RecordIncident(const std::string& kind,
                               const std::string& message);

    /// P2 (registo persistente do terminal): caminho do ficheiro de
    /// log da sessão actual (<dir>/Crashes/terminal_<stamp>.log, uma
    /// linha por registo do terminal com flush imediato). "" se o
    /// sink estiver desligado (pasta indisponível). Ao crashe, o
    /// relatório arquiva a cópia da sessão (terminal_<stamp>.txt
    /// junto do crash_*.txt).
    [[nodiscard]] static std::string TerminalLogPath();

    // ------------------------------------------------ arranque (aviso)

    /// Avisos de arranque: crashes detectados desde o INÍCIO da última
    /// execução (uma app que crashe durante a sessão gera aviso na
    /// seguinte). Vazio na 1.ª execução/sem crashes.
    [[nodiscard]] static std::vector<std::string> StartupWarnings();

    /// Pasta dos relatórios (com barra final implícita removida).
    [[nodiscard]] static std::string ReportsDir();
};

} // namespace vygo::vd
