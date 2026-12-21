// VYGO Engine — VScene/Scene.cpp

#include "VScene/Scene.hpp"

#include <algorithm>

namespace vygo::vs
{

vc::ObjectId SceneManager::CreateObject(const std::string& name)
{
    vc::ObjectId id = m_objects.Emplace(name);
    vo::VObject* obj = m_objects.Find(id);
    obj->Internal_SetId(id);
    obj->Internal_BindTransform(obj->GetTransform());
    m_roots.push_back(obj);
    return id;
}

vc::ObjectId SceneManager::CreateChild(vc::ObjectId parent, const std::string& name)
{
    vo::VObject* p = Find(parent);
    if (p == nullptr) return vc::kInvalidObjectId;

    vc::ObjectId id = m_objects.Emplace(name);
    vo::VObject* obj = m_objects.Find(id);
    obj->Internal_SetId(id);
    obj->Internal_BindTransform(obj->GetTransform());
    obj->Internal_SetParent(p);
    p->Internal_AddChild(obj);
    return id;
}

void SceneManager::CollectSubtree(vo::VObject* obj, std::vector<vo::VObject*>& out)
{
    out.push_back(obj);
    for (vo::VObject* c : obj->Children()) CollectSubtree(c, out);
}

SceneResult SceneManager::DestroyObject(vc::ObjectId id)
{
    vo::VObject* obj = Find(id);
    if (obj == nullptr) return SceneResult::NotFound;

    // desligar da hierarquia
    if (vo::VObject* parent = obj->Parent()) parent->Internal_RemoveChild(obj);
    else
    {
        auto it = std::find(m_roots.begin(), m_roots.end(), obj);
        if (it != m_roots.end()) m_roots.erase(it);
    }

    // câmara ativa destruída => limpar referência
    if (obj->Id() == m_activeCamera) m_activeCamera = vc::kInvalidObjectId;

    // destruir subárvore em pós-ordem (filhos primeiro)
    std::vector<vo::VObject*> subtree;
    CollectSubtree(obj, subtree);
    for (auto it = subtree.rbegin(); it != subtree.rend(); ++it)
        m_objects.Destroy((*it)->Id());

    return SceneResult::Ok;
}

void SceneManager::Clear()
{
    m_activeCamera = vc::kInvalidObjectId;
    for (vo::VObject* root : m_roots)
    {
        std::vector<vo::VObject*> subtree;
        CollectSubtree(root, subtree);
        for (auto it = subtree.rbegin(); it != subtree.rend(); ++it)
            m_objects.Destroy((*it)->Id());
    }
    m_roots.clear();
}

vo::VObject* SceneManager::Find(vc::ObjectId id)
{
    return const_cast<vo::VObject*>(static_cast<const SceneManager*>(this)->Find(id));
}

const vo::VObject* SceneManager::Find(vc::ObjectId id) const
{
    return m_objects.Find(id);
}

vo::VObject* SceneManager::FindByName(std::string_view name)
{
    vo::VObject* found = nullptr;
    ForEach([&](vo::VObject* o) {
        if (found == nullptr && o->Name() == name) found = o;
    });
    return found;
}

bool SceneManager::IsDescendantOf(vo::VObject* obj, vo::VObject* maybeAncestor) const
{
    for (vo::VObject* c : maybeAncestor->Children())
    {
        if (c == obj || IsDescendantOf(obj, c)) return true;
    }
    return false;
}

SceneResult SceneManager::SetParent(vc::ObjectId child, vc::ObjectId newParent)
{
    vo::VObject* c = Find(child);
    if (c == nullptr) return SceneResult::NotFound;

    // newParent inválido => tornar raiz (usado pelo editor: drag para fora)
    if (newParent == vc::kInvalidObjectId)
    {
        if (vo::VObject* old = c->Parent())
        {
            old->Internal_RemoveChild(c);
            c->Internal_SetParent(nullptr);
            m_roots.push_back(c);
        }
        return SceneResult::Ok;
    }

    vo::VObject* p = Find(newParent);
    if (p == nullptr) return SceneResult::NotFound;
    if (c == p) return SceneResult::CycleDetected;
    if (IsDescendantOf(p, c)) return SceneResult::CycleDetected;

    // desligar do pai atual
    if (vo::VObject* old = c->Parent()) old->Internal_RemoveChild(c);
    else
    {
        auto it = std::find(m_roots.begin(), m_roots.end(), c);
        if (it != m_roots.end()) m_roots.erase(it);
    }

    c->Internal_SetParent(p);
    p->Internal_AddChild(c);
    return SceneResult::Ok;
}

SceneResult SceneManager::SetActiveCamera(vc::ObjectId objectWithCamera)
{
    vo::VObject* obj = Find(objectWithCamera);
    if (obj == nullptr) return SceneResult::NotFound;
    if (obj->FindComponent<vo::VCamera>() == nullptr) return SceneResult::InvalidArgument;

    // desativar câmaras anteriores
    ForEach([](vo::VObject* o) {
        if (auto* cam = o->FindComponent<vo::VCamera>()) cam->isActive = false;
    });

    obj->GetComponent<vo::VCamera>()->isActive = true;
    m_activeCamera = objectWithCamera;
    return SceneResult::Ok;
}

} // namespace vygo::vs
