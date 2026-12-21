// VYGO Engine — VCore/EventBus.cpp
// Barramento de eventos single-thread com tokens de cancelamento.

#include "VCore/EventBus.hpp"

namespace vygo::vc
{

u32 EventBus::Subscribe(EventType type, EventCallback cb, void* userData)
{
    if (cb == nullptr) return 0;
    m_subscriptions.push_back(Entry{Subscription{type, cb, userData}, m_nextToken});
    return m_nextToken++;
}

bool EventBus::Unsubscribe(u32 token)
{
    for (usize i = 0; i < m_subscriptions.size(); ++i)
    {
        if (m_subscriptions[i].token == token)
        {
            m_subscriptions.erase(m_subscriptions.begin() + static_cast<isize>(i));
            return true;
        }
    }
    return false;
}

void EventBus::Publish(const Event& ev)
{
    // percorre por índice: callbacks podem subscrever/cancelar durante publish
    for (usize i = 0; i < m_subscriptions.size(); ++i)
    {
        const Entry& e = m_subscriptions[i];
        if (e.type == ev.type) e.callback(ev, e.userData);
    }
}

usize EventBus::SubscriberCount(EventType type) const
{
    usize n = 0;
    for (const auto& e : m_subscriptions)
        if (e.type == type) ++n;
    return n;
}

} // namespace vygo::vc
