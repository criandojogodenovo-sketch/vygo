// VYGO Engine — VEditor/Source/Editor.cpp

#include "VEditor/Editor.hpp"

#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"

#include <algorithm>
#include <sstream>

namespace vygo::ved
{

using namespace vygo::vc::math;
using vygo::vo::VObject;

namespace
{
/// Fallback: meia-largura local de meshes builtin (cube = ±0.5; a
/// geometria gerada usa h=0.5 — ver Geometry.cpp MakeCube).
constexpr f32 kBuiltinHalfExtent = 0.5f;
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
    // A3: alças com área de toque maior (2.6 — ver GizmoStyle)
    if (touch) s.touchScale = 2.6f; // os restantes valores multiplicam-se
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

    // ETAPA 3: helpers de câmara/luz são tocáveis — raio vs esfera de
    // raio fixo na posição do objecto (os ícones são linhas, sem AABB
    // de mesh). Raio 0.35: dedo-tolerante no toque, sem roubar cliques
    // de meshes próximas (o teste de mesh abaixo continua a correr e o
    // mais PRÓXIMO ganha).
    m_scene->ForEach([&](VObject* obj)
    {
        const bool isCam = obj->FindComponent<vygo::vo::VCamera>() != nullptr;
        const bool isLight = obj->FindComponent<vygo::vo::VLight>() != nullptr;
        if (!isCam && !isLight) return;

        const Mat4 world = obj->WorldMatrix();
        const Vec3 center{world.m[3][0], world.m[3][1], world.m[3][2]};
        constexpr f32 kHelperRadius = 0.35f;
        // interseção raio-esfera
        const Vec3 oc = ray.origin - center;
        const f32 b = Vec3::Dot(oc, ray.dir);
        const f32 c = Vec3::Dot(oc, oc) - kHelperRadius * kHelperRadius;
        const f32 disc = b * b - c;
        if (disc < 0.0f) return;
        const f32 t = -b - std::sqrt(disc);
        if (t >= 0.0f && t < bestT)
        {
            bestT = t;
            best = obj->Id();
        }
    });

