// VYGO Engine — tests/test_fase4.cpp
// FASE 4 (Física, V-Collisions, Modo Play): testes do núcleo VPhysics.
// BLOCO 1: Jolt + passo fixo + gravidade + corpos (estático/rígido/
// cinemático) + formas (caixa/esfera/cápsula/plano/malha) + triggers.
// Estes testes são HEADLESS (sem renderer) — correm nas 3 plataformas.

#include "vtest.hpp"

#include "VPhysics/PhysicsWorld.hpp"
#include "VEditor/Editor.hpp"
#include "VEditor/ColliderDrawing.hpp"
#include "VEditor/EditorCommands.hpp"
#include "VEditor/PlayMode.hpp"
#include "VEditor/SceneSerializer.hpp"
#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"
#include "VRenderer/Gizmos.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <unordered_map>

using namespace vygo;
using namespace vygo::vph;
using vygo::vc::math::Vec3;
using vygo::vc::math::Quat;

namespace
{

/// helper: corpo caixa meia-largura h na posição p
BodyDef MakeBox(MotionType motion, Vec3 pos, f32 h, u32 userData)
{
    BodyDef d;
    d.motion = motion;
    d.position = pos;
    d.shape.kind = ShapeKind::Box;
    d.shape.halfExtents = {h, h, h};
    d.userData = userData;
    if (motion == MotionType::Rigid) d.mass = 1.0f;
    return d;
}

/// helpers de passo: n segundos de simulação a 60 Hz
void SimulateSeconds(PhysicsWorld& w, f32 seconds)
{
    const u32 steps = static_cast<u32>(std::lround(seconds * 60.0f));
    for (u32 i = 0; i < steps; ++i) w.StepFixed();
}

} // namespace

// ------------------------------------------------------- inicialização

VTEST(fisica_init_shutdown)
{
    PhysicsWorld w;
    VTEST_CHECK(!w.IsValid());
    VTEST_CHECK(w.Initialize());
    VTEST_CHECK(w.IsValid());
    VTEST_CHECK(w.BodyCount() == 0);
    w.Shutdown();
    VTEST_CHECK(!w.IsValid());
    // reinicializar é válido (vários mundos em sequência nos testes)
    VTEST_CHECK(w.Initialize());
    VTEST_CHECK(w.IsValid());
    w.Shutdown();
}

VTEST(fisica_gravidade_configuravel)
{
    PhysicsWorld w;
    VTEST_CHECK(w.Initialize());
    VTEST_CHECK(w.Gravity().y < -9.0f); // defeito (0, -9.81, 0)
    const Vec3 g{0.0f, -20.0f, 0.0f};
    w.SetGravity(g);
    VTEST_CHECK(std::abs(w.Gravity().y - g.y) < 0.001f);
    w.Shutdown();
}

// ------------------------------------------------------- queda livre

VTEST(fisica_cubo_cai_com_gravidade)
{
    PhysicsWorld w;
    VTEST_CHECK(w.Initialize());
    const u32 h = w.AddBody(MakeBox(MotionType::Rigid, {0, 10, 0}, 0.5f, 7));
    VTEST_CHECK(h != 0);

    SimulateSeconds(w, 0.5f); // 30 passos de 1/60
    Vec3 pos;
    Quat rot;
    VTEST_CHECK(w.GetPose(h, &pos, &rot));
    // queda livre: y(0.5s) = 10 - 0.5*g*t^2 = 10 - 1.226 = ~8.77
    std::printf("    y(0.5s)=%.3f (esperado ~8.77)\n",
                static_cast<double>(pos.y));
    VTEST_CHECK(pos.y < 9.0f && pos.y > 8.0f);
    // x/z não mudam (gravidade só em Y)
    VTEST_CHECK(std::abs(pos.x) < 0.001f && std::abs(pos.z) < 0.001f);
    w.Shutdown();
}

VTEST(fisica_gravidade_desligada_nao_cai)
{
    PhysicsWorld w;
    VTEST_CHECK(w.Initialize());
    BodyDef d = MakeBox(MotionType::Rigid, {0, 10, 0}, 0.5f, 1);
    d.gravityOn = false; // gravidade LIGADA/DESLIGADA por corpo
    const u32 h = w.AddBody(d);
    VTEST_CHECK(h != 0);
    SimulateSeconds(w, 1.0f);
    Vec3 pos;
    VTEST_CHECK(w.GetPose(h, &pos, nullptr));
    VTEST_CHECK(std::abs(pos.y - 10.0f) < 0.001f); // parado no ar
    w.Shutdown();
}

VTEST(fisica_velocidade_aproximada_g_t)
{
    PhysicsWorld w;
    VTEST_CHECK(w.Initialize());
    const u32 h = w.AddBody(MakeBox(MotionType::Rigid, {0, 100, 0}, 0.5f, 1));
    SimulateSeconds(w, 10.0f / 60.0f);
    const Vec3 v = w.Velocity(h);
    // v = g*t (10 passos de 1/60 s) => ~-1.635 m/s
    std::printf("    vy(10/60s)=%.3f (esperado ~-1.635)\n",
                static_cast<double>(v.y));
    VTEST_CHECK(v.y < -1.5f && v.y > -1.8f);
    w.Shutdown();
}

// ------------------------------------------------------- passo fixo

VTEST(fisica_passo_fixo_acumulador)
{
    PhysicsWorld w;
    VTEST_CHECK(w.Initialize({0, -9.81f, 0}, 1.0f / 60.0f));
    VTEST_CHECK(w.FixedStep() > 0.0166f && w.FixedStep() < 0.0167f);

    const u32 h = w.AddBody(MakeBox(MotionType::Rigid, {0, 100, 0}, 0.5f, 1));

    // dt exato de 1 passo => 1 passo
    VTEST_CHECK(w.Advance(1.0f / 60.0f) == 1);
    // 2 passos num Advance só
    VTEST_CHECK(w.Advance(2.0f / 60.0f) == 2);
    // meio passo: 0 agora, 1 no seguinte (acumulador guarda o resto)
    VTEST_CHECK(w.Advance(0.5f / 60.0f) == 0);
    VTEST_CHECK(w.Advance(0.5f / 60.0f) == 1);
    // dt gigante (lag/Hang): limitado, não faz 1000 passos
    VTEST_CHECK(w.Advance(10.0f) <= PhysicsWorld::kMaxStepsPerAdvance);
    // posição avançou exactamente 4+1 = 5 passos fixos + passos do clamp
    Vec3 pos;
    VTEST_CHECK(w.GetPose(h, &pos, nullptr));
    std::printf("    passos executados; y=%.3f\n",
                static_cast<double>(pos.y));
    w.Shutdown();
}

// ------------------------------------------------------- assentar no chão

VTEST(fisica_cubo_assenta_no_chao)
{
    // FASE 4/ACEITE: "cubo cai e assenta" — rígido sobre chão estático.
    PhysicsWorld w;
    VTEST_CHECK(w.Initialize());

    // chão: caixa estática (topo em y=0)
    BodyDef floor;
    floor.motion = MotionType::Static;
    floor.position = {0.0f, -0.5f, 0.0f};
    floor.shape.kind = ShapeKind::Box;
    floor.shape.halfExtents = {50.0f, 0.5f, 50.0f};
    floor.userData = 99;
    VTEST_CHECK(w.AddBody(floor) != 0);

    // cubo rígido a cair de y=5 (metade do cubo = 0.5 => assenta em 0.5)
    const u32 h = w.AddBody(MakeBox(MotionType::Rigid, {0, 5, 0}, 0.5f, 7));
    VTEST_CHECK(h != 0);

    SimulateSeconds(w, 5.0f); // 5 s — tempo de mais que o necessário

    Vec3 pos;
    Quat rot;
    VTEST_CHECK(w.GetPose(h, &pos, &rot));
    std::printf("    assentou em y=%.3f (esperado ~0.500)\n",
                static_cast<double>(pos.y));
    VTEST_CHECK(pos.y > 0.44f && pos.y < 0.56f);

    // assentar = velocidade ~zero (dormente ou quase)
    const Vec3 v = w.Velocity(h);
    const f32 speed = v.Length();
    std::printf("    |v| final = %.4f\n", static_cast<double>(speed));
    VTEST_CHECK(speed < 0.05f);

    // não roda nem desliza para longe
    VTEST_CHECK(std::abs(pos.x) < 0.05f && std::abs(pos.z) < 0.05f);
    w.Shutdown();
}

