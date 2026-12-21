// VYGO — tests/test_editor.cpp
// Testes do editor (Marco 3): seleção, CRUD, duplicação, reparenting,
// undo/redo, picking, gizmos (matemática), componentes.

#include "vtest.hpp"

#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"
#include "VEditor/Editor.hpp"
#include "VEditor/Gizmo.hpp"
#include "VEditor/SceneSerializer.hpp"
#include "VEditor/ProjectManager.hpp"

#include <cstdio>
#include <filesystem>

using namespace vygo;

// ------------------------------------------------------------ seleção/CRUD

VTEST(editor_cria_seleciona_apaga)
{
    vs::SceneManager scene;
    ved::Editor ed;
    ed.BindScene(&scene);

    // criar
    const vc::ObjectId id = ed.CreateObject("Cubo");
    VTEST_CHECK(id != vc::kInvalidObjectId);
    VTEST_CHECK_EQ(scene.ObjectCount(), 1u);

    // criar gera nome único
    const vc::ObjectId id2 = ed.CreateObject("Cubo");
    vo::VObject* o2 = scene.Find(id2);
    VTEST_CHECK(o2 != nullptr);
    VTEST_CHECK(o2->Name() == "Cubo 1"); // sufixo único

    // selecionar
    VTEST_CHECK(ed.Select(id) != nullptr);
    VTEST_CHECK(ed.State().selected == id);

    // seleção inválida limpa
    vc::ObjectId invalid{9999u, 1u};
    VTEST_CHECK(ed.Select(invalid) == nullptr);
    VTEST_CHECK(ed.State().selected == vc::kInvalidObjectId);

    // apagar
    ed.Select(id);
    VTEST_CHECK(ed.DeleteSelected() == ved::EditorResult::Ok);
    VTEST_CHECK_EQ(scene.ObjectCount(), 1u);

    // apagar sem seleção
    VTEST_CHECK(ed.DeleteSelected() == ved::EditorResult::NothingSelected);
}

VTEST(editor_renomear_valida)
{
    vs::SceneManager scene;
    ved::Editor ed;
    ed.BindScene(&scene);
    ed.CreateObject("A");

    VTEST_CHECK(ed.RenameSelected("NovoNome") == ved::EditorResult::Ok);
    VTEST_CHECK(ed.Selected()->Name() == "NovoNome");

    VTEST_CHECK(ed.RenameSelected("") == ved::EditorResult::InvalidName);
    VTEST_CHECK(ed.Selected()->Name() == "NovoNome"); // inalterado
}

VTEST(editor_duplica_com_subtree)
{
    vs::SceneManager scene;
    ved::Editor ed;
    ed.BindScene(&scene);

    const vc::ObjectId pai = ed.CreateObject("Pai");
    scene.Find(pai)->GetTransform()->position = {5, 0, 0};
    const vc::ObjectId filho = scene.CreateChild(pai, "Filho");
    scene.Find(filho)->GetTransform()->position = {1, 1, 1};

    ed.Select(pai);
    const vc::ObjectId copia = ed.DuplicateSelected();
    VTEST_CHECK(copia != vc::kInvalidObjectId);
    VTEST_CHECK_EQ(scene.ObjectCount(), 4u); // 2 originais + 2 cópias

    vo::VObject* copiaObj = scene.Find(copia);
    VTEST_CHECK(copiaObj != nullptr);
    VTEST_CHECK(copiaObj->Name() == "Pai (copy)");
    VTEST_CHECK_EQ(copiaObj->Children().size(), 1u);
    VTEST_CHECK(copiaObj->Children()[0]->Name() == "Filho (copy)");

    // transformações copiadas
    const auto p = copiaObj->GetTransform()->position;
    VTEST_CHECK(p.x == 5.0f && p.y == 0.0f);
    const auto pf = copiaObj->Children()[0]->GetTransform()->position;
    VTEST_CHECK(pf.x == 1.0f && pf.y == 1.0f && pf.z == 1.0f);

    // IDs diferentes dos originais
    VTEST_CHECK(copia != pai);
    VTEST_CHECK(copiaObj->Children()[0]->Id() != filho);
}

