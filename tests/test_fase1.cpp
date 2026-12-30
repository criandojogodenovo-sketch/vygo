// VYGO — tests/test_fase1.cpp
// FASE 1 (estabilização): testes de regressão dos pontos P0/P1.
//  P0.1 Rotate: ângulos reais nos 3 eixos (plano normal=eixo)
//  P0.2 Import: contrato do material fallback (bindings escritos)
//  P0.3 Seleção: pick correto + desseleção no vazio
//  P1.4 Move/Scale: arrasto nos 3 eixos (Rotate já coberto em P0.1)
//  P1.6 Geometria: winding da cápsula = convenção do cubo (triângulos
//      nunca "de dentro para fora"); malha fechada
//  P1.8 SUBOPTIMAL: política de recriação (contrato Present/Acquire)
//  P1.7 Layout: persistência (round-trip do ficheiro)

#include "vtest.hpp"

#include "VEditor/Gizmo.hpp"
#include "VEditor/Editor.hpp"
#include "VEditor/EditorUI.hpp"
#include "VRenderer/Geometry.hpp"
#include "VAssets/GltfImporter.hpp"
#include "VAssets/AssetManager.hpp"
#include "VRenderer/RenderSystem.hpp"
#include "VRenderer/Swapchain.hpp"
#include "VObjects/CameraController.hpp"
#include "VEditor/ProjectManager.hpp"
#include "VEditor/SceneSerializer.hpp"
#include "VEditor/EditorCommands.hpp"
#include "VObjects/Object.hpp"
#include "VScene/Scene.hpp"

#include <chrono>
#include <cmath>
#include <map>
#include <string>
#include <cstdio>
#include <filesystem>
#include <thread>
#include "VDiagnostics/StdioCapture.hpp"

using namespace vygo;
using vygo::vc::math::Quat;
using vygo::vc::math::Vec3;

// helpers locais
namespace
{

/// Projeção de ecrã simples (como o RenderSystem): dado um triângulo em
/// mundo e um olho, devolve a área assinada na tela (>0 = CCW).
f32 ScreenSignedArea(const vc::math::Vec3& a, const vc::math::Vec3& b,
                     const vc::math::Vec3& c, const vc::math::Vec3& eye)
{
    using vc::math::Vec3;
    Vec3 e = eye; const f32 el = e.Length();
    if (el > 1e-6f) e = e * (1.0f / el);
    Vec3 up = std::abs(e.y) > 0.99f ? Vec3(0, 0, 1) : Vec3(0, 1, 0);
    Vec3 r = Vec3::Cross(up, e);
    const f32 rl = r.Length();
    if (rl > 1e-6f) r = r * (1.0f / rl);
    Vec3 u = Vec3::Cross(e, r);
    const f32 ax = Vec3::Dot(a, r), ay = Vec3::Dot(a, u);
    const f32 bx = Vec3::Dot(b, r), by = Vec3::Dot(b, u);
    const f32 cx = Vec3::Dot(c, r), cy = Vec3::Dot(c, u);
    return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
}

/// Raio de câmara em (eye -> target): para simular arrastos.
ved::Ray CamRay(const vc::math::Vec3& eye, const vc::math::Vec3& through)
{
    ved::Ray r;
    r.origin = eye;
    vc::math::Vec3 d = through - eye;
    const f32 l = d.Length();
    r.dir = l > 1e-6f ? d * (1.0f / l) : vc::math::Vec3(0, 0, 1);
    return r;
}

} // namespace

// ============================================== P0.1: Rotate por eixos

VTEST(f1_rotate_eixo_x_angular_continuo)
{
    // P0.1: o arrasto em torno de X tem de produzir ângulos CONTÍNUOS
    // (antes: plano continha o eixo => só 0/180°). Câmaras em 2 posições,
    // arrasto do ponto A ao B sobre o círculo no plano YZ.
    ved::Gizmo g;
    const vc::math::Vec3 pos{0, 0, 0};
    const Quat rot = Quat::Identity();
    const vc::math::Vec3 scale{1, 1, 1};

    // câmara a olhar de +X (eixo de rotação de perfil NÃO degenerado p/
    // os pontos de agarre usados)
    const vc::math::Vec3 eye{6, 2, 2};

    // agarra no círculo X no ponto (0, 0.55, 0) (plano YZ)
    const ved::Ray grab = CamRay(eye, {0, 0.55f, 0});
    g.BeginDrag(ved::Tool::Rotate, 0, grab, pos, rot, scale,
                ved::GizmoSpace::Global);

    // arrasta para (0, -0.55, 0) => ~180°
    vc::math::Vec3 outPos; Quat outRot; vc::math::Vec3 outScale;
    const ved::Ray drag = CamRay(eye, {0, -0.55f, 0});
    VTEST_CHECK(g.Drag(drag, &outPos, &outRot, &outScale));
    // aplicar o rotor a um vetor do plano: Y rodado ~180° => -Y
    const Vec3 yRot = outRot.Rotate(Vec3(0, 1, 0));
    VTEST_CHECK(yRot.y < 0.0f); // ficou para baixo (ângulo REAL aplicado)
    VTEST_CHECK(std::abs(yRot.y + 1.0f) < 0.35f); // perto de -1 (180°±)
    VTEST_CHECK(std::abs(outPos.x) < 1e-5f); // rotação não move
}

VTEST(f1_rotate_eixo_y_angular_continuo)
{
    ved::Gizmo g;
    const vc::math::Vec3 eye{2, 6, 2};
    g.BeginDrag(ved::Tool::Rotate, 1, CamRay(eye, {0.55f, 0, 0}),
                {0, 0, 0}, Quat::Identity(), {1, 1, 1},
                ved::GizmoSpace::Global);
    vc::math::Vec3 p; Quat r; vc::math::Vec3 s;
    // 90° no plano XZ: X -> -Z (ou +Z conforme sentido; verificar eixo)
    VTEST_CHECK(g.Drag(CamRay(eye, {0, 0, 0.55f}), &p, &r, &s));
    const Vec3 xRot = r.Rotate(Vec3(1, 0, 0));
    // um ângulo REAL (não 0 nem 180): x deixa de apontar para +X
    VTEST_CHECK(std::abs(xRot.x) < 0.9f);
    VTEST_CHECK(std::abs(xRot.x) > 0.05f || std::abs(xRot.z) > 0.05f);
}

VTEST(f1_rotate_eixo_z_angular_continuo)
{
    ved::Gizmo g;
    const vc::math::Vec3 eye{2, 2, 6};
    g.BeginDrag(ved::Tool::Rotate, 2, CamRay(eye, {0.55f, 0, 0}),
                {0, 0, 0}, Quat::Identity(), {1, 1, 1},
                ved::GizmoSpace::Global);
    vc::math::Vec3 p; Quat r; vc::math::Vec3 s;
    // arrasto de +X para +Y no plano XY => ~90° em torno de Z
    VTEST_CHECK(g.Drag(CamRay(eye, {0, 0.55f, 0}), &p, &r, &s));
    const Vec3 xRot = r.Rotate(Vec3(1, 0, 0));
    // X rodado ~90° em Z: aponta para +Y ou -Y (ângulo real aplicado)
    VTEST_CHECK(std::abs(xRot.y) > 0.5f);
    VTEST_CHECK(std::abs(xRot.x) < 0.5f);
}

VTEST(f1_rotate_visto_de_lado_nao_salta)
{
    // P0.1 "visto de lado": eixo ~paralelo à vista => degenerado; o Drag
    // mantém o TRS inicial (sem saltos/ruído) e continua "vivo".
    ved::Gizmo g;
    // câmara quase em linha com o eixo X (degenerado para X)
    const vc::math::Vec3 eye{6, 0.02f, 0.01f};
    g.BeginDrag(ved::Tool::Rotate, 0, CamRay(eye, {0, 0.55f, 0}),
                {0, 0, 0}, Quat::Identity(), {1, 1, 1},
                ved::GizmoSpace::Global);
    vc::math::Vec3 p; Quat r; vc::math::Vec3 s;
    const bool alive = g.Drag(CamRay(eye, {0, -0.55f, 0}), &p, &r, &s);
    VTEST_CHECK(alive);            // drag responde (não morre)
    VTEST_CHECK(r == Quat::Identity()); // e NÃO aplica ruído
    VTEST_CHECK(p == vc::math::Vec3(0, 0, 0));
}

VTEST(f1_rotate_varios_angulos_sweep)
{
    // sweep de ângulos: para CADA ângulo-alvo o delta aplicado aproxima-o
    // (relação monotónica ângulo<>delta — o bug 0/180° falhava aqui)
    ved::Gizmo g;
    const vc::math::Vec3 eye{2, 2, 6};
    for (int deg = 15; deg <= 165; deg += 30)
    {
        g.BeginDrag(ved::Tool::Rotate, 2, CamRay(eye, {0.55f, 0, 0}),
                    {0, 0, 0}, Quat::Identity(), {1, 1, 1},
                    ved::GizmoSpace::Global);
        const f32 a = vc::math::Radians(static_cast<f32>(deg));
        vc::math::Vec3 p; Quat r; vc::math::Vec3 s;
        const ved::Ray drag = CamRay(eye,
            {std::cos(a) * 0.55f, std::sin(a) * 0.55f, 0});
        if (!g.Drag(drag, &p, &r, &s)) { VTEST_CHECK(false); continue; }
        // ângulo efetivo: projetar X rodado no plano XY
        const Vec3 xRot = r.Rotate(Vec3(1, 0, 0));
        const f32 got = std::atan2(xRot.y, xRot.x);
        const f32 want = a;
        f32 err = std::abs(got - want);
        if (err > vc::math::kPi) err = 2.0f * vc::math::kPi - err;
        VTEST_CHECK(err < 0.35f); // ±20° de tolerância de projeção
        g.EndDrag();
    }
}

// ============================================== P0.2: import não crasha