VTEST(fisica_estatico_e_cinematico_nao_caidem)
{
    PhysicsWorld w;
    VTEST_CHECK(w.Initialize());
    const u32 hs = w.AddBody(MakeBox(MotionType::Static, {0, 5, 0}, 0.5f, 1));
    const u32 hk =
        w.AddBody(MakeBox(MotionType::Kinematic, {2, 5, 0}, 0.5f, 2));
    VTEST_CHECK(hs != 0);
    VTEST_CHECK(hk != 0);
    SimulateSeconds(w, 2.0f);
    Vec3 ps, pk;
    VTEST_CHECK(w.GetPose(hs, &ps, nullptr));
    VTEST_CHECK(w.GetPose(hk, &pk, nullptr));
    VTEST_CHECK(std::abs(ps.y - 5.0f) < 0.001f);
    VTEST_CHECK(std::abs(pk.y - 5.0f) < 0.001f);
    // cinemático empurra o rígido sem ser empurrado (integração mínima:
    // aqui só confirmamos a imunidade a forças)
    w.Shutdown();
}

// ------------------------------------------------------- formas

VTEST(fisica_formas_criam)
{
    PhysicsWorld w;
    VTEST_CHECK(w.Initialize());

    BodyDef box = MakeBox(MotionType::Rigid, {0, 20, 0}, 0.5f, 1);
    VTEST_CHECK(w.AddBody(box) != 0);

    BodyDef sphere = MakeBox(MotionType::Rigid, {2, 20, 0}, 0.5f, 2);
    sphere.shape.kind = ShapeKind::Sphere;
    sphere.shape.radius = 0.5f;
    VTEST_CHECK(w.AddBody(sphere) != 0);

    BodyDef capsule = MakeBox(MotionType::Rigid, {4, 20, 0}, 0.5f, 3);
    capsule.shape.kind = ShapeKind::Capsule;
    capsule.shape.radius = 0.25f;
    capsule.shape.capsuleHalfHeight = 0.5f;
    VTEST_CHECK(w.AddBody(capsule) != 0);

    // plano estático (normal +Y) a servir de chão
    BodyDef plane;
    plane.motion = MotionType::Static;
    plane.position = {0, 0, 0};
    plane.shape.kind = ShapeKind::Plane;
    plane.shape.halfExtents = {10.0f, 0, 0};
    const u32 hp = w.AddBody(plane);
    VTEST_CHECK(hp != 0);

    // esfera cai no plano e assenta no topo (y = raio)
    SimulateSeconds(w, 4.0f);
    Vec3 pos;
    Quat rot;
    VTEST_CHECK(w.GetPose(2, &pos, &rot));
    std::printf("    esfera no plano: y=%.3f (esperado ~0.500)\n",
                static_cast<double>(pos.y));
    VTEST_CHECK(pos.y > 0.44f && pos.y < 0.56f);
    // cápsula assenta com a base no chão:
    // y = capsuleHalfHeight + radius = 0.5 + 0.25
    VTEST_CHECK(w.GetPose(3, &pos, &rot));
    std::printf("    cápsula no plano: y=%.3f (esperado ~0.750)\n",
                static_cast<double>(pos.y));
    VTEST_CHECK(pos.y > 0.68f && pos.y < 0.82f);
    w.Shutdown();
}

VTEST(fisica_malha_somente_estatica)
{
    PhysicsWorld w;
    VTEST_CHECK(w.Initialize());
    // malha: 2 triângulos formando um "chão" em y=0 (quad XZ [-5,5]).
    // Face activa do Jolt = a da normal do winding: A(-5,0,-5),
    // B(5,0,-5), C(5,0,5), D(-5,0,5); (A,D,B) e (B,D,C) => normal +Y
    const f32 verts[] = {
        -5.0f, 0.0f, -5.0f,  -5.0f, 0.0f, 5.0f,   5.0f, 0.0f, -5.0f,
         5.0f, 0.0f, -5.0f,  -5.0f, 0.0f, 5.0f,   5.0f, 0.0f,  5.0f,
    };
    BodyDef meshStatic;
    meshStatic.motion = MotionType::Static;
    meshStatic.shape.kind = ShapeKind::Mesh;
    meshStatic.shape.triangleVerts = verts;
    meshStatic.shape.triangleCount = 2;
    VTEST_CHECK(w.AddBody(meshStatic) != 0);

    // malha RÍGIDA: recusada (o Jolt só simula malhas estáticas)
    BodyDef meshDynamic = meshStatic;
    meshDynamic.motion = MotionType::Rigid;
    VTEST_CHECK(w.AddBody(meshDynamic) == 0);

    // cubo cai na malha e assenta (a face de cima está em y=0)
    const u32 h = w.AddBody(MakeBox(MotionType::Rigid, {0, 3, 0}, 0.5f, 7));
    SimulateSeconds(w, 3.0f);
    Vec3 pos;
    VTEST_CHECK(w.GetPose(h, &pos, nullptr));
    std::printf("    cubo na malha: y=%.3f (esperado ~0.500)\n",
                static_cast<double>(pos.y));
    VTEST_CHECK(pos.y > 0.44f && pos.y < 0.56f);
    w.Shutdown();
}

VTEST(fisica_offset_do_colisor)
{
    PhysicsWorld w;
    VTEST_CHECK(w.Initialize());
    BodyDef floor;
    floor.motion = MotionType::Static;
    floor.shape.kind = ShapeKind::Box;
    floor.shape.halfExtents = {50.0f, 0.5f, 50.0f};
    floor.position = {0, -0.5f, 0};
    VTEST_CHECK(w.AddBody(floor) != 0);

    // colisor CAIXA deslocado +2 em Y local: assenta com o OBJECTO em
    // y = 0.5 (base do colisor) - 2 (offset) = -1.5
    BodyDef d = MakeBox(MotionType::Rigid, {0, 5, 0}, 0.5f, 1);
    d.offset = {0.0f, 2.0f, 0.0f};
    const u32 h = w.AddBody(d);
    VTEST_CHECK(h != 0);
    SimulateSeconds(w, 4.0f);
    Vec3 pos;
    VTEST_CHECK(w.GetPose(h, &pos, nullptr));
    std::printf("    objecto com offset: y=%.3f (esperado ~-1.500)\n",
                static_cast<double>(pos.y));
    VTEST_CHECK(pos.y > -1.56f && pos.y < -1.44f);
    w.Shutdown();
}

// ------------------------------------------------------- triggers

VTEST(fisica_trigger_dispara)
{
    // FASE 4/ACEITE: "trigger dispara" — sensor estático regista ENTRAR
    // (e SAIR) de um corpo que o atravessa.
    PhysicsWorld w;
    VTEST_CHECK(w.Initialize());

    // chão NÃO: deixamos o cubo atravessar o sensor e cair ao infinito
    BodyDef sensor;
    sensor.motion = MotionType::Static;
    sensor.position = {0, 5, 0};
    sensor.shape.kind = ShapeKind::Box;
    sensor.shape.halfExtents = {2.0f, 1.0f, 2.0f};
    sensor.trigger = true;
    sensor.userData = 42; // "TriggerVolume"
    VTEST_CHECK(w.AddBody(sensor) != 0);

    const u32 h = w.AddBody(MakeBox(MotionType::Rigid, {0, 12, 0}, 0.5f, 7));
    VTEST_CHECK(h != 0);

    std::vector<TriggerEvent> events;
    bool entered = false;
    bool exited = false;
    for (u32 i = 0; i < 240; ++i) // 4 s
    {
        w.StepFixed();
        w.TakeTriggerEvents(&events);
        for (const TriggerEvent& e : events)
        {
            if (e.sensorUserData != 42) continue;
            if (e.otherUserData != 7) continue;
            if (e.entered) entered = true;
            else exited = true;
        }
        events.clear();
    }
    VTEST_CHECK(entered);
    VTEST_CHECK(exited); // atravessou (não há chão) => saiu
    w.Shutdown();
}