VTEST(editor_reparent_e_ciclos)
{
    vs::SceneManager scene;
    ved::Editor ed;
    ed.BindScene(&scene);

    const vc::ObjectId a = ed.CreateObject("A");
    const vc::ObjectId b = ed.CreateObject("B");
    const vc::ObjectId c = ed.CreateObject("C");

    // B filho de A
    ed.Select(b);
    VTEST_CHECK(ed.ReparentSelected(a) == ved::EditorResult::Ok);
    VTEST_CHECK(scene.Find(b)->Parent() != nullptr);
    VTEST_CHECK(scene.Find(b)->Parent()->Id() == a);

    // C filho de B (A -> B -> C)
    ed.Select(c);
    VTEST_CHECK(ed.ReparentSelected(b) == ved::EditorResult::Ok);

    // tentar A filho de C (ciclo!) — recusado
    ed.Select(a);
    VTEST_CHECK(ed.ReparentSelected(c) == ved::EditorResult::CycleDetected);
    VTEST_CHECK(scene.Find(a)->Parent() == nullptr); // inalterado

    // tornar raiz de novo
    ed.Select(b);
    VTEST_CHECK(ed.ReparentSelected(vc::kInvalidObjectId) == ved::EditorResult::Ok);
    VTEST_CHECK(scene.Find(b)->Parent() == nullptr);
}

VTEST(editor_undo_redo_transform)
{
    vs::SceneManager scene;
    ved::Editor ed;
    ed.BindScene(&scene);

    const vc::ObjectId id = ed.CreateObject("Cubo");
    auto* t = scene.Find(id)->GetTransform();
    t->position = {0, 0, 0};

    // simular drag de gizmo: pushUndo antes, alterar, EndDrag grava
    ed.Select(id);
    ved::UndoEntry antes{id, t->position, t->rotation, t->scale};
    t->position = {3, 2, 1};
    ed.PushUndo(antes);

    VTEST_CHECK(ed.CanUndo());
    const vc::ObjectId undone = ed.Undo();
    VTEST_CHECK(undone == id);
    VTEST_CHECK(t->position.x == 0.0f);

    VTEST_CHECK(ed.CanRedo());
    ed.Redo();
    VTEST_CHECK(t->position.x == 3.0f);
}

// ------------------------------------------------------------- picking

VTEST(editor_picking_raio_aabb)
{
    vs::SceneManager scene;
    ved::Editor ed;
    ed.BindScene(&scene);

    const vc::ObjectId id = ed.CreateObject("Cubo"); // mesh cube auto
    scene.Find(id)->GetTransform()->position = {0, 0, 0};

    // raio de +Z para a origem acerta o cubo
    ved::Ray ray{{0, 0, 10}, {0, 0, -1}};
    const vc::ObjectId hit = ed.PickObject(ray);
    VTEST_CHECK(hit == id);

    // raio para longe não acerta nada
    ved::Ray miss{{50, 50, 10}, {0, 0, -1}};
    VTEST_CHECK(ed.PickObject(miss) == vc::kInvalidObjectId);

    // segundo objeto mais próximo ganha
    const vc::ObjectId nearId = ed.CreateObject("Perto");
    scene.Find(nearId)->GetTransform()->position = {0, 0, 3};
    ved::Ray fromFar{{0, 0, 10}, {0, 0, -1}};
    VTEST_CHECK(ed.PickObject(fromFar) == nearId);
}

// ---------------------------------------------------------------- gizmos