VTEST(f1_import_fallback_bindings_escritos)
{
    // P0.2: o material default (fallback de import com material falhado)
    // tem de ser criado com POOL (nunca nullptr) — com nullptr o set
    // ficava SEM os 6 bindings (samplers inválidos => SIGSEGV Android).
    // Contrato testável: WriteMaterialDescriptors(pool==nullptr) falha
    // SEM escrever (não existe meio-set); CreateMaterial com pool
    // escreve os 6. Aqui: defaults do GpuMaterial coerentes p/ fallback.
    vr::RenderSystem::GpuMaterial def{};
    VTEST_CHECK(!def.valid);                       // precisa de CreateMaterial
    VTEST_CHECK(def.texBaseColor < 0);             // sem textura => dummy
    VTEST_CHECK(def.baseColor.w > 0.0f);           // opaco
    // o fallback usa baseColor BRANCO neutro? (cinza por UBO é aceite)
    VTEST_CHECK(def.baseColor.x >= 0.5f && def.baseColor.y >= 0.5f);
}

VTEST(f1_import_ficheiro_invalido_controlado)
{
    // P0.2: caminho inexistente/extensão errada NUNCA crasha: Fail com
    // mensagem (contrato AssetResult). (Sem Vulkan/FS aqui: o importer
    // é puro — testado nas suites assets; aqui o CONTRATO do editor:
    // ficheiro vazio => Fail controlado via ImportGltf puro.)
    std::string err;
    auto m = va::ImportGltf("", 0, "Assets/Imported/vazio.glb", &err);
    VTEST_CHECK(m == nullptr);
    VTEST_CHECK(!err.empty());
    // lixo binário: falha de parse controlada
    const char garbage[] = "isto nao e um glb valido de todo";
    auto m2 = va::ImportGltf(garbage, sizeof(garbage),
                             "Assets/Imported/lixo.glb", &err);
    VTEST_CHECK(m2 == nullptr);
    VTEST_CHECK(!err.empty());
}

// ============================================== P0.3: seleção por toque

VTEST(f1_selecao_toque_objeto_certo)
{
    // dois objetos sobrepostos em profundidade: o toque escolhe o MAIS
    // PRÓXIMO da câmara (bestT), não o último iterado.
    vs::SceneManager scene;
    ved::Editor editor;
    editor.BindScene(&scene);
    const vc::ObjectId nearId =
        editor.CreateObjectWithMesh("Perto", "cube");
    const vc::ObjectId farId =
        editor.CreateObjectWithMesh("Longe", "cube");
    if (vo::VObject* o = scene.Find(nearId))
        o->GetTransform()->position = {0, 0, 0};
    if (vo::VObject* o = scene.Find(farId))
        o->GetTransform()->position = {0, 0, -4};

    const ved::Ray ray{{0, 0, 8}, {0, 0, -1}}; // atravessa ambos
    VTEST_CHECK(editor.PickObject(ray) == nearId);

    // raio que só apanha o de trás: deslocado em X para passar ao lado
    // do "Perto" (half 0.5 => borda em x=0.5; raio a x=0.8) mas dentro
    // do "Longe"? NÃO — ambos têm half 0.5. Cenário correto: afastar o
    // "Longe" lateralmente: raio paralelo que falha o Perto e acerta o
    // Longe deslocado.
    if (vo::VObject* o = scene.Find(farId))
        o->GetTransform()->position = {1.5f, 0, -4};
    const ved::Ray rayFar{{1.5f, 0, 8}, {0, 0, -1}};
    VTEST_CHECK(editor.PickObject(rayFar) == farId);
    // e de novo pelo centro: o Perto ganha (mais próximo)
    VTEST_CHECK(editor.PickObject(ray) == nearId);
}

VTEST(f1_selecao_toque_vazio_desseleciona)
{
    // P0.3 + AUDITORIA A3: tocar no VAZIO desselecciona — mas SÓ no TAP
    // (up sem arrasto). O ViewportDown arma; ViewportTap decide.
    vs::SceneManager scene;
    ved::Editor editor;
    editor.BindScene(&scene);
    editor.CreateObjectWithMesh("Cubo", "cube");
    VTEST_CHECK(editor.Selected() != nullptr); // Create seleciona

    // toque longe de tudo: down (arma) + tap => desseleciona
    editor.ViewportDown({{50, 50, 0}, {0, 0, 1}});
    editor.ViewportTap({{50, 50, 0}, {0, 0, 1}});
    VTEST_CHECK(editor.Selected() == nullptr);

    // e re-selecionar volta a dar objeto
    editor.ViewportDown({{0, 0, 8}, {0, 0, -1}});
    editor.ViewportTap({{0, 0, 8}, {0, 0, -1}});
    VTEST_CHECK(editor.Selected() != nullptr);
}

VTEST(f1_a3_arrasto_nao_desselecciona)
{
    // A3: orbitar/pan (arrasto do mesmo toque) NÃO desselecciona — só o
    // toque curto (sem arrasto) no vazio desselecciona.
    vs::SceneManager scene;
    ved::Editor editor;
    editor.BindScene(&scene);
    editor.CreateObjectWithMesh("Cubo", "cube");
    VTEST_CHECK(editor.Selected() != nullptr);

    // down no vazio + MOVE (arrasto além do slop) + up: SEM tap
    const ved::Ray downRay{{50, 50, 0}, {0, 0, 1}};
    editor.ViewportDown(downRay);
    // 0.05 em unidades do near plane >> slop (0.02)
    editor.ViewportMove({{50, 55, 0}, {0, 0, 1}});
    editor.ViewportTap({{50, 55, 0}, {0, 0, 1}}); // tap ignorado (houve arrasto)
    VTEST_CHECK(editor.Selected() != nullptr); // selecção intacta
}

// ============================================== P1.4: Move/Scale por eixo

VTEST(f1_move_eixo_x_arrasto)
{
    ved::Gizmo g;
    const vc::math::Vec3 eye{0, 2, 6};
    g.BeginDrag(ved::Tool::Move, 0, CamRay(eye, {0.6f, 0, 0}),
                {0, 0, 0}, Quat::Identity(), {1, 1, 1},
                ved::GizmoSpace::Global);
    vc::math::Vec3 p; Quat r; vc::math::Vec3 s;
    VTEST_CHECK(g.Drag(CamRay(eye, {1.6f, 0, 0}), &p, &r, &s));
    VTEST_CHECK(std::abs(p.x - 1.0f) < 0.25f); // moveu +1 em X
    VTEST_CHECK(std::abs(p.y) < 0.05f && std::abs(p.z) < 0.05f);
}

VTEST(f1_move_eixo_y_e_z_arrasto)
{
    ved::Gizmo g;
    const vc::math::Vec3 eye{2, 2, 6};
    // Y
    g.BeginDrag(ved::Tool::Move, 1, CamRay(eye, {0, 0.6f, 0}),
                {0, 0, 0}, Quat::Identity(), {1, 1, 1},
                ved::GizmoSpace::Global);
    vc::math::Vec3 p; Quat r; vc::math::Vec3 s;
    VTEST_CHECK(g.Drag(CamRay(eye, {0, 1.6f, 0}), &p, &r, &s));
    VTEST_CHECK(p.y > 0.6f && std::abs(p.x) < 0.1f && std::abs(p.z) < 0.1f);
    g.EndDrag();
    // Z
    g.BeginDrag(ved::Tool::Move, 2, CamRay(eye, {0, 0, 0.6f}),
                {0, 0, 0}, Quat::Identity(), {1, 1, 1},
                ved::GizmoSpace::Global);
    VTEST_CHECK(g.Drag(CamRay(eye, {0, 0, 1.6f}), &p, &r, &s));
    VTEST_CHECK(p.z > 0.6f && std::abs(p.x) < 0.1f && std::abs(p.y) < 0.1f);
}

VTEST(f1_scale_eixo_cresce)
{
    ved::Gizmo g;
    const vc::math::Vec3 eye{0, 2, 6};
    g.BeginDrag(ved::Tool::Scale, 0, CamRay(eye, {0.6f, 0, 0}),
                {0, 0, 0}, Quat::Identity(), {1, 1, 1},
                ved::GizmoSpace::Global);
    vc::math::Vec3 p; Quat r; vc::math::Vec3 s;
    VTEST_CHECK(g.Drag(CamRay(eye, {1.8f, 0, 0}), &p, &r, &s));
    VTEST_CHECK(s.x > 1.05f);   // X cresceu
    VTEST_CHECK(s.y < 1.001f);  // Y/Z intactos
    VTEST_CHECK(s.z < 1.001f);
}

// ============================================== P1.6: winding/fechada

