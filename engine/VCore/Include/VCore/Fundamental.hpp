// VYGO Engine — VCore/Fundamental.hpp
// Tipos fundamentais, literais e utilitários base partilhados por todos os módulos.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vygo
{

// ---------------------------------------------------------------- tipos base
// Aliases no namespace raiz `vygo` para uso não-qualificado em todos os
// sub-namespaces (vc, vd, vr, vs, vo, vscript, vrt).

using i8  = std::int8_t;
using i16 = std::int16_t;
using i32 = std::int32_t;
using i64 = std::int64_t;

using u8  = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

using f32 = float;
using f64 = double;

using usize = std::size_t;
using isize = std::ptrdiff_t;

} // namespace vygo

namespace vygo::vc
{

// ------------------------------------------------------------- identificadores

/// Handle genérico estável: índice + geração.
/// O índice dá acesso rápido; a geração invalida referências a objetos reciclados.
struct alignas(8) ObjectId
{
    u32 index     = 0;
    u32 generation = 0;

    constexpr ObjectId() = default;
    constexpr ObjectId(u32 idx, u32 gen) : index(idx), generation(gen) {}

    [[nodiscard]] constexpr bool IsValid() const noexcept { return generation != 0; }
    [[nodiscard]] constexpr u64  Packed()  const noexcept
    {
        return (static_cast<u64>(generation) << 32) | static_cast<u64>(index);
    }

    constexpr auto operator<=>(const ObjectId&) const = default;
};

/// Handle inválido canónico.
inline constexpr ObjectId kInvalidObjectId{0xFFFF'FFFFu, 0u};

static_assert(sizeof(ObjectId) == 8, "ObjectId deve caber num slot atómico de 8 bytes");

// --------------------------------------------------------------------- tempo

/// Ponto no tempo em segundos (double para precisão longa).
using TimePoint = f64;

/// Relógio monotónico da engine — única fonte de tempo da VYGO.
class ITimeSource
{
public:
    virtual ~ITimeSource() = default;
    [[nodiscard]] virtual TimePoint Now() const = 0;
};

/// Tempo por frame, calculado uma vez no início do ciclo.
struct FrameTime
{
    TimePoint absolute   = 0.0;   // tempo total desde o arranque
    f32        delta     = 0.0f;  // delta do frame, limitado (evita saltos gigantes)
    f32        rawDelta  = 0.0f;  // delta sem limitar (diagnóstico)
    u64        frame     = 0;     // número do frame desde o arranque
};

// ------------------------------------------------------------------- eventos

/// Tipo de evento de domínio da engine.
enum class EventType : u8
{
    None = 0,
    EngineStarted,
    EngineShutdown,
    ScriptErrored,
    SceneLoaded,
    SceneUnloaded,
    ObjectCreated,
    ObjectDestroyed,
    ComponentAdded,
    ComponentRemoved,
    QuitRequested,
    User = 64 // extensão por parte do jogo
};

/// Evento genérico com carga útil tipada por campo.
struct Event
{
    EventType type = EventType::None;
    ObjectId   sender{ kInvalidObjectId };
    u64        payload = 0; // valor bruto; interpretação depende do tipo
};

/// Assinatura de observador de eventos.
using EventCallback = void (*)(const Event&, void* userData);

/// Barramento de eventos em fio único (game thread), com assinaturas estáticas.
/// Suporta cancelamento por token; tokens são estáveis entre reconstruções.
class EventBus
{
public:
    struct Subscription
    {
        EventType    type{};
        EventCallback callback = nullptr;
        void*        userData  = nullptr;
    };

    /// Subscreve; devolve token > 0 em caso de sucesso.
    u32 Subscribe(EventType type, EventCallback cb, void* userData = nullptr);
    /// Cancela subscrição; devolve true se existia.
    bool Unsubscribe(u32 token);
    /// Publica imediatamente (síncrono) a todos os assinantes do tipo.
    void Publish(const Event& ev);

    usize SubscriberCount(EventType type) const;
    void  Clear() { m_subscriptions.clear(); }

private:
    struct Entry : Subscription
    {
        u32 token = 0;
    };
    std::vector<Entry> m_subscriptions;
    u32                m_nextToken = 1;
};

// ------------------------------------------------------------------ memória

/// Alocações contadas por módulo — suporte a orçamentos e diagnóstico de fugas.
struct MemoryCategory
{
    enum Value : u8
    {
        Unknown = 0,
        Core,
        Scene,
        Renderer,
        Script,
        Assets,
        Platform
    };

    Value value = Unknown;
    constexpr MemoryCategory() = default;
    constexpr MemoryCategory(Value v) : value(v) {}
};

} // namespace vygo::vc

// ------------------------------------------------------------- literais utili

// (definidos inline para uso opcional nos testes)
namespace vygo::vc::literals
{
constexpr u64 operator""_KB(long double v) { return static_cast<u64>(v * 1024.0); }
constexpr u64 operator""_MB(long double v) { return static_cast<u64>(v * 1024.0 * 1024.0); }
}