VTEST(gizmo_picking_eixo_move)
{
    using vc::math::Vec3;
    ved::Gizmo gz;
    const vc::math::Mat4 world = vc::math::Mat4::Identity();

    // raio construído para passar perto do ponto médio do eixo X (0.6,0,0):
    // origem atrás/acima, direção exata origem->alvo
    auto rayTo = [](Vec3 origin, Vec3 target)
    {
        return ved::Ray{origin, (target - origin).Normalized()};
    };

    // mira ao meio do eixo X
    ved::Ray rayX = rayTo(Vec3{2.0f, 1.5f, 4.0f}, Vec3{0.6f, 0.0f, 0.0f});
    const ved::GizmoPick pX = gz.Pick(ved::Tool::Move, rayX, world, false);
    VTEST_CHECK(pX.hovered);
    VTEST_CHECK_EQ(pX.axis, 0);

    // mira ao meio do eixo Y
    ved::Ray rayY = rayTo(Vec3{-2.0f, 0.5f, 4.0f}, Vec3{0.0f, 0.6f, 0.0f});
    const ved::GizmoPick pY = gz.Pick(ved::Tool::Move, rayY, world, false);
    VTEST_CHECK(pY.hovered);
    VTEST_CHECK_EQ(pY.axis, 1);

    // mira ao meio do eixo Z
    ved::Ray rayZ = rayTo(Vec3{0.5f, 1.0f, 4.0f}, Vec3{0.0f, 0.0f, 0.6f});
    const ved::GizmoPick pZ = gz.Pick(ved::Tool::Move, rayZ, world, false);
    VTEST_CHECK(pZ.hovered);
    VTEST_CHECK_EQ(pZ.axis, 2);

    // mira ao vazio (longe de todos os eixos)
    ved::Ray rayMiss = rayTo(Vec3{6.0f, 5.0f, 6.0f}, Vec3{5.0f, 4.0f, 5.0f});
    const ved::GizmoPick pM = gz.Pick(ved::Tool::Move, rayMiss, world, false);
    VTEST_CHECK(!pM.hovered);
}

VTEST(gizmo_drag_move_aplica_delta)
{
    using vc::math::Vec3;
    ved::Gizmo gz;
    const vc::math::Vec3 startPos{0, 0, 0};
    const vc::math::Quat rot{};
    const vc::math::Vec3 scale{1, 1, 1};

    auto rayTo = [](Vec3 origin, Vec3 target)
    {
        return ved::Ray{origin, (target - origin).Normalized()};
    };

    // drag ao longo do eixo X: início mira (0.5,0,0), fim mira (1.5,0,0)
    ved::Ray start = rayTo(Vec3{2.0f, 2.0f, 4.0f}, Vec3{0.5f, 0.0f, 0.0f});
    ved::Ray end   = rayTo(Vec3{3.0f, 2.0f, 4.0f}, Vec3{1.5f, 0.0f, 0.0f});

    gz.BeginDrag(ved::Tool::Move, 0, start, startPos, rot, scale,
                 ved::GizmoSpace::Global);
    VTEST_CHECK(gz.IsDragging());

    vc::math::Vec3 pos, scl;
    vc::math::Quat outRot;
    const bool ok = gz.Drag(end, &pos, &outRot, &scl);
    VTEST_CHECK(ok);
    // moveu ao longo do eixo X (delta ~ +1)
    VTEST_CHECK(pos.x > 0.5f);
    VTEST_CHECK(std::abs(pos.y) < 0.01f);
    VTEST_CHECK(std::abs(pos.z) < 0.01f);

    gz.EndDrag();
    VTEST_CHECK(!gz.IsDragging());
}