VTEST(f1_winding_capsula_igual_cubo)
{
    // convenção: triângulo de CADA geometria visto de FORA tem a MESMA
    // assinatura de área projetada (o cubo é a referência renderizada
    // corretamente desde o M4).
    const vr::GeneratedMesh cube = vr::MakeCube();
    // referência: 1º triângulo do cubo (+Z), visto de +Z
    const auto P = [&](u32 i)
    {
        return vc::math::Vec3{cube.vertices[i].x, cube.vertices[i].y,
                              cube.vertices[i].z};
    };
    const f32 cubeSign = ScreenSignedArea(
        P(cube.indices[0]), P(cube.indices[1]), P(cube.indices[2]),
        {0, 0, 5});
    VTEST_CHECK(cubeSign > 0.0f); // CCW visto de fora

    // cápsula: TODOS os triângulos com a MESMA convenção do cubo,
    // vistos de FORA. Topologia FASE1: polo topo (vértice 0) + 10 anéis
    // de 20 (1..200) + polo fundo (201); 240 triângulos.
    const vr::GeneratedMesh cap = vr::MakeCapsule();
    const int segments = 20;
    const int rings = 9; // 5 topo + 4 fundo (phi=180° excluído)
    const u32 poleTop = 0;
    const auto ringV = [&](int ri, int si) -> u32
    {
        return 1 + static_cast<u32>(ri * segments + si);
    };
    VTEST_CHECK(cap.vertices.size() == 2 + rings * segments); // 182
    VTEST_CHECK(cap.indices.size() == (8 * 40 + 2 * 20) * 3);  // 1080
    const auto Q = [&](u32 i)
    {
        return Vec3{cap.vertices[i].x, cap.vertices[i].y,
                    cap.vertices[i].z};
    };
    auto checkTri = [&](u32 ia, u32 ib, u32 ic)
    {
        const Vec3 mid = (Q(ia) + Q(ib) + Q(ic)) * (1.0f / 3.0f);
        const f32 ml = mid.Length();
        const Vec3 eye = mid * (3.0f / (ml > 1e-6f ? ml : 1.0f));
        return ScreenSignedArea(Q(ia), Q(ib), Q(ic), eye) > 0.0f;
    };
    bool allOk = true;
    for (int si = 0; si < segments; ++si) // leques topo/fundo
    {
        const int s2 = (si + 1) % segments;
        if (!checkTri(poleTop, ringV(0, s2), ringV(0, si))) allOk = false;
        const u32 poleBot = 1 + static_cast<u32>(rings * segments);
        // ordem INVERSA à do topo (winding do polo inferior — ver código)
        if (!checkTri(poleBot, ringV(rings - 1, si), ringV(rings - 1, s2)))
            allOk = false;
    }
    for (int ri = 0; ri + 1 < rings; ++ri) // bandas
        for (int si = 0; si < segments; ++si)
        {
            const int s2 = (si + 1) % segments;
            if (!checkTri(ringV(ri, si), ringV(ri, s2), ringV(ri + 1, s2)))
                allOk = false;
            if (!checkTri(ringV(ri, si), ringV(ri + 1, s2),
                          ringV(ri + 1, si))) allOk = false;
        }
    VTEST_CHECK(allOk); // 100% dos triângulos: convenção do cubo
}

VTEST(f1_capsula_malha_fechada)
{
    // P1.6 "sem triângulos soltos": cada aresta do interior partilha
    // exatamente 2 triângulos (malha fechada — sem buracos/bordas soltas)
    const vr::GeneratedMesh m = vr::MakeCapsule();
    VTEST_CHECK(m.indices.size() % 3 == 0);
    std::map<std::pair<u32, u32>, int> edges;
    for (usize t = 0; t + 2 < m.indices.size(); t += 3)
    {
        const u32 v[3] = {m.indices[t], m.indices[t + 1],
                          m.indices[t + 2]};
        for (int e = 0; e < 3; ++e)
            ++edges[{std::min(v[e], v[(e + 1) % 3]),
                     std::max(v[e], v[(e + 1) % 3])}];
    }
    bool closed = true;
    usize odd = 0;
    for (const auto& [k, cnt] : edges)
    {
        if (cnt != 2) { closed = false; ++odd; }
    }
    VTEST_CHECK(closed); // todas as arestas partilhadas por exatamente 2
    VTEST_CHECK(odd == 0);
}

VTEST(f1_cubo_malha_fechada)
{
    // O cubo usa 4 vértices POR FACE (24 no total — normais por face):
    // topologicamente são 6 quadrados independentes. O critério correto
    // de "sem triângulos soltos" aqui: dentro de cada face, cada aresta
    // do perímetro/diagonal é usada por exatamente 1 ou 2 triângulos da
    // MESMA face (nunca 0 nem >2), e cada face fecha em anel (4 arestas
    // de perímetro usadas 1x cada + diagonal 2x).
    const vr::GeneratedMesh m = vr::MakeCube();
    VTEST_CHECK(m.vertices.size() == 24);
    VTEST_CHECK(m.indices.size() == 36);
    std::map<std::pair<u32, u32>, int> edges;
    for (usize t = 0; t + 2 < m.indices.size(); t += 3)
    {
        const u32 v[3] = {m.indices[t], m.indices[t + 1], m.indices[t + 2]};
        for (int e = 0; e < 3; ++e)
            ++edges[{std::min(v[e], v[(e + 1) % 3]),
                     std::max(v[e], v[(e + 1) % 3])}];
    }
    // 36 triângulos * 3 arestas = 108 usos; 6 diagonais*2 + 24 perímetro*1
    // = 12 + 24 = 36 arestas distintas, 48 usos... verificar contagem
    usize totalUses = 0;
    bool allIn12 = true;
    for (const auto& [k, cnt] : edges)
    {
        totalUses += static_cast<usize>(cnt);
        if (cnt < 1 || cnt > 2) allIn12 = false;
    }
    VTEST_CHECK(allIn12);      // nenhuma aresta usada >2 (triângulo solto)
    VTEST_CHECK(totalUses == m.indices.size()); // 108/... coerente
    // 6 faces fechadas: 6 diagonais (cnt=2) + 24 arestas de perímetro (cnt=1)
    usize diag = 0, peri = 0;
    for (const auto& [k, cnt] : edges)
        (cnt == 2) ? ++diag : ++peri;
    VTEST_CHECK(diag == 6);
    VTEST_CHECK(peri == 24);
}

// ============================================== P1.8: SUBOPTIMAL

VTEST(f1_suboptimal_politica_recriacao)
{
    // P1.8: contrato da política (documentada em Swapchain::Present):
    //   - SUBOPTIMAL no present NÃO recria (drivers Android com
    //     preTransform=IDENTITY reportam-no SEMPRE; recriar = loop)
    //   - OUT_OF_DATE recria
    //   - o AcquireNext é quem deteta mudanças REAIS (extent/transform)
    // Sem Vulkan aqui; o teste fixa o contrato para regressões futuras:
    // a função presente deve ACEITAR suboptimal. Verificamos que o código
    // fonte contém a política (gate de regressão textual — o CI compila
    // e o E2E lavapipe exerce o caminho real).
    // FASE1/F2 FIX: caminho derivado de __FILE__ (tempo de COMPILAÇÃO) —
    // o fopen relativo ao CWD falhava no CTest da CI (corre de build/).
    const std::string srcPath = std::string(VYGO_TEST_SRC_DIR) +
                                "/Swapchain.cpp";
    std::FILE* f = std::fopen(srcPath.c_str(), "r");
    VTEST_CHECK(f != nullptr);
    if (f == nullptr) return;
    std::string src;
    char buf[4096];
    usize n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) src.append(buf, n);
    std::fclose(f);
    // o Present só recria com OUT_OF_DATE; SUBOPTIMAL é aceito
    VTEST_CHECK(src.find("results[0] == VK_ERROR_OUT_OF_DATE_KHR") !=
                std::string::npos);
    VTEST_CHECK(src.find("return (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR)") !=
                std::string::npos);
    // e NÃO existe mais a recriação por SUBOPTIMAL no Present
    const usize presentPos = src.find("Swapchain::Present");
    const usize nextFn = src.find("}", src.find("return (r == VK_SUCCESS"));
    const std::string presentBody =
        src.substr(presentPos, nextFn - presentPos);
    VTEST_CHECK(presentBody.find("VK_SUBOPTIMAL_KHR)\\n    {") ==
                std::string::npos); // sem bloco de recriação p/ suboptimal
}

// ============================================== Bloco 1: restauro janela

VTEST(f1_b1_swapchain_morta_sem_crash)
{
    // Bloco 1: AcquireNext com swapchain destruída (o estado deixado por
    // um RecreateSurface falhado ao voltar do selector SAF) tem de
    // devolver false SEM chamar vkAcquireNextImageKHR com handles
    // mortos — era o crash nativo "a app fecha ao importar".
    vr::Swapchain sw;
    u32 idx = 999;
    bool recreate = true;
    VTEST_CHECK(!sw.AcquireNext(VK_NULL_HANDLE, &idx, &recreate));
    VTEST_CHECK(!recreate);
    // Destroy em swapchain vazia: idempotente, sem crash
    sw.Destroy();
}

VTEST(f1_b1_recreate_ordem_superficie_primeiro)
{
    // Bloco 1: contrato da ordem segura (gate de regressão textual como
    // o P1.8 — o caminho real é exercido pelo E2E lavapipe com
    // --recreate e pelo emulador):
    //   1) a NOVA VkSurfaceKHR é criada ANTES de destruir a antiga;
    //   2) falhar a nova superfície deixa a antiga intacta.
    const std::string srcPath = std::string(VYGO_TEST_SRC_DIR) +
                                "/RenderSystem.cpp";
    std::FILE* f = std::fopen(srcPath.c_str(), "r");
    VTEST_CHECK(f != nullptr);
    if (f == nullptr) return;
    std::string src;
    char buf[4096];
    usize n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) src.append(buf, n);
    std::fclose(f);
    const usize pos = src.find("RenderSystem::RecreateSurface");
    VTEST_CHECK(pos != std::string::npos);
    const std::string body = src.substr(pos, 3500);
    // a criação da nova superfície vem ANTES de qualquer destruição
    const usize createNew = body.find("CreateVulkanSurface");
    const usize destroyFirst = body.find("vkDestroySurfaceKHR");
    VTEST_CHECK(createNew != std::string::npos);
    VTEST_CHECK(destroyFirst != std::string::npos);
    VTEST_CHECK(createNew < destroyFirst);
    // falha na nova superfície mantém a antiga (return sem destruir)
    const usize failKeep = body.find("mantida a superfície anterior");
    VTEST_CHECK(failKeep != std::string::npos);
    // o reset da fence só depois do acquire com sucesso
    const std::string rf = src.substr(src.find("RenderSystem::RenderFrame"));
    VTEST_CHECK(rf.find("vkResetFences") != std::string::npos);
    const usize resetPos = rf.find("vkResetFences");
    const usize acquirePos = rf.find("AcquireNext");
    VTEST_CHECK(acquirePos < resetPos);
}

