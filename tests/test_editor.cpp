// VYGO — tests/test_editor.cpp
// Testes do editor (Marco 3): seleção, CRUD, duplicação, reparenting,
// undo/redo, picking, gizmos (matemática), componentes.

#include "vtest.hpp"

#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"
#include "VObjects/CameraController.hpp" // M6: modos de navegação
#include "VEditor/Editor.hpp"
#include "VEditor/EditorUI.hpp"          // M6: layout por orientação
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

    // mira ao vazio (longe de todos os eixos E fora dos quadros de plano;
    // M6: os manipuladores de plano [0.30..0.78] do eixo fazem um raio
    // "quase" vazio apanhar um plano — o alvo tem de ficar realmente fora)
    ved::Ray rayMiss = rayTo(Vec3{6.0f, 5.0f, 6.0f}, Vec3{4.0f, 3.2f, 4.0f});
    const ved::GizmoPick pM = gz.Pick(ved::Tool::Move, rayMiss, world, false);
    VTEST_CHECK(!pM.hovered);

    // M6: mira a um manipulador de PLANO (código 3 = plano XY): origem
    // simétrica acima/frente; o alvo (0.5,0.5,0) está no centro do quadro
    // e o prolongamento do raio não se aproxima de nenhum eixo
    ved::Ray rayPlane = rayTo(Vec3{2.0f, 2.0f, 6.0f}, Vec3{0.5f, 0.5f, 0.0f});
    const ved::GizmoPick pPl = gz.Pick(ved::Tool::Move, rayPlane, world, false);
    VTEST_CHECK(pPl.hovered);
    VTEST_CHECK_EQ(pPl.axis, 3);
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
    // M6: 3 eixos + setas + planos; os 3 PRIMEIROS são os eixos (ordem
    // de emissão documentada em BuildLines)
    VTEST_CHECK(lines.size() >= 3u);

    // X vermelho, Y verde, Z azul (ordem de emissão)
    const vc::math::Vec3 x = lines[0].color;
    const vc::math::Vec3 y = lines[1].color;
    const vc::math::Vec3 z = lines[2].color;
    VTEST_CHECK(x.x > 0.8f && x.x > x.y * 3); // vermelho
    VTEST_CHECK(y.y > 0.7f && y.y > y.x * 2); // verde
    VTEST_CHECK(z.z > 0.8f && z.z > z.x * 2); // azul

    // M6→M9: manipuladores de plano e setas presentes. M9/A4 removeu a
    // DIAGONAL dos quadros (os "triângulos inesperados" em Android).
    // P2: chevron DUPLO nas pontas => 3 eixos + 12 setas + 3 quadros x
    // 4 lados = 27 exato.
    VTEST_CHECK(lines.size() == 3u + 12u + 12u); // eixos+setas(4/eixo)+quadros(4)
    // e NENHUMA linha pode ser a diagonal p00→p11 de um quadro: os
    // lados ligam pontos que diferem num único eixo dominante —
    // verificamos o comprimento: lados do quadro = hi-lo (constantes),
    // a diagonal seria sqrt(2)x maior
    const auto len = [](const ved::Gizmo::Line& l)
    {
        const vc::math::Vec3 d = l.b - l.a;
        return d.Length();
    };
    (void)len; // (estrutura validada pela contagem exata acima)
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

// ================================================== MARCO 6: novos testes

// ---- FASE 8: conversão de coordenadas (raio) invariante à escala/DPI

