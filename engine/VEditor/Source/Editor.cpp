// VYGO Engine — VEditor/Source/Editor.cpp

#include "VEditor/Editor.hpp"

#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"

#include <algorithm>

namespace vygo::ved
{

using namespace vygo::vc::math;
using vygo::vo::VObject;

namespace
{
/// AABB aproximado para picking (centro do objeto, meio-lado fixo).
constexpr f32 kPickHalfExtent = 0.5f;
}

// ------------------------------------------------------------- utilidades

std::string Editor::UniqueName(const std::string& base) const
{
    if (m_scene == nullptr) return base;
    if (m_scene->FindByName(base) == nullptr) return base;
    for (int i = 1; i < 1000; ++i)
    {
        const std::string candidate = base + " " + std::to_string(i);
        if (m_scene->FindByName(candidate) == nullptr) return candidate;
    }
    return base + "_x";
}

GizmoStyle Editor::TouchStyle(bool touch)
{
    GizmoStyle s;
    if (touch) s.touchScale = 1.8f; // os restantes valores multiplicam-se
    return s;
}

// ---------------------------------------------------------------- seleção

VObject* Editor::Select(vc::ObjectId id)
{
    if (m_scene == nullptr) return nullptr;
    VObject* obj = m_scene->Find(id);
    m_state.selected = (obj != nullptr) ? id : vc::kInvalidObjectId;
    if (obj == nullptr) m_state.selected = vc::kInvalidObjectId;
    return obj;
}

void Editor::ClearSelection()
{
    m_state.selected = vc::kInvalidObjectId;
}

VObject* Editor::Selected() const
{
    if (m_scene == nullptr) return nullptr;
    return m_scene->Find(m_state.selected);
}

vc::ObjectId Editor::PickObject(const Ray& ray) const
{
    if (m_scene == nullptr) return vc::kInvalidObjectId;

    vc::ObjectId best = vc::kInvalidObjectId;
    f32 bestT = std::numeric_limits<f32>::max();

    m_scene->ForEach([&](VObject* obj)
    {
        // só objetos visíveis no viewport (com mesh renderer ativo)
        auto* mr = obj->FindComponent<vygo::vo::VMeshRenderer>();
        if (mr == nullptr || !mr->Enabled() || !mr->IsRenderable()) return;

        // AABB do objeto (posição mundial, half-extent escalado)
        const Vec4 c4 = obj->WorldMatrix() * Vec4(0, 0, 0, 1);
        const Vec3 center{c4.x, c4.y, c4.z};
        const Vec3 half{kPickHalfExtent, kPickHalfExtent, kPickHalfExtent};

        // slab test raio vs AABB
        f32 tmin = 0.0f, tmax = std::numeric_limits<f32>::max();
        bool hit = true;
        const f32 o[3] = {ray.origin.x, ray.origin.y, ray.origin.z};
        const f32 d[3] = {ray.dir.x, ray.dir.y, ray.dir.z};
        const f32 c[3] = {center.x, center.y, center.z};
        const f32 h[3] = {half.x, half.y, half.z};
        for (int i = 0; i < 3; ++i)
        {
            if (std::abs(d[i]) < 1e-8f)
            {
                if (std::abs(o[i] - c[i]) > h[i]) { hit = false; break; }
            }
            else
            {
                f32 t1 = (c[i] - h[i] - o[i]) / d[i];
                f32 t2 = (c[i] + h[i] - o[i]) / d[i];
                if (t1 > t2) std::swap(t1, t2);
                tmin = std::max(tmin, t1);
                tmax = std::min(tmax, t2);
                if (tmin > tmax) { hit = false; break; }
            }
        }
        if (hit && tmin < bestT && tmax > 0.0f)
        {
            bestT = std::max(tmin, 0.0f);
            best = obj->Id();
        }
    });
    return best;
}

// ---------------------------------------------------------- operações cena

vc::ObjectId Editor::CreateObject(const std::string& name, bool withMesh)
{
    if (m_scene == nullptr) return vc::kInvalidObjectId;
    const vc::ObjectId id = m_scene->CreateObject(UniqueName(name));
    if (VObject* obj = m_scene->Find(id))
    {
        obj->GetTransform(); // garante transform
        if (withMesh)
            obj->AddComponent<vygo::vo::VMeshRenderer>()->meshName = "cube";
    }
    Select(id);
    return id;
}

vc::ObjectId Editor::CreateChild(const std::string& name)
{
    if (m_scene == nullptr) return vc::kInvalidObjectId;
    VObject* sel = Selected();
    if (sel == nullptr) return CreateObject(name);
    const vc::ObjectId id = m_scene->CreateChild(sel->Id(), UniqueName(name));
    if (VObject* obj = m_scene->Find(id))
    {
        obj->GetTransform();
        obj->AddComponent<vygo::vo::VMeshRenderer>()->meshName = "cube";
    }
    Select(id);
    return id;
}

void Editor::DuplicateSubtree(VObject* src, vc::ObjectId newParentId,
                              vs::SceneManager* scene, std::string_view suffix)
{
    // cria cópia de src sob newParentId, depois recursa filhos
    const vc::ObjectId copyId = (newParentId == vc::kInvalidObjectId)
        ? scene->CreateObject(std::string(src->Name()) + std::string(suffix))
        : scene->CreateChild(newParentId, std::string(src->Name()) + std::string(suffix));

    if (VObject* copy = scene->Find(copyId))
    {
        // componentes
        if (auto* t = src->FindComponent<vygo::vo::VTransform>())
        {
            auto* ct = copy->GetTransform();
            ct->position = t->position;
            ct->rotation = t->rotation;
            ct->scale = t->scale;
        }
        if (auto* mr = src->FindComponent<vygo::vo::VMeshRenderer>())
        {
            auto* cmr = copy->AddComponent<vygo::vo::VMeshRenderer>();
            cmr->meshName = mr->meshName;
            cmr->materialName = mr->materialName;
            cmr->SetEnabled(mr->Enabled());
        }
        if (auto* cam = src->FindComponent<vygo::vo::VCamera>())
        {
            auto* ccam = copy->AddComponent<vygo::vo::VCamera>();
            ccam->fovYDegrees = cam->fovYDegrees;
            ccam->nearPlane = cam->nearPlane;
            ccam->farPlane = cam->farPlane;
        }
        // filhos (recursão)
        for (VObject* child : src->Children())
            DuplicateSubtree(child, copyId, scene, suffix);
    }
}

vc::ObjectId Editor::DuplicateSelected()
{
    if (m_scene == nullptr) return vc::kInvalidObjectId;
    VObject* sel = Selected();
    if (sel == nullptr) return vc::kInvalidObjectId;

    const vc::ObjectId parentId = (sel->Parent() != nullptr)
        ? sel->Parent()->Id() : vc::kInvalidObjectId;

    DuplicateSubtree(sel, parentId, m_scene, " (copy)");

    // selecionar a cópia raiz (irmão mais recente do pai)
    if (parentId == vc::kInvalidObjectId)
    {
        // último raiz criado
        const auto& roots = m_scene->Roots();
        if (!roots.empty()) Select(roots.back()->Id());
    }
    else if (VObject* parent = m_scene->Find(parentId))
    {
        if (!parent->Children().empty())
            Select(parent->Children().back()->Id());
    }
    return m_state.selected;
}

EditorResult Editor::DeleteSelected()
{
    if (m_scene == nullptr) return EditorResult::InvalidArgument;
    const vc::ObjectId id = m_state.selected;
    if (id == vc::kInvalidObjectId) return EditorResult::NothingSelected;
    if (m_scene->Find(id) == nullptr) return EditorResult::NotFound;

    const vs::SceneResult r = m_scene->DestroyObject(id);
    ClearSelection();
    return (r == vs::SceneResult::Ok) ? EditorResult::Ok
                                      : EditorResult::InvalidArgument;
}

EditorResult Editor::RenameSelected(const std::string& newName)
{
    VObject* sel = Selected();
    if (sel == nullptr) return EditorResult::NothingSelected;
    if (newName.empty()) return EditorResult::InvalidName;
    sel->SetName(newName);
    return EditorResult::Ok;
}

EditorResult Editor::ReparentSelected(vc::ObjectId newParent)
{
    if (m_scene == nullptr) return EditorResult::InvalidArgument;
    const vc::ObjectId id = m_state.selected;
    if (id == vc::kInvalidObjectId) return EditorResult::NothingSelected;

    const vs::SceneResult r = (newParent == vc::kInvalidObjectId)
        ? m_scene->SetParent(id, vc::kInvalidObjectId) // não usado: ver abaixo
        : m_scene->SetParent(id, newParent);

    // SetParent com kInvalidObjectId não é "para raiz" na API atual;
    // se recebemos inválido, tentamos tornar raiz via CreateObject+move?
    // Não: a cena só suporta SetParent para objetos existentes. Raiz =>
    // apenas recusamos com clareza (a UI não oferece essa opção).
    if (r == vs::SceneResult::CycleDetected) return EditorResult::CycleDetected;
    if (r == vs::SceneResult::NotFound) return EditorResult::NotFound;
    return EditorResult::Ok;
}

// ---------------------------------------------------------------- gizmos

void Editor::UpdateGizmoHover(const Ray& cursorRay)
{
    m_state.gizmoHoverAxis = -1;
    VObject* sel = Selected();
    if (sel == nullptr || m_state.tool == Tool::Select) return;

    const GizmoPick p = m_gizmo.Pick(m_state.tool, cursorRay,
                                     sel->WorldMatrix(), m_state.touchMode);
    m_state.gizmoHoverAxis = p.hovered ? p.axis : -1;
}

bool Editor::BeginGizmoDrag(const Ray& cursorRay)
{
    VObject* sel = Selected();
    if (sel == nullptr) return false;

    const GizmoPick p = m_gizmo.Pick(m_state.tool, cursorRay,
                                     sel->WorldMatrix(), m_state.touchMode);
    if (!p.hovered) return false;

    auto* t = sel->GetTransform();
    m_dragStart = {sel->Id(), t->position, t->rotation, t->scale};
    m_gizmo.BeginDrag(m_state.tool, p.axis, cursorRay,
                      t->position, t->rotation, t->scale, m_state.space);
    m_state.gizmoDragging = true;
    return true;
}

void Editor::UpdateGizmoDrag(const Ray& cursorRay)
{
    if (!m_state.gizmoDragging) return;
    VObject* sel = Selected();
    if (sel == nullptr) { EndGizmoDrag(); return; }

    Vec3 pos, scale;
    Quat rot;
    if (m_gizmo.Drag(cursorRay, &pos, &rot, &scale))
    {
        auto* t = sel->GetTransform();
        t->position = pos;
        t->rotation = rot;
        t->scale = scale;
    }
}

void Editor::EndGizmoDrag()
{
    if (!m_state.gizmoDragging) return;
    m_gizmo.EndDrag();
    m_state.gizmoDragging = false;

    // grava undo se a transformação mudou
    VObject* sel = Selected();
    if (sel != nullptr)
    {
        auto* t = sel->GetTransform();
        const bool changed = t->position != m_dragStart.position ||
                             t->scale != m_dragStart.scale ||
                             t->rotation != m_dragStart.rotation;
        if (changed) PushUndo(m_dragStart);
    }
}

std::vector<Gizmo::Line> Editor::BuildGizmoLines(const Vec3& camPos) const
{
    VObject* sel = Selected();
    if (sel == nullptr || m_state.tool == Tool::Select) return {};
    return m_gizmo.BuildLines(m_state.tool, sel->WorldMatrix(),
                              m_state.gizmoHoverAxis, m_state.space, camPos);
}

// ------------------------------------------------------------------- undo

void Editor::PushUndo(const UndoEntry& e)
{
    m_undo.push_back(e);
    if (m_undo.size() > 256) m_undo.erase(m_undo.begin());
    m_redo.clear();
}

vc::ObjectId Editor::Undo()
{
    if (m_undo.empty() || m_scene == nullptr) return vc::kInvalidObjectId;
    const UndoEntry e = m_undo.back();
    m_undo.pop_back();

    VObject* obj = m_scene->Find(e.id);
    if (obj == nullptr) return vc::kInvalidObjectId;

    auto* t = obj->GetTransform();
    m_redo.push_back({e.id, t->position, t->rotation, t->scale});
    t->position = e.position;
    t->rotation = e.rotation;
    t->scale = e.scale;
    Select(e.id);
    return e.id;
}

vc::ObjectId Editor::Redo()
{
    if (m_redo.empty() || m_scene == nullptr) return vc::kInvalidObjectId;
    const UndoEntry e = m_redo.back();
    m_redo.pop_back();

    VObject* obj = m_scene->Find(e.id);
    if (obj == nullptr) return vc::kInvalidObjectId;

    auto* t = obj->GetTransform();
    m_undo.push_back({e.id, t->position, t->rotation, t->scale});
    t->position = e.position;
    t->rotation = e.rotation;
    t->scale = e.scale;
    Select(e.id);
    return e.id;
}

} // namespace vygo::ved