VTEST(fisica_trigger_nao_bloqueia)
{
    PhysicsWorld w;
    VTEST_CHECK(w.Initialize());
    BodyDef sensor;
    sensor.motion = MotionType::Static;
    sensor.position = {0, 5, 0};
    sensor.shape.kind = ShapeKind::Box;
    sensor.shape.halfExtents = {2.0f, 1.0f, 2.0f};
    sensor.trigger = true;
    VTEST_CHECK(w.AddBody(sensor) != 0);

    const u32 h = w.AddBody(MakeBox(MotionType::Rigid, {0, 5.01f, 0},
                                    0.25f, 7));
    SimulateSeconds(w, 2.0f);
    Vec3 pos;
    VTEST_CHECK(w.GetPose(h, &pos, nullptr));
    // sensor não segura o corpo: caiu para além do volume
    std::printf("    após atravessar sensor: y=%.3f\n",
                static_cast<double>(pos.y));
    VTEST_CHECK(pos.y < 3.0f);
    w.Shutdown();
}

// ------------------------------------------------------- atrito e ressalto

VTEST(fisica_ressalto_configuravel)
{
    // ressalto 0 vs 0.8: o elástico quica MUITO mais alto que o morto
    PhysicsWorld w;
    VTEST_CHECK(w.Initialize());
    BodyDef floor;
    floor.motion = MotionType::Static;
    floor.shape.kind = ShapeKind::Box;
    floor.shape.halfExtents = {50.0f, 0.5f, 50.0f};
    floor.position = {0, -0.5f, 0};
    VTEST_CHECK(w.AddBody(floor) != 0);

    BodyDef dead = MakeBox(MotionType::Rigid, {0, 5, 0}, 0.25f, 1);
    dead.restitution = 0.0f;
    const u32 hd = w.AddBody(dead);

    BodyDef bouncy = MakeBox(MotionType::Rigid, {3, 5, 0}, 0.25f, 2);
    bouncy.restitution = 0.8f;
    const u32 hb = w.AddBody(bouncy);

    // altura MÁXIMA APÓS o primeiro impacto (queda de 5 m demora ~1 s;
    // o máx do 1º segundo é a posição INICIAL — não mede o ressalto)
    f32 maxDead = 0.0f, maxBouncy = 0.0f;
    Vec3 pos;
    for (u32 i = 0; i < 360; ++i) // 6 s
    {
        w.StepFixed();
        if (i < 120) continue; // ignora os primeiros 2 s
        if (w.GetPose(hd, &pos, nullptr))
            maxDead = std::max(maxDead, pos.y);
        if (w.GetPose(hb, &pos, nullptr))
            maxBouncy = std::max(maxBouncy, pos.y);
    }
    std::printf("    máx dead=%.3f bouncy=%.3f\n",
                static_cast<double>(maxDead),
                static_cast<double>(maxBouncy));
    VTEST_CHECK(maxBouncy > maxDead + 0.5f); // elástico sobe muito mais
    w.Shutdown();
}

// ------------------------------------------------------- remoção/corpos

VTEST(fisica_remove_corpo)
{
    PhysicsWorld w;
    VTEST_CHECK(w.Initialize());
    const u32 h1 = w.AddBody(MakeBox(MotionType::Static, {0, 0, 0}, 1, 1));
    const u32 h2 = w.AddBody(MakeBox(MotionType::Static, {9, 0, 0}, 1, 2));
    VTEST_CHECK(w.BodyCount() == 2);
    w.RemoveBody(h1);
    VTEST_CHECK(w.BodyCount() == 1);
    VTEST_CHECK(!w.GetPose(h1, nullptr, nullptr)); // handle morto
    VTEST_CHECK(w.GetPose(h2, nullptr, nullptr));  // o outro segue vivo
    // remover 2x / handles inválidos: sem crash
    w.RemoveBody(h1);
    w.RemoveBody(0);
    w.RemoveBody(7777);
    VTEST_CHECK(w.BodyCount() == 1);
    // handle reciclado
    const u32 h3 = w.AddBody(MakeBox(MotionType::Static, {5, 5, 0}, 1, 3));
    VTEST_CHECK(h3 == h1);
    VTEST_CHECK(w.BodyCount() == 2);
    w.Shutdown();
}

// ------------------------------------------------- bloco 2: componente VBody

VTEST(corpo_componente_adiciona)
{
    vs::SceneManager scene("T");
    ved::Editor ed;
    ed.BindScene(&scene);
    const vc::ObjectId id = scene.CreateObject("Cubo");
    VTEST_CHECK(!ed.AddComponent(vc::kInvalidObjectId, "body")); // id inválido
    VTEST_CHECK(ed.AddComponent(id, "body"));
    VTEST_CHECK(!ed.AddComponent(id, "body"));       // um por tipo
    vo::VObject* obj = scene.Find(id);
    VTEST_CHECK(obj != nullptr);
    VTEST_CHECK(obj->FindComponent<vygo::vo::VBody>() != nullptr);
    obj->FindComponent<vygo::vo::VBody>()->mass = 3.5f;
}

VTEST(corpo_serializer_ida_e_volta)
{
    vs::SceneManager scene("T");
    ved::Editor ed;
    ed.BindScene(&scene);
    const vc::ObjectId id = scene.CreateObject("Caixa");
    VTEST_CHECK(ed.AddComponent(id, "body"));
    if (vo::VObject* obj = scene.Find(id))
    {
        auto* b = obj->FindComponent<vygo::vo::VBody>();
        VTEST_CHECK(b != nullptr);
        b->type = 0;          // estático
        b->mass = 12.5f;
        b->friction = 0.9f;
        b->restitution = 0.65f;
        b->gravityOn = false;
        b->SetEnabled(false);
    }

    std::string out;
    ved::SerializeStats stats;
    VTEST_CHECK(ved::SceneSerializer::SaveToString(scene, &out, &stats));

    // carregar para OUTRA cena
    vs::SceneManager scene2("T2");
    VTEST_CHECK(ved::SceneSerializer::LoadFromString(scene2, out));
    VTEST_CHECK(scene2.ObjectCount() == 1);
    vo::VObject* obj2 = scene2.FindByName("Caixa");
    VTEST_CHECK(obj2 != nullptr);
    const auto* b2 = obj2->FindComponent<vygo::vo::VBody>();
    VTEST_CHECK(b2 != nullptr);
    if (b2 != nullptr)
    {
        VTEST_CHECK(b2->type == 0);
        VTEST_CHECK(std::abs(b2->mass - 12.5f) < 0.001f);
        VTEST_CHECK(std::abs(b2->friction - 0.9f) < 0.001f);
        VTEST_CHECK(std::abs(b2->restitution - 0.65f) < 0.001f);
        VTEST_CHECK(!b2->gravityOn);
        VTEST_CHECK(!b2->Enabled());
    }

    // o JSON gravado contém o componente VBody com os campos
    VTEST_CHECK(out.find("\"VBody\"") != std::string::npos);
    VTEST_CHECK(out.find("\"bodyType\"") != std::string::npos);
}