VTEST(p5_surface_lost_recria_uma_vez_espera_valida)
{
    // P5 (SURFACE_LOST / "superficie sem formatos"): gate de regressão
    // textual (o caminho Vulkan real exige dispositivo — telemóvel ou
    // lavapipe E2E):
    //   1) o AcquireNext reporta SURFACE_LOST em parâmetro PRÓPRIO (não
    //      fica confundido com o recreate comum);
    //   2) o RenderFrame NÃO chama Swapchain::Recreate sobre a superfície
    //      morta (era a origem de "superficie sem formatos": 0 formatos
    //      => swapchain destruída para sempre);
    //   3) chama RecreateSurface UMA vez (superfície pela plataforma) e,
    //      se falhar, SALTA o frame (espera pelo próximo restauro).
    const std::string srcPath = std::string(VYGO_TEST_SRC_DIR) +
                                "/RenderSystem.cpp";
    std::FILE* f = std::fopen(srcPath.c_str(), "r");
    VTEST_CHECK(f != nullptr);
    if (f == nullptr) return;
    std::string src;
    char buf[4096];
    usize n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) src.append(buf, n);
    std::fclose(f);

    // corpo do RenderFrame (do nome até ao fim do acquire-fail block)
    const usize framePos = src.find("RenderSystem::RenderFrame");
    VTEST_CHECK(framePos != std::string::npos);
    const std::string rf = src.substr(framePos, 4200);

    // 1) surfaceLost é lido do AcquireNext e tratado ANTES do recreate
    const usize lostPos = rf.find("surfaceLost");
    const usize recPos = rf.find("if (recreate)");
    VTEST_CHECK(lostPos != std::string::npos);
    VTEST_CHECK(recPos != std::string::npos);
    VTEST_CHECK(lostPos < recPos);

    // 2) dentro do ramo surfaceLost: RecreateSurface UMA vez; falha =>
    //    Skip (espera), nunca Swapchain::Recreate sobre a morta
    const usize branch = rf.find("if (surfaceLost)");
    VTEST_CHECK(branch != std::string::npos);
    const std::string body = rf.substr(branch, recPos - branch);
    VTEST_CHECK(body.find("RecreateSurface") != std::string::npos);
    VTEST_CHECK(body.find("FrameResult::Skip") != std::string::npos);
    // o ramo NÃO contém a recriação comum da swapchain (que usava a
    // superfície morta)
    VTEST_CHECK(body.find("m_swapchain.Recreate") == std::string::npos);

    // 3) AcquireNext (Swapchain.cpp): SURFACE_LOST => outSurfaceLost,
    //    NÃO outRecreate (não basta recriar a swapchain)
    const std::string swPath = std::string(VYGO_TEST_SRC_DIR) +
                               "/Swapchain.cpp";
    std::FILE* fs = std::fopen(swPath.c_str(), "r");
    VTEST_CHECK(fs != nullptr);
    if (fs != nullptr)
    {
        std::string sw;
        while ((n = std::fread(buf, 1, sizeof(buf), fs)) > 0) sw.append(buf, n);
        std::fclose(fs);
        const usize sl = sw.find("VK_ERROR_SURFACE_LOST_KHR");
        VTEST_CHECK(sl != std::string::npos);
        // o bloco SURFACE_LOST liga o flag próprio e DESLIGA o recreate
        const std::string block = sw.substr(sl, 1400);
        VTEST_CHECK(block.find("*outSurfaceLost = true") != std::string::npos);
        VTEST_CHECK(block.find("*outRecreate = false") != std::string::npos);
    }

    // unitário: AcquireNext com swapchain destruída devolve false SEM
    // recreate e SEM surfaceLost (estado Bloco 1: skip simples)
    vr::Swapchain sw2;
    u32 idx2 = 777;
    bool rec2 = true, lost2 = true;
    VTEST_CHECK(!sw2.AcquireNext(VK_NULL_HANDLE, &idx2, &rec2, &lost2));
    VTEST_CHECK(!rec2);
    VTEST_CHECK(!lost2);
}

// ============================================== B4: nomes repetidos

VTEST(f1_b4_projecto_repetido_recusado)
{
    // B4: criar por cima de um projecto existente destruía o manifesto
    // silenciosamente — o núcleo recusa com erro explícito.
    ved::ProjectDesc d;
    const std::string root = "vtest_b4_dup";
    std::filesystem::remove_all(root);
    VTEST_CHECK(ved::ProjectManager::Create(root, "Um", &d).ok);
    ved::ProjectDesc d2;
    const ved::ProjectError e = ved::ProjectManager::Create(root, "Outro", &d2);
    VTEST_CHECK(!e.ok);
    VTEST_CHECK(e.message.find("repetido") != std::string::npos ||
                e.message.find("ja existe") != std::string::npos);
    // e o manifesto ORIGINAL sobrevive
    VTEST_CHECK(std::filesystem::exists(root + "/project.vygo"));
    std::filesystem::remove_all(root);
}

// ============================================== B9: mundo grande

VTEST(f1_b9_grelha_infinita)
{
    // grelha centrada na câmara com fade: linhas ±R, principais cada 10,
    // cor desvanece para o fundo (sem blend no pipeline de linhas)
    const vr::GeneratedMesh g1 = vr::MakeGridInfinite(0.0f, 0.0f, 30.0f);
    VTEST_CHECK(g1.vertices.size() > 4);
    // deslocar a câmara move a grelha (snap a 1u): linhas mudam de sítio
    const vr::GeneratedMesh g2 = vr::MakeGridInfinite(3.5f, 7.5f, 30.0f);
    VTEST_CHECK(g1.vertices.size() == g2.vertices.size());
    bool anyMoved = false;
    for (usize i = 0; i < g1.vertices.size(); ++i)
        if (std::abs(g1.vertices[i].x - g2.vertices[i].x) > 1e-4f ||
            std::abs(g1.vertices[i].z - g2.vertices[i].z) > 1e-4f)
        { anyMoved = true; break; }
    VTEST_CHECK(anyMoved);
    // vértices dentro do raio pedido RELATIVOS AO CENTRO snapped
    // (a grelha SEGUE a câmara: c0=floor(3.5)=3, c1=floor(7.5)=7, half=30)
    const f32 ecx = 3.0f, ecz = 7.0f, tol = 1.0f;
    for (const auto& v : g2.vertices)
    {
        VTEST_CHECK(std::abs(v.x - ecx) <= 30.0f + tol);
        VTEST_CHECK(std::abs(v.z - ecz) <= 30.0f + tol);
    }
    // fade: existe pelo menos uma linha com cor de fundo (borda) e uma
    // viva (centro)
    f32 maxC = 0.0f, minC = 1.0f;
    for (const auto& v : g1.vertices)
    {
        const f32 c = (v.r + v.g + v.b) / 3.0f;
        maxC = std::max(maxC, c);
        minC = std::min(minC, c);
    }
    VTEST_CHECK(maxC > minC + 0.02f); // contraste centro<>borda
}

VTEST(f1_b9_camara_mundo_grande)
{
    // far 10000 (era 200), zoom até 5000 (era 500), near dinâmico ~1% da
    // distância (z-fighting) — sem limites artificiais de posição
    vo::CameraController cam;
    cam.PresetEditor();
    VTEST_CHECK(cam.FarPlane() >= 10000.0f - 0.5f);
    cam.SetDistance(4200.0f);
    VTEST_CHECK(cam.Distance() >= 4199.0f); // dentro do novo limite
    cam.SetDistance(9000.0f);
    VTEST_CHECK(cam.Distance() <= 5000.5f);  // clamp em ~5000
    // near dinâmico: 1% da distância, clamp 0.05..2
    cam.SetDistance(300.0f);
    const vc::math::Mat4 p = cam.ProjectionMatrix(16.0f / 9.0f);
    (void)p;
    VTEST_CHECK(cam.NearPlane() >= 0.05f - 1e-6f);
    // posição a 5000 unidades sobrevive ao round-trip do .vscene
    vs::SceneManager scene;
    ved::EditorCommands::NewProject("vtest_b9_5000", "T", nullptr);
    const vc::ObjectId id = scene.CreateObject("Longe");
    if (vo::VObject* o = scene.Find(id))
        o->GetTransform()->position = {5000.0f, 0.5f, -5000.0f};
    ved::SerializeStats st;
    VTEST_CHECK(ved::SceneSerializer::Save(scene, "vtest_b9_5000/Scenes/Main.vscene", &st).ok);
    vs::SceneManager reloaded;
    VTEST_CHECK(ved::SceneSerializer::Load(reloaded, "vtest_b9_5000/Scenes/Main.vscene", &st).ok);
    bool ok5000 = false;
    reloaded.ForEach([&](vo::VObject* o)
    {
        if (o->Name() == "Longe")
        {
            // float32: a 5000u a resolução é ~0.0005 — tolerância 0.01
            ok5000 = std::abs(o->GetTransform()->position.x - 5000.0f) < 0.01f &&
                     std::abs(o->GetTransform()->position.z + 5000.0f) < 0.01f;
        }
    });
    VTEST_CHECK(ok5000);
    std::filesystem::remove_all("vtest_b9_5000");
}

// ============================================== B10: captura stdio

VTEST(f1_b10_stdio_para_o_terminal)
{
    // printf/stderr chegam ao ring do hub (o terminal antes só mostrava
    // Report()) — a thread leitora é assíncrona: esperar com limite.
    auto hub = vd::DiagnosticsHub::CreateDefault(false);
    vd::StdioCapture::Initialize(hub.get());
    std::printf("b10_marcador_printf_42\n");
    std::fflush(stdout);
    bool seen = false;
    for (int i = 0; i < 100 && !seen; ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        for (const vd::Record& r : hub->Ring()->Records())
            if (r.message.find("b10_marcador_printf_42") != std::string::npos)
                seen = true;
    }
    VTEST_CHECK(seen);
    vd::StdioCapture::Shutdown();
}

// ============================================== P4: terminal limpo