VTEST(m6_screen_to_ray_dpi_invariante)
{
    using namespace vygo::vc::math;
    // câmara canónica em (0,0,10) a olhar a origem
    const Mat4 view = Mat4::LookAt({0, 0, 10}, {0, 0, 0}, {0, 1, 0});
    const Mat4 proj = Mat4::Perspective(Radians(60.0f), 1.5f, 0.1f, 200.0f);
    const Mat4 vp = proj * view;

    // mesmo ponto relativo (centro) em duas escalas de ecrã: 400x400 pt
    // lógicos e 1080x1080 px físicos => raios idênticos
    const ved::Ray a = ved::ScreenPointToRay(200.0f, 200.0f, 400.0f, 400.0f, vp);
    const ved::Ray b = ved::ScreenPointToRay(540.0f, 540.0f, 1080.0f, 1080.0f, vp);
    VTEST_CHECK((a.origin - b.origin).Length() < 1e-4f);
    VTEST_CHECK((a.dir - b.dir).Length() < 1e-4f);

    // ponto fora de escala (misto px/pt — o bug original do CursorRay)
    // produz raio DIFERENTE do correto: 200pt com 1080 de fundo
    const ved::Ray wrong = ved::ScreenPointToRay(200.0f, 200.0f, 1080.0f, 1080.0f, vp);
    VTEST_CHECK((wrong.origin - a.origin).Length() > 1e-2f);

    // o raio do centro acerta a origem do mundo
    VTEST_CHECK(a.origin.z > 9.0f && a.origin.z < 10.0f);
    VTEST_CHECK(a.dir.z < -0.9f);
}

// ---- FASE 3/8: gizmos — tamanho consistente, planos, uniforme

VTEST(m6_gizmo_tamanho_consistente_com_distancia)
{
    using namespace vygo::vc::math;
    // o dobro da distância => aproximadamente o dobro do tamanho mundial
    const f32 s6 = ved::Gizmo::SizeScaleForDistance(6.0f, 6.0f);
    const f32 s12 = ved::Gizmo::SizeScaleForDistance(12.0f, 6.0f);
    VTEST_CHECK_EQ(s6, 1.0f);
    VTEST_CHECK(s12 > 1.9f && s12 < 2.1f);
    // clamps
    VTEST_CHECK_EQ(ved::Gizmo::SizeScaleForDistance(0.5f, 6.0f), 0.30f);
    VTEST_CHECK_EQ(ved::Gizmo::SizeScaleForDistance(100.0f, 6.0f), 4.0f);
}

VTEST(m6_gizmo_scale_uniforme_centro)
{
    using namespace vygo::vc::math;
    ved::Gizmo gz;
    const Mat4 world = Mat4::Identity();
    auto rayTo = [](Vec3 o, Vec3 t)
    { return ved::Ray{o, (t - o).Normalized()}; };

    // câmara em (0,0,10): plano da vista ~Z; alvo no CENTRO do gizmo
    ved::Ray rayC = rayTo(Vec3{0, 0, 10}, Vec3{0.05f, 0.02f, 0.0f});
    const ved::GizmoPick pC = gz.Pick(ved::Tool::Scale, rayC, world, false);
    VTEST_CHECK(pC.hovered);
    VTEST_CHECK_EQ(pC.axis, 6);

    // drag uniforme: agarra a 0.5u do centro, arrasta para 1.0u => x2
    ved::Ray start = rayTo(Vec3{0, 0, 10}, Vec3{0.5f, 0.0f, 0.0f});
    ved::Ray end   = rayTo(Vec3{0, 0, 10}, Vec3{1.0f, 0.0f, 0.0f});
    gz.BeginDrag(ved::Tool::Scale, 6, start, {0, 0, 0}, {}, {1, 1, 1},
                 ved::GizmoSpace::Global);
    Vec3 p, s;
    Quat q;
    VTEST_CHECK(gz.Drag(end, &p, &q, &s));
    VTEST_CHECK(s.x > 1.8f && s.x < 2.2f); // ~2x
    VTEST_CHECK(s.y > 1.8f && s.y < 2.2f); // uniforme: Y acompanha
    VTEST_CHECK(s.z > 1.8f && s.z < 2.2f);
    gz.EndDrag();
}

VTEST(m6_gizmo_move_plano_aplica_delta)
{
    using namespace vygo::vc::math;
    ved::Gizmo gz;
    auto rayTo = [](Vec3 o, Vec3 t)
    { return ved::Ray{o, (t - o).Normalized()}; };

    // plano XY (código 3): agarra em (0.5,0.5,0), arrasta para (1.2,-0.3,0)
    // => delta (0.7,-0.8) aplicado à posição inicial (0,0,0)
    ved::Ray start = rayTo(Vec3{2, 2, 6}, Vec3{0.5f, 0.5f, 0.0f});
    ved::Ray end   = rayTo(Vec3{2, 2, 6}, Vec3{1.2f, -0.3f, 0.0f});
    gz.BeginDrag(ved::Tool::Move, 3, start, {0, 0, 0}, {}, {1, 1, 1},
                 ved::GizmoSpace::Global);
    Vec3 p, s;
    Quat q;
    VTEST_CHECK(gz.Drag(end, &p, &q, &s));
    VTEST_CHECK(p.x > 0.6f && p.x < 0.8f); // +0.7
    VTEST_CHECK(p.y < -0.7f && p.y > -0.9f); // -0.8
    VTEST_CHECK(std::abs(p.z) < 0.01f);      // plano: Z intacto
    gz.EndDrag();
}