VTEST(corpo_cena_antiga_abre_sem_corpo)
{
    // cena v1 SEM física: continua a carregar (retro-compatibilidade)
    const std::string antiga = R"JSON({
      "vygo_scene": true, "version": 1, "name": "Antiga",
      "objects": [
        { "id": 3, "name": "Cubo", "parent": null,
          "components": [
            { "type": "VTransform", "position": [0,1,0],
              "rotationQuat": [0,0,0,1], "scale": [1,1,1] },
            { "type": "VMeshRenderer", "mesh": "cube", "material": "" }
          ] }
      ],
      "activeCamera": null
    })JSON";
    vs::SceneManager scene("A");
    VTEST_CHECK(ved::SceneSerializer::LoadFromString(scene, antiga));
    VTEST_CHECK(scene.ObjectCount() == 1);
    vo::VObject* obj = scene.FindByName("Cubo");
    VTEST_CHECK(obj != nullptr);
    if (obj != nullptr)
    {
        VTEST_CHECK(obj->FindComponent<vygo::vo::VMeshRenderer>() != nullptr);
        VTEST_CHECK(obj->FindComponent<vygo::vo::VBody>() == nullptr);
    }
}

// ------------------------------------------------- bloco 3: V-Collisions

VTEST(colisor_serializer_ida_e_volta)
{
    vs::SceneManager scene("T");
    ved::Editor ed;
    ed.BindScene(&scene);
    const vc::ObjectId id = scene.CreateObject("Parede");
    VTEST_CHECK(ed.AddComponent(id, "collider_capsule"));
    if (vo::VObject* obj = scene.Find(id))
    {
        auto* c = obj->FindComponent<vygo::vo::VCollider>();
        VTEST_CHECK(c != nullptr);
        if (c != nullptr)
        {
            c->shape = 2;                 // cápsula
            c->size = {0.3f, 0.75f, 0.0f};
            c->offset = {1.5f, -2.0f, 3.0f};
            c->offsetEulerDeg = {10.0f, 20.0f, 30.0f};
            c->trigger = true;
            c->meshName = "Assets/Imported/parede.glb";
            c->SetEnabled(true);
        }
    }
    std::string out;
    VTEST_CHECK(ved::SceneSerializer::SaveToString(scene, &out));
    VTEST_CHECK(out.find("\"VCollider\"") != std::string::npos);
    VTEST_CHECK(out.find("\"trigger\"") != std::string::npos);

    vs::SceneManager scene2("T2");
    VTEST_CHECK(ved::SceneSerializer::LoadFromString(scene2, out));
    vo::VObject* obj2 = scene2.FindByName("Parede");
    VTEST_CHECK(obj2 != nullptr);
    const auto* c2 = (obj2 != nullptr)
        ? obj2->FindComponent<vygo::vo::VCollider>() : nullptr;
    VTEST_CHECK(c2 != nullptr);
    if (c2 != nullptr)
    {
        VTEST_CHECK(c2->shape == 2);
        VTEST_CHECK(std::abs(c2->size.x - 0.3f) < 0.001f);
        VTEST_CHECK(std::abs(c2->size.y - 0.75f) < 0.001f);
        VTEST_CHECK(std::abs(c2->offset.x - 1.5f) < 0.001f);
        VTEST_CHECK(std::abs(c2->offset.y + 2.0f) < 0.001f);
        VTEST_CHECK(std::abs(c2->offsetEulerDeg.z - 30.0f) < 0.001f);
        VTEST_CHECK(c2->trigger);
        VTEST_CHECK(c2->meshName == "Assets/Imported/parede.glb");
    }
}

VTEST(colisor_formas_por_tipo)
{
    vs::SceneManager scene("T");
    ved::Editor ed;
    ed.BindScene(&scene);
    const vc::ObjectId a = scene.CreateObject("A");
    const vc::ObjectId b = scene.CreateObject("B");
    VTEST_CHECK(ed.AddComponent(a, "collider_sphere"));
    VTEST_CHECK(ed.AddComponent(b, "collider_plane"));
    VTEST_CHECK(!ed.AddComponent(a, "collider_box")); // um por objecto
    const auto* ca = scene.Find(a)->FindComponent<vygo::vo::VCollider>();
    const auto* cb = scene.Find(b)->FindComponent<vygo::vo::VCollider>();
    VTEST_CHECK(ca != nullptr && ca->shape == 1);
    VTEST_CHECK(cb != nullptr && cb->shape == 3);
    VTEST_CHECK(cb->size.x > 1.0f); // plano 20x20 por defeito
}

VTEST(colisor_wireframe_cores_e_linhas)
{
    // cores oficiais: roxo; seleccionado roxo claro; trigger amarelo
    using vygo::vc::math::Vec3;
    const Vec3 purple = ved::ColliderColor(false, false);
    const Vec3 light = ved::ColliderColor(true, false);
    const Vec3 yellow = ved::ColliderColor(false, true);
    VTEST_CHECK(purple.y < purple.x); // roxo: mais R que G
    VTEST_CHECK(light.y > purple.y);  // claro: mais verde
    VTEST_CHECK(yellow.x > 0.8f && yellow.y > 0.8f);

    // wireframe de caixa: 12 arestas nas camadas certas
    vs::SceneManager scene("T");
    ved::Editor ed;
    ed.BindScene(&scene);
    const vc::ObjectId id = scene.CreateObject("Caixa");
    VTEST_CHECK(ed.AddComponent(id, "collider_box"));
    vygo::vr::GizmoLayer normal, overlay;
    vo::VObject* obj = scene.Find(id);
    auto* col = obj->FindComponent<vygo::vo::VCollider>();
    // NÃO seleccionado: vai para as linhas comuns (2px, depth test)
    ved::BuildColliderWire(*obj, *col, false, &normal, &overlay, nullptr,
                           nullptr);
    VTEST_CHECK(normal.LineCount() == 12);
    VTEST_CHECK(overlay.LineCount() == 0);
    // SELECIONADO: vai para a camada OVERLAY (3px, grosso, por cima)
    normal.Clear(); overlay.Clear();
    ved::BuildColliderWire(*obj, *col, true, &normal, &overlay, nullptr,
                           nullptr);
    VTEST_CHECK(overlay.LineCount() == 12);
    VTEST_CHECK(normal.LineCount() == 0);

    // trigger amarelo: cor nas linhas
    col->trigger = true;
    normal.Clear(); overlay.Clear();
    ved::BuildColliderWire(*obj, *col, false, &normal, &overlay, nullptr,
                           nullptr);
    VTEST_CHECK(normal.LineCount() == 12);

    // esconder: o botão (CollidersVisible) é testado via estado
    ed.SetCollidersVisible(false);
    VTEST_CHECK(!ed.CollidersVisible());
    ed.SetCollidersVisible(true);
    VTEST_CHECK(ed.CollidersVisible());
}

VTEST(colisor_picking_sem_mesh)
{
    // objecto SÓ com colisor (ex.: volume de trigger) é seleccionável
    vs::SceneManager scene("T");
    ved::Editor ed;
    ed.BindScene(&scene);
    const vc::ObjectId id = scene.CreateObject("Volume");
    VTEST_CHECK(ed.AddComponent(id, "collider_box"));
    if (vo::VObject* obj = scene.Find(id))
        obj->GetTransform()->position = {0.0f, 0.0f, 0.0f};

    // raio que passa pelo centro: tem de apanhar o volume
    ved::Ray ray;
    ray.origin = {0.0f, 5.0f, 0.0f};
    ray.dir = vygo::vc::math::Vec3{0.0f, -1.0f, 0.0f}.Normalized();
    VTEST_CHECK(ed.PickObject(ray) == id);
    // raio que passa longe: não apanha
    ray.origin = {50.0f, 5.0f, 50.0f};
    VTEST_CHECK(ed.PickObject(ray) == vc::kInvalidObjectId);
}


// ------------------------------------------------- bloco 4: MODO PLAY
// (via EditorCommands — a MESMA fachada das duas UIs)

namespace
{

/// cena de play determinística: chão plano + cubo rígido + trigger
struct PlayTestScene
{
    vs::SceneManager scene{"PlayT"};
    ved::Editor ed;
    ved::EditorCommands cmds;
    vc::ObjectId ground{};
    vc::ObjectId cube{};
    vc::ObjectId trig{};
    vc::ObjectId cam{};