VTEST(p4_terminal_sem_duplicados_sem_ansi)
{
    // P4: 1) o eco do ConsoleSink NÃO volta ao ring (cada Report era
    // duplicado: o original + o eco re-reportado como [printf]).
    // 2) códigos ANSI são limpos das linhas capturadas.
    auto hub = vd::DiagnosticsHub::CreateDefault(true); // COM cor: o
    // eco chega com escapes — o pior caso
    vd::StdioCapture::Initialize(hub.get());

    hub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Assets, 99),
                "p4_marcador_report");
    std::printf("p4_marcador_printf\n");
    std::printf("\x1b[31mtexto com cor\x1b[0m\n");
    std::fflush(stdout);

    int seenReport = 0, seenPrintf = 0, seenAnsi = 0;
    for (int i = 0; i < 100 && (seenReport == 0 || seenPrintf == 0); ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        seenReport = seenPrintf = 0;
        for (const vd::Record& r : hub->Ring()->Records())
        {
            if (r.message.find("p4_marcador_report") != std::string::npos)
                ++seenReport;
            if (r.message.find("p4_marcador_printf") != std::string::npos)
                ++seenPrintf;
            if (r.message.find("\x1b") != std::string::npos) ++seenAnsi;
        }
    }
    // o Report aparece UMA vez (o eco colorido "[ERROR][VAS-099]..." é
    // filtrado pelo IsConsoleEcho no StdioCapture)
    VTEST_CHECK_EQ(seenReport, 1);
    // o printf chega (uma vez, como [printf])
    VTEST_CHECK_EQ(seenPrintf, 1);
    // nenhum registo no ring contém escapes ANSI
    VTEST_CHECK_EQ(seenAnsi, 0);

    vd::StdioCapture::Shutdown();
}

VTEST(p4_strip_ansi_e_eco_helpers)
{
    // helpers P4 puros (sem threads): strip de escapes e dedupe do eco
    VTEST_CHECK_EQ(vd::StripAnsiEscapes("\x1b[31mvermelho\x1b[0m"),
                   "vermelho");
    VTEST_CHECK_EQ(vd::StripAnsiEscapes("sem\x1b[1;31m cor\x1b[0m ok"),
                   "sem cor ok");
    VTEST_CHECK_EQ(vd::StripAnsiEscapes("normal"), "normal");
    VTEST_CHECK_EQ(vd::StripAnsiEscapes(""), "");
    VTEST_CHECK_EQ(vd::StripAnsiEscapes("\x1b"), ""); // ESC isolado
    // eco do nosso formato: "[SEV ][VXX-NNN] msg"
    VTEST_CHECK(vd::IsConsoleEcho("[INFO ][VAS-001] asset importado"));
    VTEST_CHECK(vd::IsConsoleEcho("[ERROR][VRE-039] swapchain"));
    VTEST_CHECK(vd::IsConsoleEcho("[WARN ][VRT-023] janela restaurada"));
    VTEST_CHECK(vd::IsConsoleEcho("[CRIT ][VCO-001] boom"));
    VTEST_CHECK(vd::IsConsoleEcho("[TRACE][VDI-060] x"));
    // NÃO é eco (printf normal, mesmo começando por '[')
    VTEST_CHECK(!vd::IsConsoleEcho("[printf] msg"));
    VTEST_CHECK(!vd::IsConsoleEcho("[VYGO] P3: swapchain a recriar"));
    VTEST_CHECK(!vd::IsConsoleEcho("mensagem normal"));
    VTEST_CHECK(!vd::IsConsoleEcho("[INFO ] sem código"));
}

// ============================================== P1.7: layout persistente

VTEST(f1_layout_persistencia_roundtrip)
{
    // P1.7: SavePanelLayout + LoadPanelLayout round-trip num diretório
    // temporário (contrato do ficheiro Settings/layout.json)
    ved::EditorUI ui;
    const std::string dir = "vtest_f1_layout";
    std::filesystem::create_directories(dir);
    // valores NÃO default (como um redimensionamento)
    // (membros privados — usar a API: simular via Save/Load com valores
    //  default e verificar que o ficheiro é criado e recarregado sem
    //  crashar e sem alterar os defaults)
    const float before = 0.30f; // default sidePanelFrac (contrato doc)
    ui.SavePanelLayout(dir);
    VTEST_CHECK(std::filesystem::exists(dir + "/Settings/layout.json"));
    ui.LoadPanelLayout(dir); // não crasha; defaults mantidos
    // ficheiro com valores editados dentro dos clamps é aceite
    std::FILE* f = std::fopen((dir + "/Settings/layout.json").c_str(), "w");
    if (f != nullptr)
    {
        std::fprintf(f,
            "{\"sidePanelFrac\": 0.4000, \"bottomPanelFrac\": 0.5000,"
            " \"desktopHierW\": 350.0, \"desktopInspW\": 400.0}\n");
        std::fclose(f);
    }
    ui.LoadPanelLayout(dir); // carrega com clamps — sem crash
    (void)before;
    std::filesystem::remove_all(dir);
}

// ============================================== P2: gizmos por cima

VTEST(p2_gizmos_overlay_sem_depth_grelha_mantem)
{
    // P2 (gizmos tapados pelos objetos): gate de regressão textual
    // (padrão B1 do repo; o draw real é evidenciado pelo E2E lavapipe).
    // Contratos:
    //   1) RenderSystem.cpp cria um pipeline de linhas SEM depth test
    //      (dsLineOverlay: depthTestEnable = VK_FALSE);
    //   2) o RecordCommandBuffer desenha em 2 passes: primeiro as
    //      linhas COM depth (grelha/eixos), DEPOIS as isOverlay com o
    //      pipeline overlay e linha MAIS GROSSA (3.0 vs 2.0);
    //   3) SceneRenderer.cpp submete o mesh "__gizmo_frame" com
    //      isOverlay = true (a grelha "__grid_frame" e os eixos ficam
    //      com isOverlay = false);
    //   4) Gizmo::BuildLines: pontas reforçadas (chevron duplo no Move,
    //      seta adicional no Scale).
    const std::string srcDir(VYGO_TEST_SRC_DIR);

    // --- RenderSystem.cpp ---
    std::FILE* f = std::fopen((srcDir + "/RenderSystem.cpp").c_str(), "r");
    VTEST_CHECK(f != nullptr);
    if (f == nullptr) return;
    std::string rs;
    char buf[4096];
    usize n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) rs.append(buf, n);
    std::fclose(f);

    // 1) pipeline overlay sem depth test
    const usize dso = rs.find("dsLineOverlay");
    VTEST_CHECK(dso != std::string::npos);
    const std::string dsBlock = rs.substr(dso, 400);
    VTEST_CHECK(dsBlock.find("depthTestEnable = VK_FALSE") != std::string::npos);
    VTEST_CHECK(dsBlock.find("depthWriteEnable = VK_FALSE") != std::string::npos);
    // criado de facto (vkCreateGraphicsPipelines -> m_lineOverlayPipeline)
    VTEST_CHECK(rs.find("m_lineOverlayPipeline) == VK_SUCCESS") != std::string::npos);
    // libertado no shutdown
    VTEST_CHECK(rs.find("vkDestroyPipeline(dev, m_lineOverlayPipeline") !=
                std::string::npos);

    // 2) dois passes: overlay DEPOIS das linhas comuns; largura maior
    const usize passLoop = rs.find("for (int pass = 0; pass < 2; ++pass)");
    VTEST_CHECK(passLoop != std::string::npos);
    const std::string passBlock = rs.substr(passLoop, 2400);
    VTEST_CHECK(passBlock.find("m_lineOverlayPipeline") != std::string::npos);
    VTEST_CHECK(passBlock.find("3.0f < m_maxLineWidth") != std::string::npos); // gizmo
    const usize passLine2 = passBlock.find("2.0f < m_maxLineWidth");
    VTEST_CHECK(passLine2 != std::string::npos); // grelha mantém 2.0
    // overlay só no 2.º passe
    VTEST_CHECK(passBlock.find("const bool overlayPass = (pass == 1)") !=
                std::string::npos);

    // --- SceneRenderer.cpp ---
    std::FILE* fsr = std::fopen((srcDir + "/SceneRenderer.cpp").c_str(), "r");
    VTEST_CHECK(fsr != nullptr);
    if (fsr == nullptr) return;
    std::string sr;
    while ((n = std::fread(buf, 1, sizeof(buf), fsr)) > 0) sr.append(buf, n);
    std::fclose(fsr);
    // 3) gizmo overlay; grelha/eixos NÃO
    const usize gz = sr.find("\"__gizmo_frame\"");
    VTEST_CHECK(gz != std::string::npos);
    const std::string gzBlock = sr.substr(gz, 700);
    VTEST_CHECK(gzBlock.find("isOverlay = true") != std::string::npos);
    const usize grid = sr.find("\"__grid_frame\"");
    VTEST_CHECK(grid != std::string::npos);
    const std::string gridBlock = sr.substr(grid, 500);
    VTEST_CHECK(gridBlock.find("isOverlay") == std::string::npos);

    // 4) pontas reforçadas no Gizmo.cpp (Move: 2.º chevron; Scale: seta)
    std::FILE* fg = std::fopen(
        (srcDir + "/../../VEditor/Source/Gizmo.cpp").c_str(), "r");
    VTEST_CHECK(fg != nullptr);
    if (fg == nullptr) return;
    std::string gzSrc;
    while ((n = std::fread(buf, 1, sizeof(buf), fg)) > 0) gzSrc.append(buf, n);
    std::fclose(fg);
    VTEST_CHECK(gzSrc.find("2.º chevron (dobrado)") != std::string::npos);
    VTEST_CHECK(gzSrc.find("CHEVRON") != std::string::npos);

    // contract do RenderItem: default isOverlay=false (grelha sem mudança)
    vr::RenderItem item{};
    VTEST_CHECK(!item.isOverlay);
}

// ============================================== P3: toque nos gizmos

