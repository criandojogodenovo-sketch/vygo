// VYGO Engine — VCore/Time.cpp
// Implementação do relógio monotónico da engine.

#include "VCore/Time.hpp"

#include <chrono>

namespace vygo::vc
{

namespace
{
struct ChronoClock : ITimeSource
{
    [[nodiscard]] TimePoint Now() const override
    {
        auto t = std::chrono::steady_clock::now().time_since_epoch();
        return static_cast<TimePoint>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t).count()) / 1e9;
    }
};
} // namespace

Clock::Clock(f32 maxDelta)
    : m_source(std::make_unique<ChronoClock>()), m_maxDelta(maxDelta)
{
    m_startTime  = m_source->Now();
    m_lastTime   = m_startTime;
}

void Clock::Tick()
{
    const TimePoint now   = m_source->Now();
    const f64       raw   = now - m_lastTime;
    m_lastTime            = now;
    m_frame.frame        += 1;
    m_frame.rawDelta      = static_cast<f32>(raw);
    m_frame.delta         = (raw > m_maxDelta) ? m_maxDelta : static_cast<f32>(raw);
    m_frame.absolute      = now - m_startTime;
}

void Clock::TickManual(f32 delta)
{
    m_lastTime           += delta;
    m_frame.frame        += 1;
    m_frame.rawDelta      = delta;
    m_frame.delta         = (delta > m_maxDelta) ? m_maxDelta : delta;
    m_frame.absolute     += delta;
}

void Clock::Reset()
{
    m_startTime = m_source->Now();
    m_lastTime  = m_startTime;
    m_frame     = FrameTime{};
}

} // namespace vygo::vc