VTEST(gizmo_rotate_e_scale_finitos)
{
    ved::Gizmo gz;

    // rotate: qualquer drag produz quaternion finito
    ved::Ray r1{{2, 2, 3}, {-0.5f, -0.5f, -0.7f}};
    gz.BeginDrag(ved::Tool::Rotate, 1, r1, {0, 0, 0}, {}, {1, 1, 1},
                 ved::GizmoSpace::Global);
    vc::math::Vec3 p, s;
    vc::math::Quat q;
    // raio "rodado"
    ved::Ray r2{{2, -1, 3}, {-0.5f, 0.3f, -0.8f}};
    if (gz.Drag(r2, &p, &q, &s))
    {
        const vc::math::Quat n = q.Normalized();
        VTEST_CHECK(std::isfinite(n.x) && std::isfinite(n.w));
        VTEST_CHECK(n.Length() > 0.99f && n.Length() < 1.01f);
    }
    gz.EndDrag();

    // scale: fator positivo e finito
    ved::Ray s1{{3, 0, 4}, {-0.5f, 0, -0.86f}};
    ved::Ray s2{{5, 0, 4}, {-0.7f, 0, -0.7f}};
    gz.BeginDrag(ved::Tool::Scale, 0, s1, {0, 0, 0}, {}, {1, 1, 1},
                 ved::GizmoSpace::Global);
    if (gz.Drag(s2, &p, &q, &s))
    {
        VTEST_CHECK(s.x >= 0.01f);
        VTEST_CHECK(std::isfinite(s.x));
        VTEST_CHECK(s.y == 1.0f); // só eixo X
    }
    gz.EndDrag();
}

VTEST(gizmo_linhas_cores_xyz)
{
    ved::Gizmo gz;
    const auto lines = gz.BuildLines(ved::Tool::Move,
                                     vc::math::Mat4::Identity(), -1,
                                     ved::GizmoSpace::Global, {5, 5, 5});
    VTEST_CHECK_EQ(lines.size(), 3u); // 3 eixos

    // X vermelho, Y verde, Z azul (ordem de emissão)
    const vc::math::Vec3 x = lines[0].color;
    const vc::math::Vec3 y = lines[1].color;
    const vc::math::Vec3 z = lines[2].color;
    VTEST_CHECK(x.x > 0.8f && x.x > x.y * 3); // vermelho
    VTEST_CHECK(y.y > 0.7f && y.y > y.x * 2); // verde
    VTEST_CHECK(z.z > 0.8f && z.z > z.x * 2); // azul
}

// ---------------------------------------------------------- componentes

VTEST(editor_componentes_unicidade)
{
    vs::SceneManager scene;
    ved::Editor ed;
    ed.BindScene(&scene);
    const vc::ObjectId id = ed.CreateObject("O", false); // sem mesh

    vo::VObject* obj = scene.Find(id);
    VTEST_CHECK(obj->FindComponent<vo::VMeshRenderer>() == nullptr);

    // adicionar
    auto* mr = obj->AddComponent<vo::VMeshRenderer>();
    VTEST_CHECK(mr != nullptr);
    mr->meshName = "cube";

    // duplicação proibida (um por tipo)
    VTEST_CHECK(obj->AddComponent<vo::VMeshRenderer>() == nullptr);
    VTEST_CHECK_EQ(obj->ComponentCount(), 2u); // transform + mesh

    // remover
    VTEST_CHECK(obj->RemoveComponent<vo::VMeshRenderer>());
    VTEST_CHECK(obj->FindComponent<vo::VMeshRenderer>() == nullptr);

    // transform não removível via API genérica (GetTransform recria)
    obj->RemoveComponent<vo::VTransform>();
    VTEST_CHECK(obj->GetTransform() != nullptr);
}


// ------------------------------------------ undo estrutural + snap (5A.6)