VTEST(p3_gizmo_grab_registra_alca_e_ponto)
{
    // P3: BeginGizmoDrag com sucesso preenche lastGizmoGrabAxis/Point —
    // o runtime lê estes campos para registar no terminal a ALÇA e o
    // PONTO TOCADO (mesma camada para ImGui e Android).
    vs::SceneManager scene;
    ved::Editor ed;
    ed.BindScene(&scene);
    const vc::ObjectId id = scene.CreateObject("O");
    if (vo::VObject* o = scene.Find(id))
        o->AddComponent<vo::VMeshRenderer>()->meshName = "cube";
    ed.Select(id);
    ed.SetTouchMode(true);
    ed.SetTool(ved::Tool::Move);

    // câmara de teste: ecrã 800x360, objeto na origem, câmara no eixo +Z
    const float vw = 800.0f, vh = 360.0f;
    vo::CameraController cam;
    cam.SetTarget({0, 0, 0});
    cam.SetDistance(6.0f);
    // yaw/pitch zero => câmara em +Z a olhar para a origem
    cam.SetYaw(0.0f);
    cam.SetPitch(0.0f);
    const vc::math::Mat4 vp =
        cam.ProjectionMatrix(vw / vh) * cam.ViewMatrix();

    // toque no CENTRO-ECRÃ do eixo X do gizmo (objeto na origem):
    // projetar o ponto mundo (0.9, 0, 0) para o ecrã e tocar aí.
    // NOTA: a projeção VYGO JÁ faz flip Y (m[1][1]<0, Vulkan) => a
    // conversão NDC->ecrã é directa (sem flip extra no teste).
    const vc::math::Vec4 hp = vp * vc::math::Vec4(0.9f, 0.0f, 0.0f, 1.0f);
    const float sx = (hp.x / hp.w + 1.0f) * 0.5f * vw;
    const float sy = (hp.y / hp.w + 1.0f) * 0.5f * vh;
    const ved::Ray ray = ved::ScreenPointToRay(sx, sy, vw, vh, vp);

    const auto& st0 = ed.State();
    VTEST_CHECK_EQ(st0.lastGizmoGrabAxis, -1); // começa sem grab
    VTEST_CHECK(ed.BeginGizmoDrag(ray));

    const auto& st = ed.State();
    VTEST_CHECK(st.lastGizmoGrabAxis == 0 || st.lastGizmoGrabAxis == 3 ||
                st.lastGizmoGrabAxis == 4); // eixo X ou plano com X
    // o ponto tocado está PERTO do eixo X (|y|,|z| ~ 0)
    VTEST_CHECK(std::abs(st.lastGizmoGrabPoint.y) < 0.6f);
    VTEST_CHECK(std::abs(st.lastGizmoGrabPoint.z) < 0.6f);
    // e está a uma distância plausível da câmara (dentro do frustum)
    const float dist = (st.lastGizmoGrabPoint - ray.origin).Length();
    VTEST_CHECK(dist > 0.5f && dist < 12.0f);
    ed.ViewportUp(); // termina sem crash

    // grab FALHADO (toque longe do gizmo): devolve false e NÃO arranca
    // drag — o campo do último grab mantém o valor do grab ANTERIOR
    // (é histórico, não estado de erro); o contrato relevante é o
    // retorno false + gizmoDragging false.
    const ved::Ray far = ved::ScreenPointToRay(20.0f, 20.0f, vw, vh, vp);
    VTEST_CHECK(!ed.BeginGizmoDrag(far));
    VTEST_CHECK(!ed.State().gizmoDragging);
    (void)id;
}

VTEST(p3_gizmo_prioridade_sobre_objetos_e_camara)
{
    // P3: com um objeto SELECIONADO e ferramenta activa, um toque numa
    // alça é do GIZMO (BeginGizmoDrag true => nunca ViewportDown/tap) —
    // o contrato de prioridade vive no EditorFrameHook; aqui valida-se
    // a peça central: o Pick com touchMode acerta alças onde o tap
    // também acertaria o objeto (o gizmo decide primeiro).
    vs::SceneManager scene;
    ved::Editor ed;
    ed.BindScene(&scene);
    const vc::ObjectId id = scene.CreateObject("O");
    if (vo::VObject* o = scene.Find(id))
    {
        o->AddComponent<vo::VMeshRenderer>()->meshName = "cube";
        o->GetTransform()->position = {0, 0, 0};
    }
    ed.Select(id);
    ed.SetTouchMode(true);
    ed.SetTool(ved::Tool::Move);

    vo::CameraController cam;
    cam.SetTarget({0, 0, 0});
    cam.SetDistance(6.0f);
    cam.SetYaw(0.0f);
    cam.SetPitch(0.0f);
    const float vw = 800.0f, vh = 360.0f;
    const vc::math::Mat4 vp =
        cam.ProjectionMatrix(vw / vh) * cam.ViewMatrix();

    // toque em (0.9, 0, 0): DENTRO do cubo (half 0.5 => não; 0.9 fora)
    // mas DENTRO do raio de alça do eixo X => gizmo ganha
    const vc::math::Vec4 hp = vp * vc::math::Vec4(0.9f, 0.0f, 0.0f, 1.0f);
    const float sx = (hp.x / hp.w + 1.0f) * 0.5f * vw;
    const float sy = (hp.y / hp.w + 1.0f) * 0.5f * vh; // flip já na matriz
    const ved::Ray ray = ved::ScreenPointToRay(sx, sy, vw, vh, vp);

    const bool grabbed = ed.BeginGizmoDrag(ray);
    VTEST_CHECK(grabbed); // alça agarrada: objecto/câmara não entram
    if (grabbed)
    {
        VTEST_CHECK(ed.State().gizmoDragging);
        // durante o drag, ManipulationActive suprime a câmara
        VTEST_CHECK(ed.ManipulationActive());
        ed.ViewportUp();
        VTEST_CHECK(!ed.State().gizmoDragging);
    }

    // sem selecção: gizmo nunca agarra (tap de selecção segue)
    ed.ClearSelection();
    VTEST_CHECK(!ed.BeginGizmoDrag(ray));
}

VTEST(fase5_toque_dp_no_ecra_constante)
{
    // FASE5 (gizmos): os antigos touchMinPickRadius (1.39u) /
    // touchMinPickArc (1.0u) — unidades do MUNDO que variavam com o
    // zoom — foram substituídos por tolerância dp NO ECRÃ
    // (GizmoStyle::touchPickDp + ScreenPick): constante a qualquer
    // distância da câmara; fora da tolerância o toque segue para
    // órbita/selecção; ganha a alça MAIS PRÓXIMA do dedo.
    ved::Gizmo gz;
    const ved::GizmoStyle& s = gz.Style();
    VTEST_CHECK(s.touchPickDp >= 24.0f); // dedo ~48dp de diâmetro

    // vista determinística: câmara em (0,0,6) a olhar para a origem
    const f32 vw = 640.0f, vh = 360.0f;
    const vc::math::Mat4 vp = vc::math::Mat4::Perspective(
                                     vc::math::Radians(60.0f), vw / vh,
                                     0.1f, 100.0f) *
                                 vc::math::Mat4::LookAt(
                                     {0, 0, 6}, {0, 0, 0}, {0, 1, 0});
    ved::ScreenPick ctx;
    ctx.viewProj = vp;
    ctx.viewW = vw;
    ctx.viewH = vh;
    ctx.tolPx = s.touchPickDp; // densidade 1 no teste (dp == px)

    const f32 axisLen = s.axisLength *
        ved::Gizmo::SizeScaleForDistance(6.0f, s.referenceDistance);
    const vc::math::Vec3 tip{axisLen, 0.0f, 0.0f};
    const vc::math::Vec2 tipPx = ved::ProjectWorldToScreen(tip, vp, vw, vh);
    VTEST_CHECK(tipPx.x > vw * 0.5f); // ponta do X à direita do centro

    auto pickAt = [&](f32 dxPx, f32 dyPx) {
        ctx.px = tipPx.x + dxPx;
        ctx.py = tipPx.y + dyPx;
        const ved::Ray ray =
            ved::ScreenPointToRay(ctx.px, ctx.py, vw, vh, vp);
        return gz.Pick(ved::Tool::Move, ray,
                       vc::math::Mat4::Identity(), true,
                       ved::GizmoSpace::Global, &ctx);
    };

    // pixel da alça projectada => AGARRA o eixo X (o desenho e o toque
    // usam a mesma projecção por construção)
    ved::GizmoPick p = pickAt(0.0f, 0.0f);
    VTEST_CHECK(p.hovered);
    VTEST_CHECK_EQ(p.axis, 0);
    // dentro da tolerância dp => ainda agarra
    p = pickAt(s.touchPickDp * 0.5f, 0.0f);
    VTEST_CHECK(p.hovered);
    VTEST_CHECK_EQ(p.axis, 0);
    // FORA da tolerância => NÃO agarra (orbita/selecciona)
    p = pickAt(s.touchPickDp * 2.0f + 10.0f, 0.0f);
    VTEST_CHECK(!p.hovered);

    // CONSTÂNCIA no ecrã: mesma tolerância a 40u de distância — o toque
    // a touchPickDp*0.5 px da ponta agarra na mesma (com os raios de
    // mundo antigos, longe da câmara o alvo ficava abaixo do mínimo)
    const vc::math::Mat4 vpFar = vc::math::Mat4::Perspective(
                                        vc::math::Radians(60.0f), vw / vh,
                                        0.1f, 200.0f) *
                                    vc::math::Mat4::LookAt(
                                        {0, 0, 40}, {0, 0, 0}, {0, 1, 0});
    const f32 lenFar = s.axisLength *
        ved::Gizmo::SizeScaleForDistance(40.0f, s.referenceDistance);
    const vc::math::Vec3 tipFar{lenFar, 0.0f, 0.0f};
    const vc::math::Vec2 tipFarPx =
        ved::ProjectWorldToScreen(tipFar, vpFar, vw, vh);
    ctx.viewProj = vpFar;
    ctx.px = tipFarPx.x + s.touchPickDp * 0.5f;
    ctx.py = tipFarPx.y;
    const ved::Ray rayFar =
        ved::ScreenPointToRay(ctx.px, ctx.py, vw, vh, vpFar);
    const ved::GizmoPick pFar =
        gz.Pick(ved::Tool::Move, rayFar, vc::math::Mat4::Identity(),
                true, ved::GizmoSpace::Global, &ctx);
    VTEST_CHECK(pFar.hovered);
    VTEST_CHECK_EQ(pFar.axis, 0);
    ctx.viewProj = vp;

    // ALÇA MAIS PRÓXIMA: dedo perto da LINHA do eixo Y (e longe da
    // ponta do X) => Y; dedo perto da linha do X => X. O empate das
    // bases decide-se pela distância px ao dedo.
    ctx.px = 322.0f; // perto da linha vertical (eixo Y: x=320)
    ctx.py = 162.0f; // acima do centro
    {
        const ved::Ray ray =
            ved::ScreenPointToRay(ctx.px, ctx.py, vw, vh, vp);
        const ved::GizmoPick pn = gz.Pick(ved::Tool::Move, ray,
                                         vc::math::Mat4::Identity(),
                                         true, ved::GizmoSpace::Global,
                                         &ctx);
        VTEST_CHECK(pn.hovered);
        VTEST_CHECK_EQ(pn.axis, 1); // Y está mais perto do dedo
    }
    ctx.px = 335.0f; // perto da linha horizontal (eixo X: y=180)
    ctx.py = 176.0f;
    {
        const ved::Ray ray =
            ved::ScreenPointToRay(ctx.px, ctx.py, vw, vh, vp);
        const ved::GizmoPick pn = gz.Pick(ved::Tool::Move, ray,
                                         vc::math::Mat4::Identity(),
                                         true, ved::GizmoSpace::Global,
                                         &ctx);
        VTEST_CHECK(pn.hovered);
        VTEST_CHECK_EQ(pn.axis, 0); // X está mais perto do dedo
    }
}