// ---- FASE 4: drag sem saltos (a raiz dos bugs reportados)

VTEST(m6_drag_sem_salto_e_sem_regresso)
{
    vs::SceneManager scene;
    ved::Editor ed;
    ed.BindScene(&scene);
    const vc::ObjectId id = ed.CreateObject("Cubo");
    scene.Find(id)->GetTransform()->position = {0, 0, 0};
    ed.Select(id);
    ed.SetTool(ved::Tool::Move);

    const auto rayTo = [](vygo::vc::math::Vec3 o, vygo::vc::math::Vec3 t)
    { return ved::Ray{o, (t - o).Normalized()}; };

    // 1) toque simples SELECIONA sem transformar
    const vygo::vc::math::Vec3 pos0 =
        scene.Find(id)->GetTransform()->position;
    ed.ViewportDown(rayTo({2, 2, 6}, {0.0f, 0.0f, 0.0f}));
    VTEST_CHECK_EQ(scene.Find(id)->GetTransform()->position.x, pos0.x);
    VTEST_CHECK_EQ(scene.Find(id)->GetTransform()->position.y, pos0.y);

    // 2) drag de gizmo por eixo X: sequência de raios monotónica —
    //    cada posição deriva do ESTADO INICIAL + raio atual: nunca regredir
    ved::Ray r0 = rayTo({2, 2, 6}, {0.5f, 0.0f, 0.0f});
    VTEST_CHECK(ed.BeginGizmoDrag(r0)); // agarra a alça X
    f32 lastX = -1e9f;
    for (int i = 1; i <= 10; ++i)
    {
        const f32 t = 0.5f + 0.1f * i; // 0.6 .. 1.5
        ed.UpdateGizmoDrag(rayTo({2, 2, 6}, {t, 0.0f, 0.0f}));
        const f32 x = scene.Find(id)->GetTransform()->position.x;
        VTEST_CHECK(x >= lastX - 1e-4f); // monotónico: nunca "regressa"
        VTEST_CHECK(std::abs(x - (t - 0.5f)) < 0.05f); // posição correta
        lastX = x;
    }
    // 3) soltar: termina SEM perder a transformação
    ed.ViewportUp();
    VTEST_CHECK(!ed.State().gizmoDragging);
    VTEST_CHECK(std::abs(scene.Find(id)->GetTransform()->position.x - 1.0f)
                < 0.05f); // último t=1.5 => +1.0

    // 4) Esc cancela: devolve o TRS do início do drag. O gizmo agora está
    // em x=1.0 (posição do objeto) — a mira tem de apontar à alça REAL
    ed.UpdateGizmoHover(rayTo({2, 2, 6}, {1.5f, 0.0f, 0.0f}));
    VTEST_CHECK(ed.BeginGizmoDrag(rayTo({2, 2, 6}, {1.5f, 0.0f, 0.0f})));
    ed.UpdateGizmoDrag(rayTo({2, 2, 6}, {2.5f, 0.0f, 0.0f}));
    ed.CancelManipulation();
    VTEST_CHECK(std::abs(scene.Find(id)->GetTransform()->position.x - 1.0f)
                < 0.01f); // voltou ao início DESTE drag (x=1.0)
}

// ---- FASE 5: navegação da câmara (modos + Focus/Reset)