VTEST(editor_undo_estrutural)
{
    ved::Editor ed;
    vs::SceneManager scene("T");
    ed.BindScene(&scene);

    // criar rastreado
    const vc::ObjectId id = ed.CreateObjectTracked("Caixa");
    VTEST_CHECK(id != vc::kInvalidObjectId);
    VTEST_CHECK(ed.CanUndo());
    VTEST_CHECK_EQ(scene.ObjectCount(), 1u);

    // undo (criar) → apaga
    VTEST_CHECK(ed.UndoStruct() == 1);
    VTEST_CHECK_EQ(scene.ObjectCount(), 0u);
    VTEST_CHECK(ed.CanRedo());

    // redo (criar) → recria com estado
    VTEST_CHECK(ed.RedoStruct() == 1);
    VTEST_CHECK_EQ(scene.ObjectCount(), 1u);
    vo::VObject* first = nullptr;
    scene.ForEach([&](vo::VObject* c) { if (!first) first = c; });
    if (first) VTEST_CHECK(first->Name() == "Caixa");
}

VTEST(editor_undo_delete_restaura)
{
    ved::Editor ed;
    vs::SceneManager scene("T");
    ed.BindScene(&scene);

    const vc::ObjectId id = ed.CreateObjectTracked("Luz");
    if (vo::VObject* o = scene.Find(id))
    {
        o->GetTransform()->position = {1.5f, 2.0f, -3.0f};
        if (auto* l = o->AddComponent<vo::VLight>())
        { l->type = 2; l->intensity = 2.5f; l->range = 15.0f; }
    }
    ed.Select(id);

    // apagar rastreado
    VTEST_CHECK(ed.DeleteSelectedTracked() == ved::EditorResult::Ok);
    VTEST_CHECK_EQ(scene.ObjectCount(), 0u);

    // undo do apagar → recria com TRS + VLight
    VTEST_CHECK(ed.UndoStruct() == 1);
    VTEST_CHECK_EQ(scene.ObjectCount(), 1u);
    vo::VObject* o2 = nullptr;
    scene.ForEach([&](vo::VObject* c) { o2 = c; });
    VTEST_CHECK(o2 != nullptr);
    if (o2 != nullptr)
    {
        const auto& p = o2->GetTransform()->position;
        VTEST_CHECK(p.x > 1.4f && p.x < 1.6f);
        VTEST_CHECK(p.y > 1.9f && p.y < 2.1f);
        auto* l = o2->FindComponent<vo::VLight>();
        VTEST_CHECK(l != nullptr);
        if (l != nullptr)
        {
            VTEST_CHECK(l->type == 2);
            VTEST_CHECK(l->intensity > 2.4f && l->intensity < 2.6f);
            VTEST_CHECK(l->range > 14.9f && l->range < 15.1f);
        }
    }
}

VTEST(editor_undo_reparent)
{
    ved::Editor ed;
    vs::SceneManager scene("T");
    ed.BindScene(&scene);

    const vc::ObjectId a = ed.CreateObjectTracked("A");
    const vc::ObjectId b = ed.CreateObjectTracked("B");
    ed.Select(b);
    VTEST_CHECK(ed.ReparentSelectedTracked(a) == ved::EditorResult::Ok);

    // undo reparent → B volta a raiz
    VTEST_CHECK(ed.UndoStruct() == 1);
    if (vo::VObject* bo = scene.Find(b))
        VTEST_CHECK(bo->Parent() == nullptr);
    // redo
    VTEST_CHECK(ed.RedoStruct() == 1);
    if (vo::VObject* bo2 = scene.Find(b))
    {
        VTEST_CHECK(bo2->Parent() != nullptr);
        if (bo2->Parent()) VTEST_CHECK(bo2->Parent()->Id() == a);
    }
}

VTEST(editor_snap_valores)
{
    VTEST_CHECK_EQ(ved::Editor::SnapValue(1.27f, 0.5f), 1.5f);
    VTEST_CHECK_EQ(ved::Editor::SnapValue(1.24f, 0.5f), 1.0f);
    VTEST_CHECK_EQ(ved::Editor::SnapValue(3.7f, 0.25f), 3.75f);
    VTEST_CHECK_EQ(ved::Editor::SnapValue(2.0f, 0.0f), 2.0f); // step 0: off
}

int main()
{
    return vtest::RunAll("Editor");
}
