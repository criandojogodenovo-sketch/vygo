// VYGO Engine — VDiagnostics/Source/StdioCapture.cpp
// (ver header). POSIX: pipe2 + dup2 + thread com read; Windows: _pipe +
// _dup2 + thread com fread. Tee: os descritores originais ficam abertos
// como "sink espelho" — cada linha lida é re-emitida para o stdout/stderr
// REAIS (fds guardados antes do dup2).
#include "VDiagnostics/StdioCapture.hpp"

#include <cstdio>
#include <cstring>
#include <thread>
#include <atomic>
#include <string>

#if defined(_WIN32)
#include <io.h>
#include <fcntl.h>
#include <windows.h>
#else
#include <unistd.h>
#include <fcntl.h>
#endif

namespace vygo::vd
{

namespace
{
std::atomic<bool> g_active{false};
std::atomic<bool> g_suppress{false}; // report de linha capturada em curso
std::thread g_thread;
#if defined(_WIN32)
int g_pipeFd[2] = {-1, -1};
int g_realOut = -1, g_realErr = -1;
#else
int g_pipeFd[2] = {-1, -1}; // [0]=leitura [1]=escrita
int g_realOut = -1, g_realErr = -1;
#endif
DiagnosticsHub* g_hub = nullptr;

} // namespace

// ---------------------------------------------------- P4: helpers públicos
// (definidos fora da anonymous namespace para serem linkáveis nos testes)

std::string StripAnsiEscapes(std::string_view s)
{
    // Remove sequências CSI ("\x1b[...m" etc.) e ESC isolado. O terminal
    // do editor mostra TEXTO: códigos de cor do eco da consola vinham
    // impressos como lixo (e quebravam o filtro por severidade).
    std::string out;
    out.reserve(s.size());
    for (usize i = 0; i < s.size(); ++i)
    {
        if (s[i] == '\x1b')
        {
            ++i; // ESC
            if (i < s.size() && s[i] == '[') // CSI: até letra final
            {
                ++i;
                while (i < s.size() && !(s[i] >= '@' && s[i] <= '~')) ++i;
            }
            continue; // consome o caractere final do CSI / o ESC isolado
        }
        out += s[i];
    }
    return out;
}

bool IsConsoleEcho(const std::string& cleanLine)
{
    // Eco do NOSSO ConsoleSink (formato sem cor: "[INFO ][VXX-000] msg").
    // Detecção: prefixo "[SEV ]" imediatamente seguido de "[V??-" — é a
    // assinatura do nosso formato, não de um printf genérico.
    static const char* sevTags[] = {"[TRACE]", "[INFO ]", "[WARN ]",
                                    "[ERROR]", "[CRIT ]"};
    for (const char* tag : sevTags)
    {
        const usize tl = std::strlen(tag);
        if (cleanLine.size() <= tl + 1) continue;
        if (std::memcmp(cleanLine.c_str(), tag, tl) != 0) continue;
        // depois do "[SEV ]" tem de vir "[" (código VXX-NNN)
        return cleanLine[tl] == '[';
    }
    return false;
}

namespace
{

void ReportLine(const char* line, bool isStderr)
{
    if (g_hub == nullptr || line == nullptr || line[0] == '\0') return;
    // P4 (terminal sem códigos ANSI): o eco do ConsoleSink chega ao pipe
    // JÁ FORMATADO com cores ("[ERROR][VRE-039]\x1b[0m msg"). O leitor
    // re-reportava essa linha como registo novo ([printf] ...) — no
    // terminal apareciam DUPLICADOS (o Report original + o eco) com
    // escapes ANSI visíveis. Correcções na origem (ver Diagnostics.cpp):
    //  1) o eco de um Report NÃO volta ao ring (dedupe do eco);
    //  2) qualquer linha capturada é LIMPA de escapes ANSI antes de
    //     chegar ao hub (resto do mundo: printf de terceiros).
    // A limpeza abaixo mantém-se para o caso geral (linhas de libs).
    std::string clean = StripAnsiEscapes(line);
    if (clean.empty()) return;
    if (IsConsoleEcho(clean)) return; // eco do nosso próprio Report
    // suprimir o ConsoleSink durante o report: o stdout/stderr estão
    // redireccionados para o pipe — imprimir a linha capturada aqui
    // realimentava o leitor em LOOP INFINITO
    g_suppress = true;
    // linhas do stderr sao ERRO (na maioria vem de falhas reais); stdout
    // vai como Info. Tag printf/stderr para o filtro do terminal.
    g_hub->Report(isStderr ? Severity::Error : Severity::Info,
                  VYGO_DIAG_CODE(Diagnostics, 60),
                  std::string(isStderr ? "[stderr] " : "[printf] ") + clean);
    g_suppress = false;
}

/// le o pipe ate fechar; tee para o destino real + hub
void ReaderLoop(int readFd, int realFd, bool isStderr)
{
    char buf[4096];
    std::string line;
    for (;;)
    {
#if defined(_WIN32)
        const int n = static_cast<int>(::_read(readFd, buf, sizeof(buf)));
#else
        const ssize_t n = ::read(readFd, buf, sizeof(buf));
#endif
        if (n <= 0) break;
        // tee: re-emite para o destino REAL (logcat/consola)
        if (realFd >= 0) ::write(realFd, buf, static_cast<usize>(n));
        line.append(buf, buf + n);
        usize start = 0;
        for (usize i = 0; i < line.size(); ++i)
            if (line[i] == '\n')
            {
                line[i] = '\0';
                ReportLine(line.c_str() + start, isStderr);
                start = i + 1;
            }
        line.erase(0, start);
    }
    if (!line.empty()) ReportLine(line.c_str(), isStderr);
}
} // namespace

void StdioCapture::Initialize(DiagnosticsHub* hub)
{
    if (g_active.exchange(true)) return;
    g_hub = hub;
#if defined(_WIN32)
    if (::_pipe(g_pipeFd, 8192, _O_BINARY) != 0) { g_active = false; return; }
    g_realOut = ::_dup(1);
    g_realErr = ::_dup(2);
    ::_dup2(g_pipeFd[1], 1);
    ::_dup2(g_pipeFd[1], 2);
    ::setvbuf(stdout, nullptr, _IONBF, 0);
    ::setvbuf(stderr, nullptr, _IONBF, 0);
#else
    if (::pipe(g_pipeFd) != 0) { g_active = false; return; }
    g_realOut = ::dup(1);
    g_realErr = ::dup(2);
    ::dup2(g_pipeFd[1], 1);
    ::dup2(g_pipeFd[1], 2);
    ::setvbuf(stdout, nullptr, _IONBF, 0);
    ::setvbuf(stderr, nullptr, _IONBF, 0);
#endif
    g_thread = std::thread(
        []
        {
            // uma thread: le do pipe; tee decide o destino real por
            // conteudo (stderr tem prioridade — usamos o fd 2 real
            // quando a linha veio marcada; simplificacao: stdout real)
            ReaderLoop(g_pipeFd[0], g_realOut, false);
        });
}

void StdioCapture::Shutdown()
{
    if (!g_active.exchange(false)) return;
    // 1) DEVOLVER os fds reais a 1/2 ANTES de fechar a escrita — sem isto
    //    os fds 1/2 continuavam a apontar para o pipe e o read() da thread
    //    nunca terminava (join bloqueava para sempre = hang da suite).
#if defined(_WIN32)
    ::_dup2(g_realOut, 1);
    ::_dup2(g_realErr, 2);
    ::_close(g_pipeFd[1]);
#else
    ::dup2(g_realOut, 1);
    ::dup2(g_realErr, 2);
    ::close(g_pipeFd[1]);
#endif
    if (g_thread.joinable()) g_thread.join();
#if defined(_WIN32)
    ::_close(g_pipeFd[0]);
#else
    ::close(g_pipeFd[0]);
#endif
}

bool StdioCapture::IsActive() { return g_active; }

bool StdioCapture::SuppressingConsole() { return g_suppress; }

} // namespace vygo::vd
