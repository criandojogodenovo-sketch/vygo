// VYGO Engine — VDiagnostics/Diagnostics.hpp
// Sistema de diagnóstico da VYGO: severidades, módulos, códigos e contexto.
// Não é um "log genérico": cada registo identifica módulo, código, local e
// contexto da ocorrência, permitindo diagnóstico preciso da engine.

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Macros.hpp"

#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace vygo::vd
{

// ----------------------------------------------------------------- severidade

enum class Severity : u8
{
    Trace = 0,   // fluxo interno detalhado (só em builds de diagnóstico)
    Info,        // estado normal e marcos de inicialização
    Warning,     // recuperável, mas merece atenção
    Error,       // operação falhou; a engine continua
    Critical     // estado inconsistente; encerramento controlado iminente
};

/// Converte severidade para etiqueta curta fixa.
[[nodiscard]] const char* ToString(Severity s) noexcept;

// -------------------------------------------------------------------- módulo

/// Módulos da engine que podem reportar diagnóstico.
enum class Module : u8
{
    Core = 0,
    Platform,
    Renderer,
    Scene,
    Objects,
    Script,
    Audio,
    Assets,
    Animation,
    Environment,
    UI,
    Editor,
    Runtime,
    Diagnostics,
    Game, // mensagens vindas de scripts Lua
    Physics // FASE 4: VPhysics (Jolt) — corpos, colisões, triggers, play
};

[[nodiscard]] const char* ToString(Module m) noexcept;

// ---------------------------------------------------------------------- código

/// Código de diagnóstico: módulo + número sequencial dentro do módulo.
/// Convenção: VXX-NNN (ex.: VRE-012 = Renderer, código 12).
struct DiagCode
{
    Module module = Module::Core;
    u16    number = 0;

    constexpr DiagCode() = default;
    constexpr DiagCode(Module m, u16 n) : module(m), number(n) {}

    /// Ex.: "VSC-003".
    [[nodiscard]] std::string ToString() const;

    constexpr auto operator<=>(const DiagCode&) const = default;
};

// Macros de declaração de códigos por módulo (fonte única de verdade).
#define VYGO_DIAG_CODE(moduleEnum, n) ::vygo::vd::DiagCode{::vygo::vd::Module::moduleEnum, (n)}

// ------------------------------------------------------------------- contexto

/// Onde a ocorrência aconteceu; campos opcionais.
struct SourceContext
{
    const char* file       = nullptr; // __FILE__
    int         line       = 0;       // __LINE__
    const char* function   = nullptr; // função/etiqueta do chamador

    [[nodiscard]] bool IsValid() const { return file != nullptr; }
};

// -------------------------------------------------------------------- registo

/// Um registo de diagnóstico imutável.
struct Record
{
    Severity      severity = Severity::Info;
    DiagCode      code{};
    std::string   message;           // descrição detalhada
    SourceContext source;            // local no código (se aplicável)
    std::string   detail;            // contexto adicional (ex.: nome do asset)
    f64           timestamp  = 0.0;  // segundos desde arranque
    u64           frame      = 0;    // frame em que ocorreu
};

// ---------------------------------------------------------------------- sinks

/// Destino de registos (consola, ficheiro, consola do editor...).
class IDiagSink
{
public:
    virtual ~IDiagSink() = default;
    /// Recebe cada registo que passa o filtro global.
    virtual void Write(const Record& rec) = 0;
    virtual const char* Name() const = 0;
};

/// Sink de consola com cores ANSI (ativáveis por flag).
class ConsoleSink : public IDiagSink
{
public:
    explicit ConsoleSink(bool useColor = true) : m_useColor(useColor) {}
    void Write(const Record& rec) override;
    const char* Name() const override { return "ConsoleSink"; }
private:
    bool m_useColor;
};

/// Sink em memória (ring buffer) — alimenta a consola do editor e os testes.
class RingBufferSink : public IDiagSink
{
public:
    explicit RingBufferSink(usize capacity = 1024)
    {
        m_records.reserve(capacity);
        m_capacity = capacity;
    }
    void Write(const Record& rec) override;
    const char* Name() const override { return "RingBufferSink"; }

    /// CÓPIA sob mutex: o bloco 10 fez o hub receber Report() de OUTRAS
    /// threads (leitor do StdioCapture, callback da SDL) enquanto a UI
    /// itera o ring — devolver referência era data race (SEGFAULT
    /// intermitente no scene_script apanhado pelo ASan/MSVC). Range-for
    /// sobre o retorno continua a funcionar em todos os sítios.
    [[nodiscard]] std::vector<Record> Records() const
    {
        std::lock_guard<std::mutex> lk(m_mu);
        return m_records;
    }
    [[nodiscard]] usize Count(Severity minSeverity) const;
    void Clear()
    {
        std::lock_guard<std::mutex> lk(m_mu);
        m_records.clear();
    }

private:
    mutable std::mutex  m_mu;      // Write/Records/Clear/Count
    std::vector<Record> m_records;
    usize               m_capacity;
};

// ----------------------------------------------------------------- aggregator

/// Canal de diagnóstico: fila assíncrona opcional + despacho para sinks.
class Channel
{
public:
    explicit Channel(std::string name);

    VYGO_NON_COPYABLE(Channel);

    void AddSink(std::shared_ptr<IDiagSink> sink);
    usize SinkCount() const { return m_sinks.size(); }
    /// True se já existe um sink com este Name() (dedupe — CrashCapture
    /// regista os seus sinks por nome, nunca por ponteiro: o ponteiro de
    /// um hub destruído pode ser reciclado por um hub novo).
    [[nodiscard]] bool HasSink(const std::string& name) const
    {
        for (const auto& s : m_sinks)
            if (s != nullptr && s->Name() == name) return true;
        return false;
    }

    /// Emite um registo imediatamente (comporta-se síncrono no marco 1).
    void Emit(const Record& rec);

    [[nodiscard]] const std::string& Name() const { return m_name; }

private:
    std::string                   m_name;
    // Bloco 10: Report() chega da thread principal E de outras (leitor
    // do StdioCapture, callback da SDL) — o despacho é serializado
    mutable std::mutex            m_emitMu;
    std::vector<std::shared_ptr<IDiagSink>> m_sinks;
};

// ------------------------------------------------------------------ hub global

/// Hub de diagnóstico da engine: detém canais, contadores e histórico mínimo.
class DiagnosticsHub
{
public:
    /// Cria o hub com os sinks padrão (consola + ring buffer).
    static std::unique_ptr<DiagnosticsHub> CreateDefault(bool colorConsole = true);

    DiagnosticsHub() = default;
    VYGO_NON_COPYABLE(DiagnosticsHub);

    void AddChannel(std::unique_ptr<Channel> channel);
    [[nodiscard]] Channel* FindChannel(std::string_view name) const;

    /// Canal principal ("main").
    [[nodiscard]] Channel& Main();

    // ---- API de emissão direta (atalho para Main) ----
    void Report(Severity sev, DiagCode code, std::string message,
                SourceContext src = {}, std::string detail = "");

    // ---- estado global ----
    void SetMinSeverity(Severity s) { m_minSeverity = s; }
    [[nodiscard]] Severity MinSeverity() const { return m_minSeverity; }

    /// Contadores por severidade (desde a criação / último reset).
    struct Counters
    {
        u64 warnings = 0, errors = 0, criticals = 0;
    };
    [[nodiscard]] const Counters& GetCounters() const { return m_counters; }
    void ResetCounters() { m_counters = {}; }

    /// Acesso ao ring buffer (para o editor / testes).
    [[nodiscard]] const RingBufferSink* Ring() const { return m_ring.get(); }

    /// M7 FIX G: limpa o ring (botão Limpar do Terminal do editor).
    void ClearRing() { if (m_ring) m_ring->Clear(); }

    /// Tempo/frame atuais para carimbar registos (atualizado pelo runtime).
    void Stamp(f64 timestamp, u64 frame) { m_now = timestamp; m_frame = frame; }

    /// Resumo humano do estado (usado no arranque/encerramento).
    [[nodiscard]] std::string Summary() const;

private:
    std::vector<std::unique_ptr<Channel>> m_channels;
    std::shared_ptr<RingBufferSink>       m_ring;
    Counters  m_counters{};
    Severity  m_minSeverity = Severity::Trace;
    f64       m_now   = 0.0;
    u64       m_frame = 0;
};

// ------------------------------------------------------------- macros de uso

#define VYGO_SRC() ::vygo::vd::SourceContext{__FILE__, __LINE__, __func__}

} // namespace vygo::vd