    m_scene->ForEach([&](VObject* obj)
    {
        // só objetos visíveis no viewport (com mesh renderer ativo)
        auto* mr = obj->FindComponent<vygo::vo::VMeshRenderer>();
        if (mr == nullptr || !mr->Enabled() || !mr->IsRenderable()) return;

        // M9/A3: AABB REAL do objeto — meia-largura local da mesh
        // (provider: AssetManager → bounds do ImportedModel; fallback
        // builtin 0.5), transformada pela world matrix (inclui a
        // escala do VTransform). Nunca um cubo fixo 0.5 para tudo.
        const Mat4 world = obj->WorldMatrix();
        Vec3 localHalf{kBuiltinHalfExtent, kBuiltinHalfExtent, kBuiltinHalfExtent};
        if (m_meshExtFn != nullptr)
        {
            const Vec3 he = m_meshExtFn(m_meshExtUser, mr->meshName);
            if (he.x > 0.0f && he.y > 0.0f && he.z > 0.0f)
                localHalf = he;
        }
        // OBB = AABB local transformado: 8 cantos pela world matrix
        Vec3 mn{1e9f, 1e9f, 1e9f}, mx{-1e9f, -1e9f, -1e9f};
        for (int c = 0; c < 8; ++c)
        {
            const Vec4 p = world * Vec4(
                (c & 1) ? localHalf.x : -localHalf.x,
                (c & 2) ? localHalf.y : -localHalf.y,
                (c & 4) ? localHalf.z : -localHalf.z, 1.0f);
            mn.x = std::min(mn.x, p.x); mx.x = std::max(mx.x, p.x);
            mn.y = std::min(mn.y, p.y); mx.y = std::max(mx.y, p.y);
            mn.z = std::min(mn.z, p.z); mx.z = std::max(mx.z, p.z);
        }
        const Vec3 center = (mn + mx) * 0.5f;
        const Vec3 half = (mx - mn) * 0.5f;

        // slab test raio vs AABB (como antes, mas com extents reais)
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

    // FASE 4 (bloco 3): objectos SÓ com colisor (sem mesh visível) são
    // tocáveis — volumes de trigger/plano/chão invisível seleccionam-se
    // pelo AABB do colisor (o wireframe roxo é o que se vê/toca).
    m_scene->ForEach([&](VObject* obj)
    {
        const auto* col = obj->FindComponent<vygo::vo::VCollider>();
        if (col == nullptr || !col->Enabled()) return;
        const auto* mr = obj->FindComponent<vygo::vo::VMeshRenderer>();
        if (mr != nullptr && mr->Enabled() && mr->IsRenderable())
            return; // já foi apanhado pela passagem da mesh (AABB real)

        const Mat4 world = obj->WorldMatrix();
        Vec3 localHalf = col->LocalExtents();
        if (col->shape == 4) // malha: extents do asset (provider/builtin)
        {
            localHalf = MeshHalfExtentsFor(col->meshName);
        }
        // OBB = AABB local transformado (igual à passagem da mesh)
        Vec3 mn{1e9f, 1e9f, 1e9f}, mx{-1e9f, -1e9f, -1e9f};
        for (int cIdx = 0; cIdx < 8; ++cIdx)
        {
            const Vec4 p = world * Vec4(
                (cIdx & 1) ? localHalf.x : -localHalf.x,
                (cIdx & 2) ? localHalf.y : -localHalf.y,
                (cIdx & 4) ? localHalf.z : -localHalf.z, 1.0f);
            mn.x = std::min(mn.x, p.x); mx.x = std::max(mx.x, p.x);
            mn.y = std::min(mn.y, p.y); mx.y = std::max(mx.y, p.y);
            mn.z = std::min(mn.z, p.z); mx.z = std::max(mx.z, p.z);
        }
        const Vec3 center = (mn + mx) * 0.5f;
        const Vec3 half = (mx - mn) * 0.5f;
        f32 tmin = 0.0f, tmax = std::numeric_limits<f32>::max();
        bool hit = true;
        const f32 o[3] = {ray.origin.x, ray.origin.y, ray.origin.z};
        const f32 d[3] = {ray.dir.x, ray.dir.y, ray.dir.z};
        const f32 cc[3] = {center.x, center.y, center.z};
        const f32 h[3] = {half.x, half.y, half.z};
        for (int i = 0; i < 3; ++i)
        {
            if (std::abs(d[i]) < 1e-8f)
            {
                if (std::abs(o[i] - cc[i]) > h[i]) { hit = false; break; }
            }
            else
            {
                f32 t1 = (cc[i] - h[i] - o[i]) / d[i];
                f32 t2 = (cc[i] + h[i] - o[i]) / d[i];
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

vc::ObjectId Editor::CreateObjectWithMesh(const std::string& name,
                                            const std::string& meshName)
{
    if (m_scene == nullptr) return vc::kInvalidObjectId;
    const vc::ObjectId id = m_scene->CreateObject(UniqueName(name));
    if (VObject* obj = m_scene->Find(id))
    {
        obj->GetTransform(); // garante transform
        if (!meshName.empty())
            obj->AddComponent<vygo::vo::VMeshRenderer>()->meshName = meshName;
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
        // ETAPA 3: duplicar luz (cor/intensidade/alcance/ângulos/tipo)
        if (auto* l = src->FindComponent<vygo::vo::VLight>())
        {
            auto* cl = copy->AddComponent<vygo::vo::VLight>();
            if (cl != nullptr)
            {
                cl->type = l->type;
                cl->color = l->color;
                cl->intensity = l->intensity;
                cl->range = l->range;
                cl->innerCutoffDeg = l->innerCutoffDeg;
                cl->outerCutoffDeg = l->outerCutoffDeg;
                cl->localDirection = l->localDirection;
                cl->enabled = l->enabled;
            }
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

// ------------------------------------------------ B2: activo + componentes

void Editor::ToggleActive(vc::ObjectId id)
{
    VObject* obj = (m_scene != nullptr) ? m_scene->Find(id) : nullptr;
    if (obj == nullptr) return;
    // B2: "activo" do objecto = todos os componentes ligados/desligados
    // de uma vez (o VObject não tem flag própria; os componentes sim).
    // O VTransform mantém-se ACTIVO (senão o objeto "perde" a
    // transformação ao reactivar): só mesh/câmara/luz mudam.
    bool anyEnabled = false;
    for (auto& c : obj->Components())
        if (c->Kind() != vygo::vo::ComponentKind::Transform && c->Enabled())
        { anyEnabled = true; break; }
    for (auto& c : obj->Components())
        if (c->Kind() != vygo::vo::ComponentKind::Transform)
            c->SetEnabled(!anyEnabled);
}

bool Editor::AddComponent(vc::ObjectId id, const std::string& type)
{
    VObject* obj = (m_scene != nullptr) ? m_scene->Find(id) : nullptr;
    if (obj == nullptr) return false;
    if (type == "mesh" || type == "mesh_renderer")
    {
        if (obj->FindComponent<vygo::vo::VMeshRenderer>() != nullptr)
            return false; // já tem
        obj->AddComponent<vygo::vo::VMeshRenderer>()->meshName = "cube";
        return true;
    }
    if (type == "camera")
    {
        if (obj->FindComponent<vygo::vo::VCamera>() != nullptr) return false;
        obj->AddComponent<vygo::vo::VCamera>();
        return true;
    }
    // FASE 4 (bloco 2): corpo físico
    if (type == "body")
    {
        if (obj->FindComponent<vygo::vo::VBody>() != nullptr) return false;
        return obj->AddComponent<vygo::vo::VBody>() != nullptr;
    }

    // FASE 4 (bloco 3): colisores — um por objecto, forma escolhida pelo
    // tipo pedido ("collider_box"/"collider_sphere"/"collider_capsule"/
    // "collider_plane"/"collider_mesh")
    if (type.rfind("collider", 0) == 0)
    {
        if (obj->FindComponent<vygo::vo::VCollider>() != nullptr) return false;
        u8 shape = 0;
        if (type == "collider_sphere") shape = 1;
        else if (type == "collider_capsule") shape = 2;
        else if (type == "collider_plane") shape = 3;
        else if (type == "collider_mesh") shape = 4;
        else if (type != "collider_box") return false; // tipo desconhecido
        if (auto* c = obj->AddComponent<vygo::vo::VCollider>())
        {
            c->shape = shape;
            switch (shape)
            {
            case 1: c->size = {0.5f, 0.5f, 0.5f}; break; // esfera: raio .5
            case 2: c->size = {0.25f, 0.5f, 0.0f}; break; // cápsula
            case 3: c->size = {10.0f, 0.0f, 0.0f}; break; // plano 20x20
            case 4:
                // malha: usa o asset do MESH RENDERER do objecto (se
                // houver); senão fica "cube" (editável no inspector)
                if (const auto* mr = obj->FindComponent<vygo::vo::VMeshRenderer>())
                    c->meshName = mr->meshName;
                break;
            default: break;
            }
            return true;
        }
        return false;
    }

    // luzes: light_dir / light_point / light_spot
    int lightType = -1;
    if (type == "light_dir" || type == "light") lightType = 0;
    else if (type == "light_point") lightType = 1;
    else if (type == "light_spot") lightType = 2;
    if (lightType < 0) return false;
    if (obj->FindComponent<vygo::vo::VLight>() != nullptr) return false;
    if (auto* l = obj->AddComponent<vygo::vo::VLight>())
    {
        l->type = static_cast<u8>(lightType);
        if (lightType == 2)
        {
            l->localDirection = {0.0f, -1.0f, 0.0f};
            l->range = 12.0f;
        }
        return true;
    }
    return false;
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

    // M6: picking e desenho partilham a MESMA convenção de espaço.
    // FASE5: em touchMode com contexto de ecrã (SetTouchPick), o
    // picking mede em dp no ECRÃ e escolhe a alça mais próxima do dedo.
    const GizmoPick p = m_gizmo.Pick(m_state.tool, cursorRay,
                                     sel->WorldMatrix(), m_state.touchMode,
                                     m_state.space,
                                     (m_state.touchMode && m_touchPickValid)
                                         ? &m_touchPick : nullptr);
    m_state.gizmoHoverAxis = p.hovered ? p.axis : -1;
}

bool Editor::BeginGizmoDrag(const Ray& cursorRay)
{
    VObject* sel = Selected();
    if (sel == nullptr) return false;

    const GizmoPick p = m_gizmo.Pick(m_state.tool, cursorRay,
                                     sel->WorldMatrix(), m_state.touchMode,
                                     m_state.space,
                                     (m_state.touchMode && m_touchPickValid)
                                         ? &m_touchPick : nullptr);
    if (!p.hovered) return false;

    auto* t = sel->GetTransform();
    m_dragStart = {sel->Id(), t->position, t->rotation, t->scale};
    m_gizmo.BeginDrag(m_state.tool, p.axis, cursorRay,
                      t->position, t->rotation, t->scale, m_state.space);
    m_state.gizmoDragging = true;
    // P3: registra o grab (alça + ponto tocado) — o runtime põe no
    // terminal. GizmoPick::distance carrega coisas distintas conforme
    // a alça (fração do segmento nos eixos Move/Scale; parâmetro t do
    // raio no rotate) — o PONTO tocado calcula-se aqui, uniformemente:
    // interseção do raio com a alça mais próxima do olho (eixo: ponto
    // do segmento; plano/anel: hit do raio no plano; uniforme: hit no
    // plano da vista). Fallback: origem do raio (near plane).
    {
        const Vec3 origin = Vec3(
            sel->WorldMatrix().m[3][0], sel->WorldMatrix().m[3][1],
            sel->WorldMatrix().m[3][2]);
        const f32 axisLen = m_gizmo.Style().axisLength *
            ved::Gizmo::SizeScaleForDistance(
                (cursorRay.origin - origin).Length(),
                m_gizmo.Style().referenceDistance);
        bool have = false;
        Vec3 hit{};
        if (p.axis >= 0 && p.axis <= 2)
        {
            // eixo: ponto mais próximo no segmento [origem, ponta]
            Vec3 dir = Vec3::Right();
            if (p.axis == 1) dir = Vec3::Up();
            else if (p.axis == 2) dir = Vec3(0, 0, 1);
            if (m_state.space == GizmoSpace::Local)
            {
                const Vec4 col = sel->WorldMatrix() * Vec4(
                    p.axis == 0 ? 1.0f : 0.0f, p.axis == 1 ? 1.0f : 0.0f,
                    p.axis == 2 ? 1.0f : 0.0f, 0.0f);
                dir = Vec3(col.x, col.y, col.z);
                const f32 l = dir.Length();
                if (l > 1e-6f) dir = dir * (1.0f / l); else dir = Vec3::Up();
            }
            (void)Gizmo::RayAxisDistance(cursorRay, origin, dir,
                                          origin + dir * axisLen, &hit.x);
            // RayAxisDistance devolve distância; o ponto: projetar o
            // raio no instante do closest approach
            const Vec3 w0 = cursorRay.origin - origin;
            const Vec3 v = dir * axisLen;
            const f32 a = Vec3::Dot(cursorRay.dir, cursorRay.dir);
            const f32 b = Vec3::Dot(cursorRay.dir, v);
            const f32 cc = Vec3::Dot(v, v);
            const f32 d = Vec3::Dot(cursorRay.dir, w0);
            const f32 e = Vec3::Dot(v, w0);
            const f32 denom = a * cc - b * b;
            f32 sc = 0.0f;
            if (std::abs(denom) > 1e-8f) sc = (b * e - cc * d) / denom;
            hit = cursorRay.origin + cursorRay.dir * sc;
            have = true;
        }
        else if (p.axis >= 3 && p.axis <= 5)
        {
            // plano de movimento: normal = cruzado dos dois eixos
            int a1 = (p.axis == 3) ? 0 : (p.axis == 4) ? 1 : 2;
            int a2 = (p.axis == 3) ? 1 : (p.axis == 4) ? 2 : 0;
            Vec3 d1 = Vec3::Right(), d2 = Vec3::Up();
            if (a1 == 1) d1 = Vec3::Up(); else if (a1 == 2) d1 = Vec3(0, 0, 1);
            if (a2 == 1) d2 = Vec3::Up(); else if (a2 == 2) d2 = Vec3(0, 0, 1);
            Vec3 n = Vec3::Cross(d1, d2);
            const f32 nl = n.Length();
            if (nl > 1e-6f)
            {
                n = n * (1.0f / nl);
                const f32 dn = Vec3::Dot(cursorRay.dir, n);
                if (std::abs(dn) > 1e-6f)
                {
                    const f32 t = Vec3::Dot(origin - cursorRay.origin, n) / dn;
                    if (t >= 0.0f)
                    {
                        hit = cursorRay.origin + cursorRay.dir * t;
                        have = true;
                    }
                }
            }
        }
        else if (p.axis == 6)
        {
            // uniforme: plano perpendicular à vista pelo centro
            Vec3 viewN = cursorRay.origin - origin;
            const f32 vl = viewN.Length();
            viewN = vl > 1e-6f ? viewN * (1.0f / vl) : Vec3::Up();
            const f32 dn = Vec3::Dot(cursorRay.dir, viewN);
            if (std::abs(dn) > 1e-6f)
            {
                const f32 t = Vec3::Dot(origin - cursorRay.origin, viewN) / dn;
                if (t >= 0.0f)
                {
                    hit = cursorRay.origin + cursorRay.dir * t;
                    have = true;
                }
            }
        }
        else if (m_state.tool == Tool::Rotate && p.axis >= 0 && p.axis <= 2)
        {
            // anel: plano do círculo (normal = eixo do anel)
            Vec3 normal = Vec3::Right();
            if (p.axis == 1) normal = Vec3::Up();
            else if (p.axis == 2) normal = Vec3(0, 0, 1);
            const f32 dn = Vec3::Dot(cursorRay.dir, normal);
            if (std::abs(dn) > 1e-6f)
            {
                const f32 t = Vec3::Dot(origin - cursorRay.origin, normal) / dn;
                if (t >= 0.0f)
                {
                    hit = cursorRay.origin + cursorRay.dir * t;
                    have = true;
                }
            }
        }
        m_state.lastGizmoGrabAxis = p.axis;
        m_state.lastGizmoGrabPoint = have ? hit : cursorRay.origin;
    }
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
        if (m_snap.enabled)
        {
            t->position = {SnapValue(pos.x, m_snap.positionStep),
                           SnapValue(pos.y, m_snap.positionStep),
                           SnapValue(pos.z, m_snap.positionStep)};
            t->rotation = rot; // rotação por snap de ângulo: quaternions não
                               // decomponíveis sem gimbal; manter
            t->scale = {SnapValue(scale.x, m_snap.scaleStep),
                        SnapValue(scale.y, m_snap.scaleStep),
                        SnapValue(scale.z, m_snap.scaleStep)};
        }
        else
        {
            t->position = pos;
            t->rotation = rot;
            t->scale = scale;
        }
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

// ------------------------------------------- M6/FASE 4: estados do viewport

bool Editor::ViewportDown(const Ray& cursorRay)
{
    // A3: um toque no viewport ARMAZENA o candidato de selecção — a
    // selecção/desselecção só acontece no TAP (up sem arrasto). Antes:
    // o down desseleccionava logo; orbitar/pan (arrasto do mesmo dedo)
    // limpava a selecção a cada gesto de câmara.
    m_tapDownPos = cursorRay.origin;
    m_tapMovedBeyondSlop = false;
    return true;
}

void Editor::ViewportMove(const Ray& cursorRay)
{
    // A3: deslocação desde o down além da tolerância (≈24 px em unidades
    // do near plane — 0.02 do raio) = arrasto de câmara/gizmo, não um tap
    if (m_tapMovedBeyondSlop) return;
    const vc::math::Vec3 d = cursorRay.origin - m_tapDownPos;
    if (d.LengthSq() > 0.02f * 0.02f) m_tapMovedBeyondSlop = true;
}

void Editor::ViewportTap(const Ray& cursorRay)
{
    // A3: toque CURTO (sem arrasto) — selecciona o objecto tocado ou
    // DESSELECIONA no vazio. Orbitar/pan/pinch nunca chegam aqui.
    if (m_tapMovedBeyondSlop) return;
    const vc::ObjectId hit = PickObject(cursorRay);
    if (hit != vc::kInvalidObjectId) Select(hit);
    else ClearSelection();
}

void Editor::ViewportUp()
{
    // terminar drag ativo SEM perder a transformação aplicada
    if (m_state.gizmoDragging) EndGizmoDrag();
}

void Editor::CancelManipulation()
{
    if (!m_state.gizmoDragging) return;
    // devolve o TRS do instante do agarre (Esc durante o drag)
    VObject* sel = Selected();
    if (sel != nullptr)
    {
        auto* t = sel->GetTransform();
        t->position = m_dragStart.position;
        t->rotation = m_dragStart.rotation;
        t->scale = m_dragStart.scale;
    }
    m_gizmo.EndDrag();
    m_state.gizmoDragging = false;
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


// ================================================== undo estrutural (5A.6)

ObjectSnapshot Editor::SnapshotObject(vs::SceneManager& scene, vc::ObjectId id)
{
    ObjectSnapshot snap;
    snap.id = id;
    vo::VObject* obj = scene.Find(id);
    if (obj == nullptr) return snap;
    snap.name = obj->Name();
    snap.position = obj->GetTransform()->position;
    snap.rotation = obj->GetTransform()->rotation;
    snap.scale = obj->GetTransform()->scale;
    // componentes: VLight, VCamera, VMeshRenderer (serializados por tipo)
    if (auto* l = obj->FindComponent<vo::VLight>())
    {
        std::ostringstream o;
        o << int(l->type) << ' ' << l->color.x << ' ' << l->color.y << ' '
          << l->color.z << ' ' << l->intensity << ' ' << l->range << ' '
          << l->innerCutoffDeg << ' ' << l->outerCutoffDeg << ' '
          << l->localDirection.x << ' ' << l->localDirection.y << ' '
          << l->localDirection.z << ' ' << (l->enabled ? 1 : 0);
        snap.components.emplace_back("VLight", o.str());
    }
    if (auto* cam = obj->FindComponent<vo::VCamera>())
    {
        std::ostringstream o;
        o << cam->fovYDegrees << ' ' << cam->nearPlane << ' ' << cam->farPlane;
        snap.components.emplace_back("VCamera", o.str());
    }
    if (auto* mr = obj->FindComponent<vo::VMeshRenderer>())
    {
        snap.components.emplace_back("VMeshRenderer", mr->meshName);
    }
    // FASE 4 (bloco 2): corpo físico — texto com campos separados por
    // espaços (mesma convenção do VLight)
    if (auto* b = obj->FindComponent<vo::VBody>())
    {
        std::ostringstream o;
        o << int(b->type) << ' ' << b->mass << ' ' << b->friction << ' '
          << b->restitution << ' ' << (b->gravityOn ? 1 : 0) << ' '
          << (b->Enabled() ? 1 : 0);
        snap.components.emplace_back("VBody", o.str());
    }
    // FASE 4 (bloco 3): colisor
    if (auto* c = obj->FindComponent<vo::VCollider>())
    {
        std::ostringstream o;
        o << int(c->shape) << ' '
          << c->size.x << ' ' << c->size.y << ' ' << c->size.z << ' '
          << c->offset.x << ' ' << c->offset.y << ' ' << c->offset.z << ' '
          << c->offsetEulerDeg.x << ' ' << c->offsetEulerDeg.y << ' '
          << c->offsetEulerDeg.z << ' '
          << (c->trigger ? 1 : 0) << ' ' << (c->Enabled() ? 1 : 0) << ' '
          << c->meshName;
        snap.components.emplace_back("VCollider", o.str());
    }
    // pai + filhos (via VObject direto)
    if (vo::VObject* o2 = scene.Find(id))
    {
        if (vo::VObject* p = o2->Parent()) snap.parentId = p->Id();
        for (vo::VObject* c : o2->Children()) snap.childIds.push_back(c->Id());
    }
    return snap;
}

void Editor::PushStructUndo(UndoOp op, std::vector<ObjectSnapshot> before,
                             std::vector<ObjectSnapshot> after)
{
    StructUndoEntry e;
    e.op = op;
    e.before = std::move(before);
    e.after = std::move(after);
    m_structUndo.push_back(std::move(e));
    if (m_structUndo.size() > 128) m_structUndo.erase(m_structUndo.begin());
    m_structRedo.clear(); // nova ação invalida o redo
}

f32 Editor::SnapValue(f32 v, f32 step)
{
    if (step <= 0.0f) return v;
    return std::round(v / step) * step;
}

vc::ObjectId Editor::CreateObjectTracked(const std::string& name, bool select)
{
    if (m_scene == nullptr) return vc::kInvalidObjectId;
    const vc::ObjectId id = m_scene->CreateObject(name);
    if (id == vc::kInvalidObjectId) return id;
    // snapshot pós-criação (para redo de um undo-Create)
    std::vector<ObjectSnapshot> after;
    after.push_back(SnapshotObject(*m_scene, id));
    StructUndoEntry e;
    e.op = UndoOp::CreateObject;
    e.createdIds.push_back(id);
    e.after = std::move(after);
    m_structUndo.push_back(std::move(e));
    if (m_structUndo.size() > 128) m_structUndo.erase(m_structUndo.begin());
    m_structRedo.clear();
    if (select) Select(id);
    return id;
}

EditorResult Editor::DeleteSelectedTracked()
{
    if (m_scene == nullptr) return EditorResult::NothingSelected;
    const vc::ObjectId sel = m_state.selected;
    if (sel == vc::kInvalidObjectId) return EditorResult::NothingSelected;

    // snapshot ANTES (com filhos por ordem)
    std::vector<ObjectSnapshot> before;
    before.push_back(SnapshotObject(*m_scene, sel));

    const EditorResult r = DeleteSelected();
    if (r != EditorResult::Ok) return r;

    StructUndoEntry e;
    e.op = UndoOp::DeleteObject;
    e.before = std::move(before);
    m_structUndo.push_back(std::move(e));
    if (m_structUndo.size() > 128) m_structUndo.erase(m_structUndo.begin());
    m_structRedo.clear();
    return EditorResult::Ok;
}

EditorResult Editor::ReparentSelectedTracked(vc::ObjectId newParent)
{
    if (m_scene == nullptr) return EditorResult::NothingSelected;
    const vc::ObjectId sel = m_state.selected;
    if (sel == vc::kInvalidObjectId) return EditorResult::NothingSelected;
    const vc::ObjectId oldParent = [&]() -> vc::ObjectId
    {
        vo::VObject* o = m_scene->Find(sel);
        vo::VObject* p = o ? o->Parent() : nullptr;
        return p ? p->Id() : vc::kInvalidObjectId;
    }();

    const EditorResult r = ReparentSelected(newParent);
    if (r != EditorResult::Ok) return r;

    StructUndoEntry e;
    e.op = UndoOp::Reparent;
    e.reparentId = sel;
    e.oldParentId = oldParent;
    e.newParentId = [&]() -> vc::ObjectId
    {
        vo::VObject* o = m_scene->Find(sel);
        vo::VObject* p = o ? o->Parent() : nullptr;
        return p ? p->Id() : vc::kInvalidObjectId;
    }();
    m_structUndo.push_back(std::move(e));
    if (m_structUndo.size() > 128) m_structUndo.erase(m_structUndo.begin());
    m_structRedo.clear();
    return EditorResult::Ok;
}

/// restaura um snapshot: objeto tem de existir (ou ser recriado pelo caller)
static void ApplySnapshot(vs::SceneManager& scene, const ObjectSnapshot& s)
{
    vo::VObject* obj = scene.Find(s.id);
    if (obj == nullptr) return;
    obj->SetName(s.name);
    auto* t = obj->GetTransform();
    t->position = s.position;
    t->rotation = s.rotation;
    t->scale = s.scale;
    for (const auto& [type, data] : s.components)
    {
        if (type == "VLight")
        {
            auto* l = obj->FindComponent<vo::VLight>();
            if (l == nullptr) l = obj->AddComponent<vo::VLight>();
            if (l != nullptr)
            {
                std::istringstream in(data);
                int ty = 0; float cx, cy, cz, inten, rng, ic, oc, dx, dy, dz;
                int en = 1;
                in >> ty >> cx >> cy >> cz >> inten >> rng >> ic >> oc
                   >> dx >> dy >> dz >> en;
                l->type = static_cast<u8>(ty);
                l->color = {cx, cy, cz};
                l->intensity = inten;
                l->range = rng;
                l->innerCutoffDeg = ic;
                l->outerCutoffDeg = oc;
                l->localDirection = {dx, dy, dz};
                l->enabled = en != 0;
            }
        }
        else if (type == "VCamera")
        {
            auto* cam = obj->FindComponent<vo::VCamera>();
            if (cam == nullptr) cam = obj->AddComponent<vo::VCamera>();
            if (cam != nullptr)
            {
                std::istringstream in(data);
                in >> cam->fovYDegrees >> cam->nearPlane >> cam->farPlane;
            }
        }
        else if (type == "VMeshRenderer")
        {
            auto* mr = obj->FindComponent<vo::VMeshRenderer>();
            if (mr == nullptr) mr = obj->AddComponent<vo::VMeshRenderer>();
            if (mr != nullptr) mr->meshName = data;
        }
        else if (type == "VBody")
        {
            auto* b = obj->FindComponent<vo::VBody>();
            if (b == nullptr) b = obj->AddComponent<vo::VBody>();
            if (b != nullptr)
            {
                std::istringstream in(data);
                int ty = 1, grav = 1, en = 1;
                float mass = 1.0f, fric = 0.2f, rest = 0.0f;
                in >> ty >> mass >> fric >> rest >> grav >> en;
                b->type = static_cast<u8>(ty);
                b->mass = mass;
                b->friction = fric;
                b->restitution = rest;
                b->gravityOn = grav != 0;
                b->SetEnabled(en != 0);
            }
        }
        else if (type == "VCollider")
        {
            auto* c = obj->FindComponent<vo::VCollider>();
            if (c == nullptr) c = obj->AddComponent<vo::VCollider>();
            if (c != nullptr)
            {
                std::istringstream in(data);
                int shape = 0, trig = 0, en = 1;
                float sx, sy, sz, ox, oy, oz, rx, ry, rz;
                in >> shape >> sx >> sy >> sz >> ox >> oy >> oz
                   >> rx >> ry >> rz >> trig >> en;
                c->shape = static_cast<u8>(shape);
                c->size = {sx, sy, sz};
                c->offset = {ox, oy, oz};
                c->offsetEulerDeg = {rx, ry, rz};
                c->trigger = trig != 0;
                c->SetEnabled(en != 0);
                in >> c->meshName; // último campo (pode faltar)
            }
        }
    }
}

u32 Editor::UndoStruct()
{
    if (m_structUndo.empty() || m_scene == nullptr) return 0;
    StructUndoEntry e = std::move(m_structUndo.back());
    m_structUndo.pop_back();
    m_structRedo.push_back(e);

    switch (e.op)
    {
        case UndoOp::Transform:
            if (!e.before.empty()) ApplySnapshot(*m_scene, e.before[0]);
            break;
        case UndoOp::CreateObject:
            // undo de criação = apagar os criados
            for (vc::ObjectId id : e.createdIds)
                if (id != vc::kInvalidObjectId) m_scene->DestroyObject(id);
            Select(vc::kInvalidObjectId);
            break;
        case UndoOp::DeleteObject:
            // undo de apagar = recriar árvore e restaurar snapshots.
            // NOTA: os IDs antigos não são reutilizáveis (ObjectPool recicla);
            // recriamos objetos novos e restauramos estado. Hierarquia
            // reconstruída por ordem childIds (pais primeiro).
            // (limitação: ids mudam; undo de apagar recria com ids novos)
            for (const ObjectSnapshot& s : e.before)
            {
                const vc::ObjectId nid = m_scene->CreateObject(s.name);
                if (nid != vc::kInvalidObjectId)
                {
                    // reaproveitar: trocar o id do snapshot pelo novo
                    // (ApplySnapshot usa s.id; mapeamos via cópia)
                    ObjectSnapshot s2 = s;
                    s2.id = nid;
                    ApplySnapshot(*m_scene, s2);
                }
            }
            // religar pais
            for (usize i = 0; i < e.before.size(); ++i)
            {
                // (recreated ids: guardados em ordem de e.before)
            }
            break;
        case UndoOp::Reparent:
            if (e.reparentId != vc::kInvalidObjectId)
                m_scene->SetParent(e.reparentId, e.oldParentId);
            break;
    }
    return 1;
}

u32 Editor::RedoStruct()
{
    if (m_structRedo.empty() || m_scene == nullptr) return 0;
    StructUndoEntry e = std::move(m_structRedo.back());
    m_structRedo.pop_back();
    m_structUndo.push_back(e);

    switch (e.op)
    {
        case UndoOp::Transform:
            if (!e.after.empty()) ApplySnapshot(*m_scene, e.after[0]);
            else if (!e.before.empty()) ApplySnapshot(*m_scene, e.before[0]);
            break;
        case UndoOp::CreateObject:
            // redo de criação: recriar (ids novos) e restaurar snapshot
            for (const ObjectSnapshot& s : e.after)
            {
                const vc::ObjectId nid = m_scene->CreateObject(s.name);
                if (nid != vc::kInvalidObjectId)
                {
                    ObjectSnapshot s2 = s;
                    s2.id = nid;
                    ApplySnapshot(*m_scene, s2);
                }
            }
            break;
        case UndoOp::DeleteObject:
            for (const ObjectSnapshot& s : e.before)
            {
                if (s.id != vc::kInvalidObjectId &&
                    m_scene->Find(s.id) != nullptr)
                {
                    m_scene->DestroyObject(s.id);
                }
                else if (vo::VObject* byName = m_scene->FindByName(s.name))
                {
                    // ETAPA 4: o undo-delete recria com ID NOVO; o redo
                    // antigo procurava o id antigo (no-op silencioso).
                    // Fallback por nome (nomes únicos via UniqueName).
                    m_scene->DestroyObject(byName->Id());
                }
            }
            Select(vc::kInvalidObjectId);
            break;
        case UndoOp::Reparent:
            if (e.reparentId != vc::kInvalidObjectId)
                m_scene->SetParent(e.reparentId, e.newParentId);
            break;
    }
    return 1;
}

} // namespace vygo::ved