    PlayTestScene()
    {
        ed.BindScene(&scene);
        cmds.BindScene(&scene);
        cmds.BindEditor(&ed);

        ground = scene.CreateObject("Chao");
        if (auto* g = scene.Find(ground))
        {
            if (auto* b = g->AddComponent<vygo::vo::VBody>()) b->type = 0;
            if (auto* c = g->AddComponent<vygo::vo::VCollider>())
            {
                c->shape = 3;
                c->size = {10.0f, 0.0f, 0.0f};
            }
        }
        cube = scene.CreateObject("Cubo");
        if (auto* o = scene.Find(cube))
        {
            if (auto* mr = o->AddComponent<vygo::vo::VMeshRenderer>())
                mr->meshName = "cube";
            if (auto* b = o->AddComponent<vygo::vo::VBody>()) b->type = 1;
            if (auto* c = o->AddComponent<vygo::vo::VCollider>())
                c->shape = 0;
            o->GetTransform()->position = {0.0f, 5.0f, 0.0f};
        }
        trig = scene.CreateObject("Volume");
        if (auto* o = scene.Find(trig))
        {
            if (auto* c = o->AddComponent<vygo::vo::VCollider>())
            {
                c->shape = 0;
                c->size = {2.0f, 1.0f, 2.0f};
                c->trigger = true;
            }
            o->GetTransform()->position = {0.0f, 1.0f, 0.0f};
        }
        cam = scene.CreateObject("MainCamera");
        if (auto* o = scene.Find(cam))
        {
            o->AddComponent<vygo::vo::VCamera>();
            o->GetTransform()->position = {0.0f, 3.0f, 8.0f};
            scene.SetActiveCamera(cam);
        }
    }
};

/// comparação de cenas com ids NORMALIZADOS (o restauro cria ids novos;
/// a estrutura é o que tem de ficar igual)
[[nodiscard]] std::string Normalize(const std::string& content)
{
    nlohmann::json j;
    try { j = nlohmann::json::parse(content); }
    catch (...) { return "JSON_INVALIDO"; }
    std::unordered_map<u64, u64> remap;
    if (j.contains("objects") && j["objects"].is_array())
    {
        auto& objs = j["objects"];
        for (std::size_t i = 0; i < objs.size(); ++i)
            remap[objs[i]["id"].get<u64>()] = static_cast<u64>(i);
        for (auto& o : objs)
        {
            o["id"] = remap[o["id"].get<u64>()];
            if (!o["parent"].is_null())
                o["parent"] = remap[o["parent"].get<u64>()];
        }
    }
    if (j.contains("activeCamera") && !j["activeCamera"].is_null())
        j["activeCamera"] = remap[j["activeCamera"].get<u64>()];
    return j.dump(2);
}

} // namespace

VTEST(play_cubo_cai_e_assenta)
{
    PlayTestScene t;
    VTEST_CHECK(t.cmds.EnterPlay());
    VTEST_CHECK(t.cmds.PlayStateNow() == ved::PlayState::Playing);

    for (int i = 0; i < 300; ++i) t.cmds.TickPlay(1.0f / 60.0f); // 5 s

    const f32 y = t.scene.Find(t.cube)->GetTransform()->position.y;
    std::printf("    cubo após 5 s: y=%.3f (esperado ~0.5)\n",
                static_cast<double>(y));
    VTEST_CHECK(y > 0.42f && y < 0.60f);
    VTEST_CHECK(t.cmds.CorePlayMode().Stats().physicsSteps >= 290);
    t.cmds.StopPlay();
    VTEST_CHECK(t.cmds.PlayStateNow() == ved::PlayState::Stopped);
}

VTEST(play_trigger_dispara)
{
    PlayTestScene t;
    VTEST_CHECK(t.cmds.EnterPlay());
    for (int i = 0; i < 120; ++i) t.cmds.TickPlay(1.0f / 60.0f); // 2 s
    const u32 ev = t.cmds.CorePlayMode().Stats().triggerEvents;
    std::printf("    eventos de trigger: %u\n", static_cast<unsigned>(ev));
    VTEST_CHECK(ev > 0);
    t.cmds.StopPlay();
}

VTEST(play_stop_restauro_exacto_e_dirty)
{
    PlayTestScene t;
    // altera algo antes (dirty fica marcado — o play não pode mexer-lhe)
    t.ed.Select(t.cube);
    t.cmds.RenameSelected("CuboGrande");
    const bool dirtyAntes = t.cmds.Dirty();

    std::string antes;
    VTEST_CHECK(ved::SceneSerializer::SaveToString(t.scene, &antes));

    VTEST_CHECK(t.cmds.EnterPlay());
    for (int i = 0; i < 180; ++i) t.cmds.TickPlay(1.0f / 60.0f); // 3 s
    t.cmds.StopPlay();

    std::string depois;
    VTEST_CHECK(ved::SceneSerializer::SaveToString(t.scene, &depois));

    // estrutura idêntica (ids normalizados pela ordem de criação)
    const bool igual = (Normalize(antes) == Normalize(depois));
    std::printf("    cena após play/stop: %s\n",
                igual ? "IDENTICA" : "ALTERADA");
    VTEST_CHECK(igual);
    // dirty INALTERADO pelo ciclo play/stop
    VTEST_CHECK(t.cmds.Dirty() == dirtyAntes);
    // o nome editado antes do play sobreviveu ao restauro
    VTEST_CHECK(t.scene.FindByName("CuboGrande") != nullptr);
}

VTEST(play_pausa_congela)
{
    PlayTestScene t;
    VTEST_CHECK(t.cmds.EnterPlay());
    t.cmds.PausePlay();
    VTEST_CHECK(t.cmds.PlayStateNow() == ved::PlayState::Paused);
    const f32 yPausa =
        t.scene.Find(t.cube)->GetTransform()->position.y;
    for (int i = 0; i < 120; ++i) t.cmds.TickPlay(1.0f / 60.0f);
    const f32 y2 =
        t.scene.Find(t.cube)->GetTransform()->position.y;
    VTEST_CHECK(std::abs(y2 - yPausa) < 0.001f); // congelado
    t.cmds.ResumePlay();
    VTEST_CHECK(t.cmds.PlayStateNow() == ved::PlayState::Playing);
    for (int i = 0; i < 60; ++i) t.cmds.TickPlay(1.0f / 60.0f);
    const f32 y3 =
        t.scene.Find(t.cube)->GetTransform()->position.y;
    VTEST_CHECK(y3 < yPausa - 0.1f); // retomou a queda
    t.cmds.StopPlay();
}

VTEST(play_gravidade_por_corpo_e_desligados)
{
    PlayTestScene t;
    // corpo com gravidade DESLIGADA: não cai
    if (auto* o = t.scene.Find(t.cube))
        o->FindComponent<vygo::vo::VBody>()->gravityOn = false;
    // corpo DESACTIVADO: nem entra no mundo
    if (auto* o = t.scene.Find(t.ground))
        o->FindComponent<vygo::vo::VBody>()->SetEnabled(false);

    VTEST_CHECK(t.cmds.EnterPlay());
    for (int i = 0; i < 60; ++i) t.cmds.TickPlay(1.0f / 60.0f);
    const f32 y =
        t.scene.Find(t.cube)->GetTransform()->position.y;
    VTEST_CHECK(std::abs(y - 5.0f) < 0.01f); // no ar
    t.cmds.StopPlay();
}