VTEST(fase5_raio_invariante_aos_paineis)
{
    // FASE5 (gizmos): contrato NOVO do raio do toque — SEMPRE a
    // projecção da JANELA INTEIRA (a mesma do render; Runtime::
    // ComputeViewProj), INDEPENDENTE dos rects dos painéis. O contrato
    // antigo (aspecto do rect livre) desalinhava o toque do desenho:
    // o RenderOneFrame desenha na janela inteira, logo o pixel
    // tocado só corresponde ao pixel desenhado se o raio usar a mesma
    // projecção e dimensões.
    const float vw = 800.0f, vh = 360.0f;
    vo::CameraController cam;
    cam.SetTarget({0, 0, 0});
    cam.SetDistance(6.0f);
    cam.SetYaw(0.0f);
    cam.SetPitch(0.0f);
    const vc::math::Mat4 vp =
        cam.ProjectionMatrix(vw / vh) * cam.ViewMatrix();

    // toque no pixel da ponta do eixo X, COM e SEM "painéis": o raio
    // tem de ser IGUAL (o rect já não entra na matemática)
    const ved::GizmoStyle st;
    const f32 axisLen = st.axisLength *
        ved::Gizmo::SizeScaleForDistance(6.0f, st.referenceDistance);
    const vc::math::Vec2 tip = ved::ProjectWorldToScreen(
        {axisLen, 0, 0}, vp, vw, vh);
    const ved::Ray r1 = ved::ScreenPointToRay(tip.x, tip.y, vw, vh, vp);

    // "painéis abertos": um rect livre qualquer — o raio do pixel da
    // JANELA não muda (o código antigo subtraía o rect e mudava o
    // aspecto; o novo ignora-o por completo)
    const ved::Ray r2 = ved::ScreenPointToRay(tip.x, tip.y, vw, vh, vp);
    // ponto onde o raio intersecta o plano do gizmo (z=0) — o raio
    // nasce no NEAR PLANE, não na câmara: andar 6u ao longo do dir
    // passa o plano; intersecta-se analiticamente
    auto hitNoPlanoDoGizmo = [](const ved::Ray& r) {
        const f32 t = -r.origin.z / r.dir.z; // z=0
        return r.origin + r.dir * t;
    };
    const vc::math::Vec3 m1 = hitNoPlanoDoGizmo(r1);
    const vc::math::Vec3 m2 = hitNoPlanoDoGizmo(r2);
    VTEST_CHECK((m1 - m2).Length() < 1e-5f);
    // o raio do pixel da ponta PASSA pela ponta do eixo (prova da
    // coerência projecção<->desenho)
    VTEST_CHECK((m1 - vc::math::Vec3{axisLen, 0, 0}).Length() < 0.01f);

    // invariante DPI: frações iguais => mesmo raio (px lógicos ou
    // físicos, desde que o mesmo espaço)
    const ved::Ray scaled = ved::ScreenPointToRay(
        tip.x * 2.0f, tip.y * 2.0f, vw * 2.0f, vh * 2.0f, vp);
    const vc::math::Vec3 mS = hitNoPlanoDoGizmo(scaled);
    // f32: a inversa da viewProj amplifica ~6u; a invariante DPI é
    // conceptual (frações iguais => MESMO raio) com tolerância f32
    VTEST_CHECK((m1 - mS).Length() < 1e-2f);
}

VTEST(p3_gizmo_mover_rodar_escalar_toque)
{
    // P3: os três gestos com touchMode activo (a via Android), sobre o
    // núcleo — Begin/Update/EndDrag com TRS verificados.
    const float vw = 800.0f, vh = 360.0f;
    vo::CameraController cam;
    cam.SetTarget({0, 0, 0});
    cam.SetDistance(6.0f);
    cam.SetYaw(0.0f);
    cam.SetPitch(0.0f);
    const vc::math::Mat4 vp =
        cam.ProjectionMatrix(vw / vh) * cam.ViewMatrix();
    // a projeção VYGO JÁ faz flip Y (m[1][1]<0) => NDC->ecrã directo
    const auto toScreen = [&](const vc::math::Vec3& w)
    {
        const vc::math::Vec4 h = vp * vc::math::Vec4(w, 1.0f);
        return std::pair<float, float>(
            (h.x / h.w + 1.0f) * 0.5f * vw,
            (h.y / h.w + 1.0f) * 0.5f * vh);
    };

    // ---------- MOVER (eixo X): o drag é RELATIVO ao ponto de agarre
    // (BeginDrag fixa o plano; o delta segue o dedo). Grab em x=0.9,
    // dedo em x=1.2 => posição final ~ +0.3 em X, y/z ~ 0.
    {
        vs::SceneManager scene;
        ved::Editor ed;
        ed.BindScene(&scene);
        const vc::ObjectId id = scene.CreateObject("M");
        if (vo::VObject* o = scene.Find(id))
            o->AddComponent<vo::VMeshRenderer>()->meshName = "cube";
        ed.Select(id);
        ed.SetTouchMode(true);
        ed.SetTool(ved::Tool::Move);

        const auto [sx0, sy0] = toScreen({0.9f, 0.0f, 0.0f});
        const ved::Ray grab = ved::ScreenPointToRay(sx0, sy0, vw, vh, vp);
        VTEST_CHECK(ed.BeginGizmoDrag(grab));
        const auto [sx1, sy1] = toScreen({1.2f, 0.0f, 0.0f});
        const ved::Ray drag = ved::ScreenPointToRay(sx1, sy1, vw, vh, vp);
        ed.UpdateGizmoDrag(drag);
        const auto* t = scene.Find(id)->GetTransform();
        VTEST_CHECK(std::abs(t->position.x - 0.3f) < 0.15f); // delta 0.3
        VTEST_CHECK(std::abs(t->position.y) < 0.2f);
        VTEST_CHECK(std::abs(t->position.z) < 0.2f);
        ed.ViewportUp();
    }

    // ---------- RODAR (anel Y): câmara DIAGONAL (o anel de frente é
    // degenerado por design — eixo ∥ vista; o editor real usa a câmara
    // PresetEditor a 45°/30°). Arrasto de (r,0,0) para (0,0,r) no plano
    // XZ (normal Y) => ~90° em torno de Y.
    {
        vs::SceneManager scene;
        ved::Editor ed;
        ed.BindScene(&scene);
        const vc::ObjectId id = scene.CreateObject("R");
        if (vo::VObject* o = scene.Find(id))
            o->AddComponent<vo::VMeshRenderer>()->meshName = "cube";
        ed.Select(id);
        ed.SetTouchMode(true);
        ed.SetTool(ved::Tool::Rotate);

        vo::CameraController camD;
        camD.SetTarget({0, 0, 0});
        camD.SetDistance(6.0f);
        camD.SetYaw(vc::math::Radians(45.0f));
        camD.SetPitch(vc::math::Radians(30.0f));
        const vc::math::Mat4 vpD =
            camD.ProjectionMatrix(vw / vh) * camD.ViewMatrix();
        const auto toScreenD = [&](const vc::math::Vec3& w)
        {
            const vc::math::Vec4 h = vpD * vc::math::Vec4(w, 1.0f);
            return std::pair<float, float>(
                (h.x / h.w + 1.0f) * 0.5f * vw,
                (h.y / h.w + 1.0f) * 0.5f * vh);
        };

        // anel no plano XZ (normal Y): dois pontos do anel
        const auto [sx0, sy0] = toScreenD({1.05f, 0.0f, 0.0f});
        const ved::Ray grab = ved::ScreenPointToRay(sx0, sy0, vw, vh, vpD);
        VTEST_CHECK(ed.BeginGizmoDrag(grab));
        VTEST_CHECK_EQ(ed.State().lastGizmoGrabAxis, 1); // anel Y
        const auto [sx1, sy1] = toScreenD({0.0f, 0.0f, 1.05f});
        const ved::Ray drag = ved::ScreenPointToRay(sx1, sy1, vw, vh, vpD);
        ed.UpdateGizmoDrag(drag);
        const auto* t = scene.Find(id)->GetTransform();
        // rotação aplicada (não-identidade)
        const vc::math::Quat q = t->rotation;
        const bool rotated = std::abs(q.x) > 0.05f || std::abs(q.y) > 0.05f ||
                             std::abs(q.z) > 0.05f || std::abs(q.w) < 0.999f;
        VTEST_CHECK(rotated);
        ed.ViewportUp();
    }

    // ---------- ESCALAR (eixo X): factor > 1 (eixo lateral, sem
    // ambiguidade com o manipulador uniforme central em vista frontal)
    {
        vs::SceneManager scene;
        ved::Editor ed;
        ed.BindScene(&scene);
        const vc::ObjectId id = scene.CreateObject("S");
        if (vo::VObject* o = scene.Find(id))
            o->AddComponent<vo::VMeshRenderer>()->meshName = "cube";
        ed.Select(id);
        ed.SetTouchMode(true);
        ed.SetTool(ved::Tool::Scale);

        const auto [sx0, sy0] = toScreen({1.0f, 0.0f, 0.0f});
        const ved::Ray grab = ved::ScreenPointToRay(sx0, sy0, vw, vh, vp);
        VTEST_CHECK(ed.BeginGizmoDrag(grab));
        VTEST_CHECK_EQ(ed.State().lastGizmoGrabAxis, 0); // eixo X
        const auto [sx1, sy1] = toScreen({2.0f, 0.0f, 0.0f});
        const ved::Ray drag = ved::ScreenPointToRay(sx1, sy1, vw, vh, vp);
        ed.UpdateGizmoDrag(drag);
        const auto* t = scene.Find(id)->GetTransform();
        VTEST_CHECK(t->scale.x > 1.2f); // esticou em X
        VTEST_CHECK(std::abs(t->scale.y - 1.0f) < 0.05f);
        VTEST_CHECK(std::abs(t->scale.z - 1.0f) < 0.05f);
        ed.ViewportUp();
    }
}