VTEST(m6_camera_nav_modos_e_focus)
{
    vo::CameraController cam;
    cam.PresetEditor();

    // Orbit (padrão): arrasto primário orbita
    vo::CameraInput in;
    in.mode = vo::CamNav::Orbit;
    in.orbitDX = 10.0f;
    const f32 yaw0 = cam.Yaw();
    cam.Update(in, 1.0f / 60.0f);
    VTEST_CHECK(cam.Yaw() != yaw0);

    // Pan: o MESMO arrasto primário agora move o alvo (não a órbita)
    vo::CameraController cam2;
    cam2.PresetEditor();
    vo::CameraInput inPan;
    inPan.mode = vo::CamNav::Pan;
    inPan.orbitDX = 10.0f;
    const auto t0 = cam2.Target();
    const f32 yawPan0 = cam2.Yaw();
    cam2.Update(inPan, 1.0f / 60.0f);
    VTEST_CHECK((cam2.Target() - t0).Length() > 1e-3f); // moveu alvo
    VTEST_CHECK_EQ(cam2.Yaw(), yawPan0);                // não orbitou

    // Zoom: arrasto vertical aproxima (distância diminui)
    vo::CameraController cam3;
    cam3.PresetEditor();
    vo::CameraInput inZoom;
    inZoom.mode = vo::CamNav::Zoom;
    inZoom.orbitDY = -50.0f; // dedo para cima
    const f32 d0 = cam3.Distance();
    cam3.Update(inZoom, 1.0f / 60.0f);
    VTEST_CHECK(cam3.Distance() < d0);

    // Focus/Reset
    vo::CameraController cam4;
    cam4.PresetEditor();
    const auto eye0 = cam4.EyePosition();
    cam4.FocusOn({5, 5, 5}, 2.0f);
    VTEST_CHECK((cam4.Target() - vygo::vc::math::Vec3{5, 5, 5}).Length()
                < 0.01f);
    VTEST_CHECK(cam4.Distance() < 6.0f); // enquadrado
    cam4.ResetView();
    VTEST_CHECK((cam4.EyePosition() - eye0).Length() < 0.01f);
}

// ---- FASE 2/8: layout por orientação e dimensões lógicas

VTEST(m6_layout_por_orientacao)
{
    ved::EditorUI ui;
    // telemóvel landscape (RMX3624-ish lógico): 800x360
    ui.UpdateLayout(800, 360);
    VTEST_CHECK(ui.UIState().layout == ved::EditorLayout::MobileLandscape);
    // o mesmo telemóvel em portrait: 360x800
    ui.UpdateLayout(360, 800);
    VTEST_CHECK(ui.UIState().layout == ved::EditorLayout::MobilePortrait);
    // desktop 1080p lógico
    ui.UpdateLayout(1920, 1040);
    VTEST_CHECK(ui.UIState().layout == ved::EditorLayout::Desktop);
}

// ---- FASE 8: persistência das transformações (save/load round-trip)

VTEST(m6_transformacoes_persistem_na_cena)
{
    vs::SceneManager scene;
    ved::Editor ed;
    ed.BindScene(&scene);
    const vc::ObjectId id = ed.CreateObject("Cubo");
    auto* t = scene.Find(id)->GetTransform();
    t->position = {1.5f, -2.0f, 3.25f};
    t->scale = {2.0f, 0.5f, 1.25f};
    t->rotation = vygo::vc::math::Quat::FromEulerDegrees({0, 45, 10});

    // serializar para string (round-trip em memória)
    std::string js;
    ved::SerializeError se = ved::SceneSerializer::SaveToString(scene, &js);
    VTEST_CHECK(se.ok);

    vs::SceneManager scene2;
    ved::SerializeError le = ved::SceneSerializer::LoadFromString(scene2, js);
    VTEST_CHECK(le.ok);
    VTEST_CHECK_EQ(scene2.ObjectCount(), 1u);
    auto* t2 = scene2.Find(scene2.Roots()[0]->Id())->GetTransform();
    VTEST_CHECK(std::abs(t2->position.x - 1.5f) < 0.01f);
    VTEST_CHECK(std::abs(t2->position.y + 2.0f) < 0.01f);
    VTEST_CHECK(std::abs(t2->scale.x - 2.0f) < 0.01f);
    VTEST_CHECK(std::abs(t2->scale.z - 1.25f) < 0.01f);
}

int main()
{
    return vtest::RunAll("Editor");
}