VTEST(play_malha_forca_estatica)
{
    PlayTestScene t;
    // colisor de MALHA num corpo rígido: rebaixado a estático (nunca
    // cai); sem triângulos do provider fica ignorado — ligamos um
    // provider trivial que devolve um quad em y=0
    if (auto* o = t.scene.Find(t.cube))
    {
        auto* c = o->FindComponent<vygo::vo::VCollider>();
        c->shape = 4;
        c->meshName = "cube";
    }
    t.cmds.CorePlayMode().BindMeshTriangles(nullptr,
        [](void*, const std::string&, std::vector<f32>* out)
        {
            out->assign({
                -5.0f, 0.0f, -5.0f,  -5.0f, 0.0f, 5.0f,  5.0f, 0.0f, -5.0f,
                 5.0f, 0.0f, -5.0f,  -5.0f, 0.0f, 5.0f,  5.0f, 0.0f, 5.0f,
            });
            return true;
        });
    VTEST_CHECK(t.cmds.EnterPlay());
    for (int i = 0; i < 120; ++i) t.cmds.TickPlay(1.0f / 60.0f);
    const f32 y =
        t.scene.Find(t.cube)->GetTransform()->position.y;
    std::printf("    malha+rigido rebaixado: y=%.3f (esperado 5)\n",
                static_cast<double>(y));
    VTEST_CHECK(std::abs(y - 5.0f) < 0.01f); // estático => não cai
    t.cmds.StopPlay();
}


// ------------------------------------------------- bloco 5: gravar/reabrir

VTEST(fase4_gravar_e_reabrir_disco)
{
    // BLOCO 5/ACEITE: corpos e colisores gravam em DISCO e reabrem —
    // com hierarquia (pai/filho) e câmara activa.
    vs::SceneManager scene("GravarReabrir");
    ved::Editor ed;
    ed.BindScene(&scene);

    const vc::ObjectId pai = scene.CreateObject("Pai");
    const vc::ObjectId filho = scene.CreateChild(pai, "Filho");
    VTEST_CHECK(ed.AddComponent(pai, "body"));
    VTEST_CHECK(ed.AddComponent(pai, "collider_box"));
    if (auto* o = scene.Find(pai))
    {
        auto* b = o->FindComponent<vygo::vo::VBody>();
        b->type = 2; // cinemático
        b->mass = 7.0f;
        auto* c = o->FindComponent<vygo::vo::VCollider>();
        c->size = {2.0f, 1.0f, 0.5f};
        c->offset = {0.5f, 0.5f, 0.5f};
        c->trigger = true;
        o->GetTransform()->position = {1.0f, 2.0f, 3.0f};
    }
    VTEST_CHECK(ed.AddComponent(filho, "collider_sphere"));
    const vc::ObjectId camId = scene.CreateObject("MainCamera");
    if (auto* o = scene.Find(camId))
    {
        o->AddComponent<vygo::vo::VCamera>();
        scene.SetActiveCamera(camId);
    }

    // caminho TEMPORÁRIO da plataforma (nunca fixo no código — regra
    // do projecto: os caminhos passam pela camada certa; em testes usa-
    // se temp_directory_path(), que é por definição da plataforma)
    const std::string path =
        (std::filesystem::temp_directory_path()
         / "vygo_fase4_roundtrip.vscene").string();
    ved::SerializeStats stats;
    VTEST_CHECK(ved::SceneSerializer::Save(scene, path, &stats));

    vs::SceneManager reaberta("Reaberta");
    ved::SerializeStats stats2;
    VTEST_CHECK(ved::SceneSerializer::Load(reaberta, path, &stats2));
    VTEST_CHECK(reaberta.ObjectCount() == 3);

    vo::VObject* pai2 = reaberta.FindByName("Pai");
    VTEST_CHECK(pai2 != nullptr);
    if (pai2 != nullptr)
    {
        const auto* b = pai2->FindComponent<vygo::vo::VBody>();
        VTEST_CHECK(b != nullptr);
        if (b != nullptr)
        {
            VTEST_CHECK(b->type == 2);
            VTEST_CHECK(std::abs(b->mass - 7.0f) < 0.001f);
        }
        const auto* c = pai2->FindComponent<vygo::vo::VCollider>();
        VTEST_CHECK(c != nullptr);
        if (c != nullptr)
        {
            VTEST_CHECK(std::abs(c->size.x - 2.0f) < 0.001f);
            VTEST_CHECK(std::abs(c->offset.y - 0.5f) < 0.001f);
            VTEST_CHECK(c->trigger);
        }
        // hierarquia preservada
        VTEST_CHECK(pai2->Children().size() == 1);
        VTEST_CHECK(std::string(pai2->Children()[0]->Name()) == "Filho");
        // transform preservado
        VTEST_CHECK(std::abs(pai2->GetTransform()->position.x - 1.0f)
                    < 0.001f);
    }
    // câmara activa reaberta
    VTEST_CHECK(reaberta.ActiveCamera() != vc::kInvalidObjectId);
    if (vo::VObject* cam2 = reaberta.Find(reaberta.ActiveCamera()))
        VTEST_CHECK(cam2->FindComponent<vygo::vo::VCamera>() != nullptr);

    std::filesystem::remove(path);
}

VTEST(fase4_cena_antiga_com_hierarquia_abre)
{
    // cenas ANTIGAS (v1, sem física, com hierarquia) continuam a abrir
    const std::string antiga = R"JSON({
      "vygo_scene": true, "version": 1, "name": "AntigaComFilhos",
      "objects": [
        { "id": 1, "name": "Raiz", "parent": null,
          "components": [
            { "type": "VTransform", "position": [0,0,0],
              "rotationQuat": [0,0,0,1], "scale": [2,2,2] } ] },
        { "id": 2, "name": "Filho", "parent": 1,
          "components": [
            { "type": "VTransform", "position": [1,1,0],
              "rotationQuat": [0,0,0,1], "scale": [1,1,1] },
            { "type": "VMeshRenderer", "mesh": "sphere", "material": "" } ] },
        { "id": 9, "name": "Lampada", "parent": null,
          "components": [
            { "type": "VTransform", "position": [0,5,0],
              "rotationQuat": [0,0,0,1], "scale": [1,1,1] },
            { "type": "VLight", "lightType": 1, "color": [1,1,1],
              "intensity": 2.0, "range": 8, "direction": [0,-1,0],
              "enabled": true } ] }
      ],
      "activeCamera": null
    })JSON";
    vs::SceneManager scene("Antiga");
    VTEST_CHECK(ved::SceneSerializer::LoadFromString(scene, antiga));
    VTEST_CHECK(scene.ObjectCount() == 3);
    vo::VObject* raiz = scene.FindByName("Raiz");
    VTEST_CHECK(raiz != nullptr);
    if (raiz != nullptr)
    {
        VTEST_CHECK(raiz->Children().size() == 1);
        VTEST_CHECK(raiz->GetTransform()->scale.x == 2.0f);
        // sem física recriada
        VTEST_CHECK(raiz->FindComponent<vygo::vo::VBody>() == nullptr);
        VTEST_CHECK(raiz->FindComponent<vygo::vo::VCollider>() == nullptr);
    }
    if (vo::VObject* l = scene.FindByName("Lampada"))
        VTEST_CHECK(l->FindComponent<vygo::vo::VLight>() != nullptr);
}


// ------------------------------------------------- FASE5/P2: caixas finas
// "Invalid convex radius": meia-altura < 0.05 (default) falhava a
// criação da forma e o objecto ficava SEM COLISÃO (atravessava o chão).

VTEST(fisica_caixa_fina_cria_e_assenta)
{
    PhysicsWorld w;
    VTEST_CHECK(w.Initialize());
    // chão
    BodyDef floor;
    floor.motion = MotionType::Static;
    floor.position = {0.0f, -0.5f, 0.0f};
    floor.shape.kind = ShapeKind::Box;
    floor.shape.halfExtents = {50.0f, 0.5f, 50.0f};
    VTEST_CHECK(w.AddBody(floor) != 0);

    // caixa FINA (meia-altura 0.02 < convex radius default 0.05):
    // ANTES: AddBody devolvia 0 (forma inválida — atravessava o chão)
    BodyDef fina;
    fina.motion = MotionType::Rigid;
    fina.position = {0.0f, 3.0f, 0.0f};
    fina.shape.kind = ShapeKind::Box;
    fina.shape.halfExtents = {0.5f, 0.02f, 0.5f};
    fina.debugName = "Painel";
    const u32 h = w.AddBody(fina);
    VTEST_CHECK(h != 0);

    SimulateSeconds(w, 4.0f);
    Vec3 pos;
    VTEST_CHECK(w.GetPose(h, &pos, nullptr));
    // chão com topo em y=0; convex=0.01 => half efectivo 0.01: assenta
    // com o centro a ~0.01 acima do chão (o Jolt subtrai o convex)
    std::printf("    caixa fina: y=%.3f (esperado ~0.010)\n",
                static_cast<double>(pos.y));
    VTEST_CHECK(pos.y > -0.02f && pos.y < 0.05f);
    VTEST_CHECK(w.Velocity(h).Length() < 0.05f); // parada
    w.Shutdown();
}