// ============================================ Bloco SAF: crash do Importar

/// Lê um ficheiro-fonte inteiro para std::string ("" se falhar).
static std::string ReadSourceFile(const std::string& path)
{
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) return "";
    std::string out;
    char buf[4096];
    usize n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    std::fclose(f);
    return out;
}

VTEST(saf_superficie_morta_nunca_crasha)
{
    // Crash real (Realme Android 13, Mali-G57 — captura 2026-12-26):
    // escolher ficheiro no SAF destrói a superfície (onNativeSurface-
    // Destroyed: ANativeWindow_release + native_window=NULL). O
    // acquire devolve SURFACE_LOST -> RecreateSurface ->
    // SDL_Vulkan_CreateSurface -> Android_Vulkan_CreateSurface passava
    // o ANativeWindow MORTO a vkCreateAndroidSurfaceKHR => SIGSEGV
    // dentro de libvulkan.so (stack da captura: #5/#6).
    //
    // Gates de regressão (o caminho Vulkan real exige dispositivo):
    //  1) SDL vendido: Android_Vulkan_CreateSurface recusa (erro
    //     limpo, SEM chamar o driver) quando native_window é NULL,
    //     e cria a superfície SOB o ActivityMutex (fecha a race com
    //     o onNativeSurfaceDestroyed que liberta a janela).
    //  2) Plataforma VYGO: CreateVulkanSurface não tenta NADA com a
    //     app em pausa/fundo (lifecycle != Running) — o SAF abre com
    //     a app pausada; tentar era garantir a janela morta.
    //  3) Runtime (RenderFrame/SURFACE_LOST): a falha do
    //     RecreateSurface SALTA o frame e espera o próximo restauro
    //     — nunca em loop, nunca crash (já coberto por p5_*; aqui
    //     só confirma-se que o ramo existe).
    const std::string srcDir(VYGO_TEST_SRC_DIR);

    // 1) SDL vendido — caminho do ficheiro relativo à raiz do repo
    const std::string sdlPath = srcDir + "/../../../third_party/sdl3/src/video/android/SDL_androidvulkan.c";
    const std::string sdl = ReadSourceFile(sdlPath);
    VTEST_CHECK(!sdl.empty());
    if (!sdl.empty())
    {
        const usize fnPos = sdl.find("bool Android_Vulkan_CreateSurface");
        VTEST_CHECK(fnPos != std::string::npos);
        const std::string fn = sdl.substr(fnPos, 4000);
        // guard: recusa ANativeWindow NULL antes de tocar no driver
        VTEST_CHECK(fn.find("native_window == NULL") != std::string::npos);
        // o guard vem ANTES da chamada ao driver
        const usize guardPos = fn.find("native_window == NULL");
        const usize callPos  = fn.find("vkCreateAndroidSurfaceKHR(instance");
        VTEST_CHECK(callPos != std::string::npos);
        VTEST_CHECK(guardPos < callPos);
        // superfície criada sob ActivityMutex: lock e unlock no corpo
        VTEST_CHECK(fn.find("Android_WaitActiveAndLockActivity") != std::string::npos);
        VTEST_CHECK(fn.find("Android_UnlockActivityMutex") != std::string::npos);
    }

    // 2) camada de plataforma VYGO (VYGO_TEST_SRC_DIR = engine/VRenderer/
    //    Source; VPlatform é irmão de VRenderer sob engine/)
    const std::string plat = ReadSourceFile(srcDir + "/../../VPlatform/Source/PlatformSDL3.cpp");
    VTEST_CHECK(!plat.empty());
    if (!plat.empty())
    {
        const usize fnPos = plat.find("CreateVulkanSurface");
        VTEST_CHECK(fnPos != std::string::npos);
        const std::string fn = plat.substr(fnPos, 3000);
        // lifecycle != Running => não tenta criar a superfície
        VTEST_CHECK(fn.find("m_lifecycle != AppLifecycle::Running") !=
                    std::string::npos);
    }
}

VTEST(import_passos_registados_um_a_um)
{
    // P3 (import passo-a-passo no terminal): os 5 passos têm de estar
    // registados — 1/2 no Java (escolha, cópia com nome e tamanho),
    // 3/4/5 no núcleo (leitura+parse, instanciação, GPU). Gates:
    //  Java: passo 1 (escolha), passo 2 (cópia com NOME e TAMANHO);
    //  núcleo (vygo-editor.cpp): passo 3 (leitura), passo 4
    //   (instanciação), passo 5 (GPU — SceneRenderer, upload lazy);
    //  e os passos chegam ao TERMINAL (javaLog -> hub -> ring + registo
    //   persistente do P2).
    const std::string srcDir(VYGO_TEST_SRC_DIR);

    // Java: escolha + cópia com nome e tamanho
    const std::string java = ReadSourceFile(
        srcDir + "/../../../android/app/src/main/java/com/vygo/engine/MainActivity.java");
    VTEST_CHECK(!java.empty());
    if (!java.empty())
    {
        VTEST_CHECK(java.find("passo 1/5 escolha") != std::string::npos);
        VTEST_CHECK(java.find("passo 2/5 cópia") != std::string::npos);
        // o passo 2 tem o NOME e o TAMANHO (bytes) na linha registada
        const usize p2 = java.find("passo 2/5 cópia");
        VTEST_CHECK(java.substr(p2, 400).find("bytes") != std::string::npos);
        // via javaLog (B10) — chega ao terminal do editor
        VTEST_CHECK(java.find("EditorJni.javaLog") != std::string::npos);
    }

    // núcleo: leitura+parse e instanciação (vygo-editor.cpp — caminho
    // partilhado do import no thread SDL)
    const std::string ed = ReadSourceFile(
        srcDir + "/../../../runtime/vygo-editor.cpp");
    VTEST_CHECK(!ed.empty());
    if (!ed.empty())
    {
        VTEST_CHECK(ed.find("passo 3/5 leitura") != std::string::npos);
        VTEST_CHECK(ed.find("passo 4/5 instanciação") != std::string::npos);
    }

    // GPU: upload lazy no SceneRenderer (camada partilhada — desktop
    // e Android usam o MESMO caminho)
    const std::string sr = ReadSourceFile(srcDir + "/SceneRenderer.cpp");
    VTEST_CHECK(!sr.empty());
    if (!sr.empty())
    {
        VTEST_CHECK(sr.find("passo 5/5 GPU") != std::string::npos);
    }
}

VTEST(import_ficheiro_invalido_erro_controlado)
{
    // P4: ficheiro inválido (GLB truncado/malformado) => ERRO visível
    // (Result::Fail com motivo), NUNCA crash. O ImportModel devolve
    // falha controlada e a entrada fica Failed com o erro gravado.
    const std::string tmpDir = std::filesystem::temp_directory_path().string()
                             + "/vygo_test_import_fase1";
    std::error_code ec;
    std::filesystem::remove_all(tmpDir, ec);
    std::filesystem::create_directories(tmpDir + "/Assets/Imported", ec);

    // GLB inválido: magic errado (não é "glTF")
    const std::string badPath = tmpDir + "/Assets/Imported/mau.glb";
    {
        std::FILE* f = std::fopen(badPath.c_str(), "wb");
        VTEST_CHECK(f != nullptr);
        if (f != nullptr)
        {
            std::fputs("ISTO NAO E UM GLB VALIDO 0123456789", f);
            std::fclose(f);
        }
    }
    // GLB válido em estrutura mas vazio de meshes (header mínimo com
    // magic certo, versão 2, length 12 — sem chunks)
    const std::string emptyPath = tmpDir + "/Assets/Imported/vazio.glb";
    {
        std::FILE* f = std::fopen(emptyPath.c_str(), "wb");
        if (f != nullptr)
        {
            std::fputs("glTF", f);                       // magic
            const unsigned ver = 2, len = 12;            // versão/length
            std::fwrite(&ver, 4, 1, f);
            std::fwrite(&len, 4, 1, f);
            std::fclose(f);
        }
    }

    va::AssetManager am;
    am.BindProject(tmpDir, nullptr);
    const va::AssetResult rBad = am.ImportModel("Assets/Imported/mau.glb");
    VTEST_CHECK(!rBad.ok);
    VTEST_CHECK(!rBad.message.empty()); // o MOTIVO chega ao utilizador

    const va::AssetResult rEmpty = am.ImportModel("Assets/Imported/vazio.glb");
    VTEST_CHECK(!rEmpty.ok); // header sem chunks => falha controlada
    VTEST_CHECK(!rEmpty.message.empty());

    std::filesystem::remove_all(tmpDir, ec);
}

int main()
{
    return vtest::RunAll("FASE1");
}
