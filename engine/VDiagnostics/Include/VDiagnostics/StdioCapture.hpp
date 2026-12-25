// VYGO Engine — VDiagnostics/StdioCapture.hpp
// BLOCO 10 (terminal): o terminal do editor só mostrava os registos do
// hub de diagnóstico — printf/stderr do C++ (incl. stage logs), os logs
// da SDL e erros Vulkan do CheckVkResult iam para o logcat/stdout e
// PERDIAM-SE. Este módulo REDIRECCIONA stdout/stderr para um pipe e uma
// thread leitora envia cada linha para o hub (visível nas duas UIs e
// gravada nos incidentes pelo CrashCapture). Camada PARTILHADA: as três
// plataformas usam o mesmo mecanismo.
#pragma once

#include "VDiagnostics/Diagnostics.hpp"

#include <string>
#include <string_view>

namespace vygo::vd
{
class StdioCapture
{
public:
    /// Inicia a captura (idempotente): dup2 dos fds 1/2 para um pipe +
    /// thread leitora -> hub->Report(Info, VDI-060 "printf"). O teclado
    /// de output original continua a receber as linhas (tee) — o logcat
    /// do Android e as consolas desktop não perdem nada.
    static void Initialize(DiagnosticsHub* hub);
    /// Pára a thread e devolve os fds (encerramento ordenado).
    static void Shutdown();
    [[nodiscard]] static bool IsActive();
    /// True enquanto se REPORTA uma linha capturada — o ConsoleSink não
    /// escreve (imprimir para o pipe capturado realimentava o leitor).
    [[nodiscard]] static bool SuppressingConsole();
};

// ------------------------------------------------- P4: terminal limpo
/// Remove sequências de escape ANSI (CSI "\x1b[...X" e ESC isolado) de
/// uma linha. O terminal do editor mostra TEXTO — o eco colorido da
/// consola não pode chegar com escapes visíveis.
[[nodiscard]] std::string StripAnsiEscapes(std::string_view s);

/// True se a linha (já sem ANSI) é o ECO do nosso próprio ConsoleSink
/// (formato "[SEV ][VXX-NNN] ...") — não se re-reporta (era a origem
/// das linhas DUPLICADAS no terminal: o registo original + o eco).
[[nodiscard]] bool IsConsoleEcho(const std::string& cleanLine);
} // namespace vygo::vd