VTEST(play_plano_sem_collider_nao_atravessa)
{
    // regressão do "atravessar o chão": primitiva PLANE com VBody SEM
    // VCollider — a caixa implícita usa os extents da mesh do plano
    // (0.5, 0.02, 0.5): ANTES o corpo falhava a criar (convex radius)
    // e o cubo caía através do chão; agora assenta.
    PlayTestScene t;
    // provider de extents: o plano é FINO (0.02) e o cubo normal (0.5)
    t.cmds.CorePlayMode().BindMeshExtents(nullptr,
        [](void*, const std::string& name) -> vc::math::Vec3
        {
            if (name == "plane") return {0.5f, 0.02f, 0.5f};
            return {0.5f, 0.5f, 0.5f};
        });
    // substitui o chão: objecto Plane com corpo estático, SEM colisor
    if (vo::VObject* g = t.scene.Find(t.ground))
    {
        g->RemoveComponent<vygo::vo::VCollider>();
        if (auto* mr = g->AddComponent<vygo::vo::VMeshRenderer>())
            mr->meshName = "plane";
        g->GetTransform()->position = {0.0f, 0.0f, 0.0f};
        g->GetTransform()->scale = {40.0f, 1.0f, 40.0f};
    }
    VTEST_CHECK(t.cmds.EnterPlay());
    for (int i = 0; i < 300; ++i) t.cmds.TickPlay(1.0f / 60.0f); // 5 s
    const f32 y = t.scene.Find(t.cube)->GetTransform()->position.y;
    std::printf("    cubo sobre o plano-fino: y=%.3f (esperado ~0.46)\n",
                static_cast<double>(y));
    VTEST_CHECK(y > 0.35f && y < 0.55f); // ASSENTOU (antes: caía ao infinito)
    t.cmds.StopPlay();
}

VTEST(play_forma_invalida_avisa_com_nome)
{
    // FASE5/P2: forma que falha => aviso no terminal COM O NOME do
    // objecto (VPH-212), nunca silêncio
    PlayTestScene t;
    // objecto com colisor de MALHA cujos triângulos são todos
    // degenerados (um ponto) — a malha "não tem triângulos" válidos
    const vc::ObjectId bad = t.scene.CreateObject("Piso Ruim");
    if (vo::VObject* o = t.scene.Find(bad))
    {
        if (auto* b = o->AddComponent<vygo::vo::VBody>()) b->type = 1;
        if (auto* c = o->AddComponent<vygo::vo::VCollider>())
        {
            c->shape = 4; // malha
            c->meshName = "degenerada";
        }
        o->GetTransform()->position = {10.0f, 5.0f, 10.0f};
    }
    // provider que devolve "triângulos" num único ponto (degenerados)
    t.cmds.CorePlayMode().BindMeshTriangles(nullptr,
        [](void*, const std::string& name, std::vector<f32>* out)
        {
            if (name != "degenerada") return false;
            out->assign(9, 1.0f); // 1 triângulo, 3 vértices iguais
            return true;
        });
    // hub REAL: o aviso tem de chegar ao terminal (ring)
    std::unique_ptr<vygo::vd::DiagnosticsHub> hub =
        vygo::vd::DiagnosticsHub::CreateDefault(false);
    t.cmds.CorePlayMode().BindDiagnostics(hub.get());

    VTEST_CHECK(t.cmds.EnterPlay());
    for (int i = 0; i < 30; ++i) t.cmds.TickPlay(1.0f / 60.0f);

    bool avisou = false;
    if (const vygo::vd::RingBufferSink* ring = hub->Ring())
        for (const vygo::vd::Record& r : ring->Records())
            if (r.message.find("Piso Ruim") != std::string::npos &&
                r.message.find("colisao") != std::string::npos)
            { avisou = true; std::printf("    aviso: %s\n",
                                         r.message.c_str()); break; }
    VTEST_CHECK(avisou);
    t.cmds.StopPlay();
}


// ------------------------------------------------- FASE5/P3: userData u64
// ObjectId.Packed() é u64 (geração<<32|índice); era truncado para u32
// e o PlayMode fazia >>32 sobre o TRUNCADO => geração 0 => Find falha
// => triggers mostravam '?' no terminal. A cadeia inteira é agora u64.

