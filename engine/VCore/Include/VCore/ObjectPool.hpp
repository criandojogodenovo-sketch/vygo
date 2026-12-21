// VYGO Engine — VCore/ObjectPool.hpp
/// Pool genérico com slots indexados + geração, base dos IDs estáveis da VYGO.

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Macros.hpp"

#include <algorithm>
#include <cstring>
#include <new>
#include <utility>
#include <vector>

namespace vygo::vc
{

/// Resultado de operações sobre o pool.
enum class PoolResult : u8
{
    Ok,
    InvalidHandle,   // handle com geração errada (objeto reciclado)
    OutOfCapacity,
    NullPayload
};

/// Pool de objetos T com handles estáveis (index + generation).
/// T deve ser trivialmente copiável ou ter construtores normais — o pool
/// constrói/destrói corretamente via placement new / destroy explícito.
template <typename T>
class ObjectPool
{
public:
    explicit ObjectPool(u32 initialCapacity = 64)
    {
        m_slots.reserve(initialCapacity);
    }

    ~ObjectPool() { DestroyAllSlots(); }

    VYGO_NON_COPYABLE(ObjectPool);
    VYGO_MOVABLE(ObjectPool);

    /// Cria um objeto; devolve handle estável.
    template <typename... Args>
    ObjectId Emplace(Args&&... args)
    {
        u32 index = AcquireSlot();
        Slot& slot = m_slots[index];
        ::new (&slot.storage) T(std::forward<Args>(args)...);
        slot.alive = true;
        return ObjectId{ index, slot.generation };
    }

    /// Destrói o objeto referido pelo handle.
    PoolResult Destroy(ObjectId id)
    {
        if (!IsValid(id)) return PoolResult::InvalidHandle;
        Slot& slot = m_slots[id.index];
        slot.value().~T();
        slot.alive = false;
        m_freeList.push_back(id.index);
        --m_aliveCount;
        // geração incrementa no próximo acquire para invalidar handles antigos
        slot.generation += 1;
        if (slot.generation == 0) slot.generation = 1; // nunca reutilizar gen 0 (reservada ao inválido)
        return PoolResult::Ok;
    }

    [[nodiscard]] bool IsValid(ObjectId id) const noexcept
    {
        if (id.index >= m_slots.size()) return false;
        const Slot& s = m_slots[id.index];
        return s.alive && s.generation == id.generation;
    }

    /// Acesso direto; nullptr se inválido.
    T* Find(ObjectId id) noexcept
    {
        return const_cast<T*>(static_cast<const ObjectPool*>(this)->Find(id));
    }
    const T* Find(ObjectId id) const noexcept
    {
        if (!IsValid(id)) return nullptr;
        return &m_slots[id.index].value();
    }

    /// Acesso com validação de invariantes (debug).
    T& Get(ObjectId id)
    {
        T* p = Find(id);
        VYGO_ASSERT(p != nullptr, "Get() com handle inválido");
        return *p;
    }

    usize Size() const noexcept { return m_aliveCount; }
    bool  Empty() const noexcept { return m_aliveCount == 0; }

    /// Iteração sobre todos os vivos (ordem de índice).
    template <typename Fn>
    void ForEach(Fn&& fn)
    {
        for (u32 i = 0; i < m_slots.size(); ++i)
        {
            Slot& s = m_slots[i];
            if (s.alive) fn(ObjectId{i, s.generation}, s.value());
        }
    }

    /// Lista de handles válidos atuais (útil para testes e ferramentas).
    std::vector<ObjectId> CollectIds() const
    {
        std::vector<ObjectId> ids;
        ids.reserve(m_aliveCount);
        for (u32 i = 0; i < m_slots.size(); ++i)
            if (m_slots[i].alive) ids.push_back(ObjectId{i, m_slots[i].generation});
        return ids;
    }

    // Nome evita "DestroyAll": colide com #define DestroyAll do X11/X.h
    void DestroyAllSlots()
    {
        for (auto& slot : m_slots)
        {
            if (slot.alive)
            {
                slot.value().~T();
                slot.alive = false;
            }
        }
        m_freeList.clear();
        m_aliveCount = 0;
    }

private:
    struct Slot
    {
        alignas(T) std::byte storage[sizeof(T)]{};
        u32 generation = 1;
        bool alive = false;

        T&       value()       { return *std::launder(reinterpret_cast<T*>(storage)); }
        const T& value() const { return *std::launder(reinterpret_cast<const T*>(storage)); }
    };

    u32 AcquireSlot()
    {
        if (!m_freeList.empty())
        {
            u32 index = m_freeList.back();
            m_freeList.pop_back();
            m_aliveCount++;
            return index;
        }
        m_slots.emplace_back();
        m_slots.back().generation = 1;
        m_aliveCount++;
        return static_cast<u32>(m_slots.size() - 1);
    }

    std::vector<Slot> m_slots;
    std::vector<u32>  m_freeList;
    usize             m_aliveCount = 0;
};

} // namespace vygo::vc
