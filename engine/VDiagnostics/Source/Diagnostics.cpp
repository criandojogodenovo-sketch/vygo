// VYGO Engine — VDiagnostics/Diagnostics.cpp

#include "VDiagnostics/Diagnostics.hpp"
#include "VDiagnostics/StdioCapture.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>

namespace vygo::vd
{

// ---------------------------------------------------------------- strings

const char* ToString(Severity s) noexcept
{
    switch (s)
    {
        case Severity::Trace:    return "TRACE";
        case Severity::Info:     return "INFO ";
        case Severity::Warning:  return "WARN ";
        case Severity::Error:    return "ERROR";
        case Severity::Critical: return "CRIT ";
    }
    return "?????";
}

const char* ToString(Module m) noexcept
{
    switch (m)
    {
        case Module::Core:        return "VCO";
        case Module::Platform:    return "VPL";
        case Module::Renderer:    return "VRE";
        case Module::Scene:       return "VSC";
        case Module::Objects:     return "VOB";
        case Module::Script:      return "VSR";
        case Module::Audio:       return "VAU";
        case Module::Assets:      return "VAS";
        case Module::Animation:   return "VAN";
        case Module::Environment: return "VEN";
        case Module::UI:          return "VUI";
        case Module::Editor:      return "VED";
        case Module::Runtime:     return "VRT";
        case Module::Diagnostics: return "VDI";
        case Module::Game:        return "VGM";
        case Module::Physics:     return "VPH";
    }
    return "V??";
}

std::string DiagCode::ToString() const
{
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%s-%03u", vygo::vd::ToString(module), number);
    return buf;
}

// ------------------------------------------------------------------- sinks

void ConsoleSink::Write(const Record& rec)
{
    // bloco 10: durante o report de uma linha CAPTURADA não se escreve
    // na consola — stdout/stderr estão no pipe de captura e o eco
    // realimentava o leitor (loop infinito). O tee no StdioCapture já
    // re-emite a linha original no destino real.
    if (StdioCapture::SuppressingConsole()) return;
    FILE* out = (rec.severity >= Severity::Error) ? stderr : stdout;
    if (m_useColor)
    {
        const char* color =
            rec.severity == Severity::Trace    ? "\x1b[90m" :
            rec.severity == Severity::Info     ? "\x1b[0m"  :
            rec.severity == Severity::Warning  ? "\x1b[33m" :
            rec.severity == Severity::Error    ? "\x1b[31m" :
                                                 "\x1b[1;31m";
        std::fprintf(out, "%s[%s][%s]%s ", color, ToString(rec.severity),
                     rec.code.ToString().c_str(), "\x1b[0m");
    }
    else
    {
        std::fprintf(out, "[%s][%s] ", ToString(rec.severity), rec.code.ToString().c_str());
    }

    if (rec.source.IsValid())
        std::fprintf(out, "%s:%d: ", rec.source.file, rec.source.line);

    std::fprintf(out, "%s", rec.message.c_str());
    if (!rec.detail.empty())
        std::fprintf(out, " | %s", rec.detail.c_str());
    std::fprintf(out, "\n");
}

void RingBufferSink::Write(const Record& rec)
{
    std::lock_guard<std::mutex> lk(m_mu); // várias threads (bloco 10)
    if (m_records.size() >= m_capacity)
        m_records.erase(m_records.begin()); // ring simples; capacidade pequena
    m_records.push_back(rec);
}

usize RingBufferSink::Count(Severity minSeverity) const
{
    std::lock_guard<std::mutex> lk(m_mu);
    usize n = 0;
    for (const auto& r : m_records)
        if (static_cast<u8>(r.severity) >= static_cast<u8>(minSeverity)) ++n;
    return n;
}

// ----------------------------------------------------------------- channel

Channel::Channel(std::string name) : m_name(std::move(name)) {}

void Channel::AddSink(std::shared_ptr<IDiagSink> sink)
{
    if (sink) m_sinks.push_back(std::move(sink));
}

void Channel::Emit(const Record& rec)
{
    // bloco 10: Report() chega da thread principal E de outras (leitor
    // do StdioCapture, callback da SDL) — despacho serializado
    std::lock_guard<std::mutex> lk(m_emitMu);
    for (auto& s : m_sinks) s->Write(rec);
}

// --------------------------------------------------------------------- hub

std::unique_ptr<DiagnosticsHub> DiagnosticsHub::CreateDefault(bool colorConsole)
{
    auto hub  = std::make_unique<DiagnosticsHub>();
    auto main = std::make_unique<Channel>("main");

    main->AddSink(std::make_shared<ConsoleSink>(colorConsole));

    auto ring = std::make_shared<RingBufferSink>(2048);
    hub->m_ring = ring;
    main->AddSink(ring);

    hub->AddChannel(std::move(main));
    return hub;
}

void DiagnosticsHub::AddChannel(std::unique_ptr<Channel> channel)
{
    m_channels.push_back(std::move(channel));
}

Channel* DiagnosticsHub::FindChannel(std::string_view name) const
{
    for (auto& c : m_channels)
        if (c->Name() == name) return c.get();
    return nullptr;
}

Channel& DiagnosticsHub::Main()
{
    VYGO_ASSERT(FindChannel("main") != nullptr, "hub sem canal main");
    return *FindChannel("main");
}

void DiagnosticsHub::Report(Severity sev, DiagCode code, std::string message,
                            SourceContext src, std::string detail)
{
    if (static_cast<u8>(sev) < static_cast<u8>(m_minSeverity)) return;

    if (sev == Severity::Warning)  ++m_counters.warnings;
    if (sev == Severity::Error)    ++m_counters.errors;
    if (sev == Severity::Critical) ++m_counters.criticals;

    Record rec;
    rec.severity = sev;
    rec.code     = code;
    rec.message  = std::move(message);
    rec.source   = src;
    rec.detail   = std::move(detail);
    rec.timestamp = m_now;
    rec.frame     = m_frame;
    Main().Emit(rec);
}

std::string DiagnosticsHub::Summary() const
{
    char buf[128];
    std::snprintf(buf, sizeof(buf),
                  "diagnostico: %llu avisos, %llu erros, %llu criticos",
                  static_cast<unsigned long long>(m_counters.warnings),
                  static_cast<unsigned long long>(m_counters.errors),
                  static_cast<unsigned long long>(m_counters.criticals));
    return buf;
}

} // namespace vygo::vd