VTEST(fisica_userdata_64bits_ida_e_volta)
{
    PhysicsWorld w;
    VTEST_CHECK(w.Initialize());
    // sensor estático com userData 64-bit COM GERAÇÃO ALTA
    BodyDef sensor;
    sensor.motion = MotionType::Static;
    sensor.position = {0.0f, 5.0f, 0.0f};
    sensor.shape.kind = ShapeKind::Box;
    sensor.shape.halfExtents = {2.0f, 1.0f, 2.0f};
    sensor.trigger = true;
    sensor.userData = 0xABCD'0001'2345'6789ull; // 64-bit completo
    VTEST_CHECK(w.AddBody(sensor) != 0);

    BodyDef faller = MakeBox(MotionType::Rigid, {0.0f, 12.0f, 0.0f},
                             0.5f, 7);
    faller.userData = 0xFFFF'FFFF'0000'0007ull;
    VTEST_CHECK(w.AddBody(faller) != 0);

    std::vector<TriggerEvent> events;
    bool got64 = false;
    for (u32 i = 0; i < 240; ++i)
    {
        w.StepFixed();
        w.TakeTriggerEvents(&events);
        for (const TriggerEvent& e : events)
        {
            if (e.sensorUserData == 0xABCD'0001'2345'6789ull &&
                e.otherUserData == 0xFFFF'FFFF'0000'0007ull)
                got64 = true; // 64 bits INTEIROS, sem truncamento
        }
        events.clear();
    }
    VTEST_CHECK(got64);
    w.Shutdown();
}

VTEST(play_trigger_mostra_nomes_reais)
{
    // FASE5/P3: o terminal do play mostra os NOMES dos objectos no
    // evento de trigger ('Volume' disparou com 'Cubo') — antes da
    // correção mostrava '?' (a geração do ObjectId perdia-se no u32)
    PlayTestScene t;
    std::unique_ptr<vygo::vd::DiagnosticsHub> hub =
        vygo::vd::DiagnosticsHub::CreateDefault(false);
    t.cmds.CorePlayMode().BindDiagnostics(hub.get());

    VTEST_CHECK(t.cmds.EnterPlay());
    for (int i = 0; i < 120; ++i) t.cmds.TickPlay(1.0f / 60.0f);

    bool nomesReais = false;
    if (const vygo::vd::RingBufferSink* ring = hub->Ring())
        for (const vygo::vd::Record& r : ring->Records())
        {
            const std::string& m = r.message;
            const bool temVolume = m.find("TRIGGER: 'Volume'") !=
                std::string::npos;
            const bool semInterrogacao =
                m.find("?") == std::string::npos;
            if (temVolume && semInterrogacao &&
                (m.find("disparou com 'Cubo'") != std::string::npos ||
                 m.find("saiu de 'Cubo'") != std::string::npos))
            {
                nomesReais = true;
                std::printf("    trigger: %s\n", m.c_str());
                break;
            }
        }
    VTEST_CHECK(nomesReais);
    t.cmds.StopPlay();
}


// ------------------------------------------------- FASE5/P4: plano só estático
// PlaneShape do Jolt não é dinâmico; corpo rígido/cinemático com
// colisor de PLANO era ACEITE (comportamento indefinido) — agora é
// REBAIXADO a estático com aviso, como a malha.

VTEST(play_plano_rebaixa_rigido_com_aviso)
{
    PlayTestScene t;
    std::unique_ptr<vygo::vd::DiagnosticsHub> hub =
        vygo::vd::DiagnosticsHub::CreateDefault(false);
    t.cmds.CorePlayMode().BindDiagnostics(hub.get());

    // cubo RÍGIDO com colisor de PLANO: rebaixado a estático
    if (vo::VObject* o = t.scene.Find(t.cube))
    {
        auto* b = o->FindComponent<vygo::vo::VBody>();
        b->type = 1; // rígido
        auto* c = o->FindComponent<vygo::vo::VCollider>();
        c->shape = 3; // plano
        c->size = {4.0f, 0.0f, 0.0f};
    }
    VTEST_CHECK(t.cmds.EnterPlay());
    for (int i = 0; i < 120; ++i) t.cmds.TickPlay(1.0f / 60.0f); // 2 s
    const f32 y = t.scene.Find(t.cube)->GetTransform()->position.y;
    std::printf("    rígido+plano rebaixado: y=%.3f (esperado 5)\n",
                static_cast<double>(y));
    VTEST_CHECK(std::abs(y - 5.0f) < 0.01f); // estático => não cai
    t.cmds.StopPlay();

    // aviso com o nome no terminal (VPH-213)
    bool avisou = false;
    if (const vygo::vd::RingBufferSink* ring = hub->Ring())
        for (const vygo::vd::Record& r : ring->Records())
            if (r.message.find("Cubo") != std::string::npos &&
                r.message.find("plano") != std::string::npos &&
                r.message.find("estatico") != std::string::npos)
            {
                avisou = true;
                std::printf("    aviso: %s\n", r.message.c_str());
                break;
            }
    VTEST_CHECK(avisou);

    // CINEMÁTICO com plano: também rebaixado.
    // (FASE5/P4: o StopPlay repõe a cena com IDs NOVOS — o 't.cube'
    // antigo está OBSOLETO após o restauro; procurar por NOME.)
    vo::VObject* cubo = t.scene.FindByName("Cubo");
    VTEST_CHECK(cubo != nullptr);
    if (cubo != nullptr)
        if (auto* b = cubo->FindComponent<vygo::vo::VBody>())
            b->type = 2; // cinemático
    VTEST_CHECK(t.cmds.EnterPlay());
    for (int i = 0; i < 60; ++i) t.cmds.TickPlay(1.0f / 60.0f);
    const f32 y2 = cubo != nullptr ? cubo->GetTransform()->position.y
                                   : -999.0f;
    std::printf("    cinemático+plano rebaixado: y=%.3f (esperado 5)\n",
                static_cast<double>(y2));
    VTEST_CHECK(std::abs(y2 - 5.0f) < 0.01f); // não cai
    t.cmds.StopPlay();

    // o aviso (VPH-213) repete na sessão cinemática — rígido + cinemático
    int avisos213 = 0;
    if (const vygo::vd::RingBufferSink* ring = hub->Ring())
        for (const vygo::vd::Record& r : ring->Records())
            if (r.message.find("Cubo") != std::string::npos &&
                r.message.find("plano") != std::string::npos &&
                r.message.find("estatico") != std::string::npos)
                ++avisos213;
    VTEST_CHECK(avisos213 >= 2);
}

// FASE5/P5: sair da app durante o play NÃO salta o autosave — grava
// a cena de ANTES do play (o snapshot do PlayMode), NUNCA o estado
// simulado, e preserva o indicador de alterações.
VTEST(play_autosave_durante_play_grava_pre_play)
{
    vs::SceneManager scene("AutoPlay");
    ved::Editor ed;
    ed.BindScene(&scene);
    ved::EditorCommands cmds;
    cmds.BindScene(&scene);
    cmds.BindEditor(&ed);

    // projecto real em TEMP — caminhos relativos pela MESMA camada do
    // editor (ProjectManager::ResolvePath; nada hardcoded no core)
    const std::string root =
        (std::filesystem::temp_directory_path()
         / "vygo_fase5_autosave_proj").string();
    std::filesystem::create_directories(root + "/Scenes");
    ved::ProjectDesc proj;
    proj.rootDir = root;
    cmds.BindProject(&proj);

    // chão estático + cubo RÍGIDO em y=5
    const vc::ObjectId chao = scene.CreateObject("Chao");
    if (vo::VObject* g = scene.Find(chao))
    {
        if (auto* b = g->AddComponent<vygo::vo::VBody>()) b->type = 0;
        if (auto* c = g->AddComponent<vygo::vo::VCollider>())
        {
            c->shape = 3; // plano
            c->size = {10.0f, 0.0f, 0.0f};
        }
    }
    const vc::ObjectId cubo = scene.CreateObject("Cubo");
    if (vo::VObject* o = scene.Find(cubo))
    {
        if (auto* mr = o->AddComponent<vygo::vo::VMeshRenderer>())
            mr->meshName = "cube";
        if (auto* b = o->AddComponent<vygo::vo::VBody>()) b->type = 1;
        if (auto* c = o->AddComponent<vygo::vo::VCollider>()) c->shape = 0;
        o->GetTransform()->position = {0.0f, 5.0f, 0.0f};
    }

    // gravação normal: cena viva no disco, sem alterações pendentes
    VTEST_CHECK(cmds.SaveScene());
    VTEST_CHECK(!cmds.Dirty());

    // alteração por gravar ANTES do play (tem de entrar no snapshot)
    VTEST_CHECK(cmds.CreateObjectWithMesh("Extra", "")
                 != vc::kInvalidObjectId);
    VTEST_CHECK(cmds.Dirty());

    // entra em play e deixa o cubo CAIR (estado simulado ≠ pré-play)
    VTEST_CHECK(cmds.EnterPlay());
    for (int i = 0; i < 120; ++i) cmds.TickPlay(1.0f / 60.0f); // 2 s
    if (vo::VObject* o = scene.Find(cubo))
        std::printf("    durante o play: cubo y=%.3f (caiu)\n",
                    static_cast<double>(o->GetTransform()->position.y));
    VTEST_CHECK(scene.Find(cubo) != nullptr);
    VTEST_CHECK(scene.Find(cubo)->GetTransform()->position.y < 4.0f);

    // AUTOSAVE em background DURANTE o play (o que o onPause faz) —
    // antes era ignorado ("a jogar"); agora grava o snapshot pré-play
    VTEST_CHECK(cmds.BackgroundSave());
    // o indicador de alterações fica EXACTAMENTE como estava
    VTEST_CHECK(cmds.Dirty());

    // o disco tem a cena PRÉ-PLAY: cubo em y=5 (não a posição simulada)
    // e o "Extra" criado antes do play
    vs::SceneManager disco("Disco");
    VTEST_CHECK(ved::SceneSerializer::Load(disco,
                                           root + "/Scenes/Main.vscene"));
    vo::VObject* cuboDisco = disco.FindByName("Cubo");
    VTEST_CHECK(cuboDisco != nullptr);
    if (cuboDisco != nullptr)
    {
        const f32 yDisco = cuboDisco->GetTransform()->position.y;
        std::printf("    disco durante o play: cubo y=%.3f (esperado 5)\n",
                    static_cast<double>(yDisco));
        VTEST_CHECK(std::abs(yDisco - 5.0f) < 0.01f);
    }
    VTEST_CHECK(disco.FindByName("Extra") != nullptr);

    // parado: o autosave volta ao normal — grava a cena viva e MARCA
    // gravada (dirty false)
    cmds.StopPlay();
    VTEST_CHECK(cmds.BackgroundSave());
    VTEST_CHECK(!cmds.Dirty());
}

int main()
{
    return vtest::RunAll("FASE4-Fisica");
}
