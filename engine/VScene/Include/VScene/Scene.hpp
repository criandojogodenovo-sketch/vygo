// VYGO Engine — VScene/Scene.hpp
// Gestão de cenas: criação/remoção de objetos, hierarquia, câmara ativa,
// persistência de IDs estáveis entre frames.

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Macros.hpp"
#include "VCore/ObjectPool.hpp"
#include "VObjects/Object.hpp"

#include <string>
#include <unordered_map>
#include <vector>

namespace vygo::vs
{

/// Resultado de operações da cena.
enum class SceneResult : u8
{
    Ok,
    NotFound,       // objeto não existe (ID inválido ou reciclado)
    InvalidName,    // nome vazio ou duplicado indevido
    InvalidArgument,
    CycleDetected   // reparenting criaria ciclo
};

/// Uma cena VYGO: conjunto de VObjects com hierarquia.
class SceneManager
{
public:
    explicit SceneManager(std::string name = "Scene") : m_name(std::move(name)) {}

    VYGO_NON_COPYABLE(SceneManager);

    // ------------------------------------------------------------- objetos

    /// Cria objeto raiz (sem pai). Nome único recomendado (não obrigatório).
    [[nodiscard]] vc::ObjectId CreateObject(const std::string& name = "VObject");

    /// Cria objeto filho de parent.
    [[nodiscard]] vc::ObjectId CreateChild(vc::ObjectId parent, const std::string& name = "VObject");

    /// Remove objeto e TODA a sua descendência.
    SceneResult DestroyObject(vc::ObjectId id);

    /// Remove todos os objetos (cena vazia).
    void Clear();

    /// Procura por handle estável.
    [[nodiscard]] vo::VObject* Find(vc::ObjectId id);
    [[nodiscard]] const vo::VObject* Find(vc::ObjectId id) const;

    /// Procura por nome (primeiro encontrado; nullptr se não existir).
    [[nodiscard]] vo::VObject* FindByName(std::string_view name);

    /// Muda o pai de um objeto. Reparenting para descendente => CycleDetected.
    SceneResult SetParent(vc::ObjectId child, vc::ObjectId newParent);

    /// Lista de objetos raiz.
    [[nodiscard]] const std::vector<vo::VObject*>& Roots() const { return m_roots; }

    [[nodiscard]] usize ObjectCount() const { return m_objects.Size(); }
    [[nodiscard]] const std::string& Name() const { return m_name; }
    void SetName(const std::string& n) { m_name = n; }

    // -------------------------------------------------------------- câmara

    /// Define a câmara ativa (objeto com VCamera). Uma só por cena.
    SceneResult SetActiveCamera(vc::ObjectId objectWithCamera);
    [[nodiscard]] vc::ObjectId ActiveCamera() const { return m_activeCamera; }

    // ------------------------------------------------------------ utilidades

    /// Percorre a hierarquia em profundidade (pré-ordem).
    template <typename Fn>
    void ForEach(Fn&& fn)
    {
        for (vo::VObject* root : m_roots) Walk(root, fn);
    }

    /// Coleta todos os IDs vivos (testes/editor).
    [[nodiscard]] std::vector<vc::ObjectId> CollectIds() const { return m_objects.CollectIds(); }

private:
    template <typename Fn>
    void Walk(vo::VObject* obj, Fn& fn)
    {
        fn(obj);
        for (vo::VObject* c : obj->Children()) Walk(c, fn);
    }

    /// Descendentes de obj (para destruição em lote).
    void CollectSubtree(vo::VObject* obj, std::vector<vo::VObject*>& out);

    bool IsDescendantOf(vo::VObject* obj, vo::VObject* maybeAncestor) const;

    std::string m_name;
    vc::ObjectPool<vo::VObject> m_objects{256};
    std::vector<vo::VObject*>   m_roots;
    vc::ObjectId                m_activeCamera{vc::kInvalidObjectId};
};

} // namespace vygo::vs
