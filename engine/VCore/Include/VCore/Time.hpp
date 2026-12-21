// VYGO Engine — VCore/Time.hpp
// Relógio da engine com fonte de tempo substituível (testes determinísticos).

#pragma once

#include "VCore/Fundamental.hpp"

#include <memory>

namespace vygo::vc
{

/// Relógio da engine: produz FrameTime consistente por frame.
class Clock
{
public:
    explicit Clock(f32 maxDelta = 0.1f); // 100 ms de delta máximo por omissão

    /// Avança com o tempo real; chamar uma vez por frame.
    void Tick();
    /// Avança com delta fixo (testes / simulação determinística).
    void TickManual(f32 delta);

    void                Reset();
    [[nodiscard]] const FrameTime& Frame() const noexcept { return m_frame; }
    [[nodiscard]] TimePoint        Elapsed() const noexcept { return m_frame.absolute; }

    void SetTimeSource(std::unique_ptr<ITimeSource> src)
    {
        m_source    = std::move(src);
        m_startTime = m_source->Now();
        m_lastTime  = m_startTime;
    }

private:
    std::unique_ptr<ITimeSource> m_source;
    FrameTime   m_frame{};
    TimePoint   m_startTime = 0.0;
    TimePoint   m_lastTime  = 0.0;
    f32         m_maxDelta  = 0.1f;
};

} // namespace vygo::vc
