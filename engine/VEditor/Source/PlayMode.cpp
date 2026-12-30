// VYGO Engine — VEditor/Source/PlayMode.cpp
// FASE 4 (bloco 4): implementação do MODO PLAY partilhado.

#include "VEditor/PlayMode.hpp"

#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"
#include "VEditor/SceneSerializer.hpp"
#include "VDiagnostics/Diagnostics.hpp"

#include <cstdio>
#include <algorithm>

namespace vygo::ved
{

using namespace vygo::vc::math;

namespace
{

/// Rotação pura da world matrix (colunas ortonormalizadas; a escala é
/// ignorada — os tamanhos dos colisores são escalados à parte).
Quat RotationFromMatrix(const Mat4& m)
{
    // colunas = eixos da base (m[col][row] na convenção VYGO)
    const Vec3 c0{m.m[0][0], m.m[0][1], m.m[0][2]};
    const Vec3 c1{m.m[1][0], m.m[1][1], m.m[1][2]};
    const Vec3 c2{m.m[2][0], m.m[2][1], m.m[2][2]};
    Vec3 x = c0.Normalized();
    Vec3 y = (c1 - x * Vec3::Dot(x, c1)).Normalized();
    const Vec3 z = Vec3::Cross(x, y); // base ortonormal (destro)

    // elementos em notação (linha, coluna): mij => coluna j = eixo
    const f32 m00 = x.x, m10 = x.y, m20 = x.z; // coluna X
    const f32 m01 = y.x, m11 = y.y, m21 = y.z; // coluna Y
    const f32 m02 = z.x, m12 = z.y, m22 = z.z; // coluna Z

    // Shepperd: matriz de rotação -> quaternion
    const f32 tr = m00 + m11 + m22;
    Quat q;
    if (tr > 0.0f)
    {
        const f32 s = std::sqrt(tr + 1.0f) * 2.0f;
        q.w = s * 0.25f;
        q.x = (m21 - m12) / s;
        q.y = (m02 - m20) / s;
        q.z = (m10 - m01) / s;
    }
    else if (m00 > m11 && m00 > m22)
    {
        const f32 s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        q.w = (m21 - m12) / s;
        q.x = s * 0.25f;
        q.y = (m01 + m10) / s;
        q.z = (m02 + m20) / s;
    }
    else if (m11 > m22)
    {
        const f32 s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        q.w = (m02 - m20) / s;
        q.x = (m01 + m10) / s;
        q.y = s * 0.25f;
        q.z = (m12 + m21) / s;
    }
    else
    {
        const f32 s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        q.w = (m10 - m01) / s;
        q.x = (m02 + m20) / s;
        q.y = (m12 + m21) / s;
        q.z = s * 0.25f;
    }
    return q.Normalized();
}

/// Escala por eixo da world matrix (comprimento das colunas).
Vec3 ScaleFromMatrix(const Mat4& m)
{
    const Vec3 c0{m.m[0][0], m.m[0][1], m.m[0][2]};
    const Vec3 c1{m.m[1][0], m.m[1][1], m.m[1][2]};
    const Vec3 c2{m.m[2][0], m.m[2][1], m.m[2][2]};
    return {std::max(c0.Length(), 1e-6f), std::max(c1.Length(), 1e-6f),
            std::max(c2.Length(), 1e-6f)};
}

} // namespace

// ------------------------------------------------------------ ciclo

bool PlayMode::EnterPlay()
{
    if (m_scene == nullptr) return false;
    if (m_state != PlayState::Stopped) StopPlay();

    // 1. fotografia EXACTA da cena (repõe-se no Stop, byte a byte)
    SerializeStats stats;
    SerializeError err = SceneSerializer::SaveToString(*m_scene,
                                                        &m_snapshot,
                                                        &stats);
    if (!err.ok)
    {
        if (m_diag != nullptr)
            m_diag->Report(vd::Severity::Error,
                           VYGO_DIAG_CODE(Physics, 204),
                           "play: falha ao fotografar a cena — " + err.message);
        return false;
    }

    // 2. mundo de física a partir dos componentes
    m_world = std::make_unique<vph::PhysicsWorld>();
    if (!m_world->Initialize(m_gravity))
    {
        m_world.reset();
        if (m_diag != nullptr)
            m_diag->Report(vd::Severity::Warning,
                           VYGO_DIAG_CODE(Physics, 205),
                           "play: física indisponível — jogo corre sem física");
    }

    BuildWorldFromScene();

    m_stats = {};
    m_state = PlayState::Playing;
    if (m_diag != nullptr)
        m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Physics, 200),
                       "MODO PLAY: a jogar (" +
                           std::to_string(m_links.size()) + " corpos, " +
                           std::to_string(m_stats.physicsSteps) + " passos)",
                       {}, "câmara da cena");
    return true;
}

void PlayMode::PausePlay()
{
    if (m_state != PlayState::Playing) return;
    m_state = PlayState::Paused;
    if (m_diag != nullptr)
        m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Physics, 201),
                       "MODO PLAY: pausado");
}

void PlayMode::ResumePlay()
{
    if (m_state != PlayState::Paused) return;
    m_state = PlayState::Playing;
    if (m_diag != nullptr)
        m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Physics, 202),
                       "MODO PLAY: a continuar");
}

void PlayMode::StopPlay()
{
    if (m_state == PlayState::Stopped) return;

    // 1. física fora (corpos destruídos)
    if (m_world != nullptr) m_world->Shutdown();
    m_world.reset();

    // 2. cena reposta EXACTAMENTE (o snapshot gravado no EnterPlay).
    //    NÃO marca alterações: nada aqui passa pela camada de comandos
    //    e a cena recarregada é igual à que existia antes do Play.
    if (!m_snapshot.empty())
    {
        SerializeError err = SceneSerializer::LoadFromString(*m_scene,
                                                             m_snapshot);
        if (!err.ok && m_diag != nullptr)
            m_diag->Report(vd::Severity::Error,
                           VYGO_DIAG_CODE(Physics, 206),
                           "play: falha ao repor a cena — " + err.message);
    }
    m_snapshot.clear();
    m_links.clear();
    m_state = PlayState::Stopped;

    if (m_diag != nullptr)
        m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Physics, 203),
                       "MODO PLAY: parado — cena reposta sem alterações",
                       {}, std::to_string(m_stats.physicsSteps) + " passos, " +
                           std::to_string(m_stats.simSeconds) + " s");
}

// ------------------------------------------------------------- tick

void PlayMode::Tick(f32 dt)
{
    if (m_state != PlayState::Playing || m_world == nullptr) return;
    const u32 steps = m_world->Advance(dt);
    if (steps > 0)
    {
        m_stats.physicsSteps += steps;
        m_stats.simSeconds += static_cast<f32>(steps) *
                              m_world->FixedStep();
        SyncRigidBodiesToScene();
        ReportTriggersToTerminal();
    }
}

void PlayMode::SetGravity(const Vec3& g)
{
    m_gravity = g;
    if (m_world != nullptr) m_world->SetGravity(g);
}

Vec3 PlayMode::Gravity() const
{
    return (m_world != nullptr) ? m_world->Gravity() : m_gravity;
}

// ------------------------------------------------- construção do mundo

void PlayMode::BuildWorldFromScene()
{
    if (m_world == nullptr || m_scene == nullptr) return;

    m_scene->ForEach([&](vo::VObject* obj)
    {
        const auto* body = obj->FindComponent<vo::VBody>();
        const auto* col = obj->FindComponent<vo::VCollider>();
        // participa quem tem corpo OU é um trigger (sensor estático)
        const bool isTriggerOnly = (body == nullptr && col != nullptr &&
                                    col->trigger);
        if (body == nullptr && !isTriggerOnly) return;
        if (col != nullptr && !col->Enabled() && !isTriggerOnly) return;
        if (body != nullptr && !body->Enabled() && !isTriggerOnly) return;

        const Mat4 world = obj->WorldMatrix();
        vph::BodyDef def;
        def.position = {world.m[3][0], world.m[3][1], world.m[3][2]};
        def.rotation = RotationFromMatrix(world);

        // movimento
        vph::MotionType motion = vph::MotionType::Static;
        if (body != nullptr)
        {
            if (!body->Enabled()) return; // corpo desligado: fora do play
            motion = (body->type == 1) ? vph::MotionType::Rigid
                    : (body->type == 2) ? vph::MotionType::Kinematic
                                       : vph::MotionType::Static;
            def.mass = body->mass;
            def.friction = body->friction;
            def.restitution = body->restitution;
            def.gravityOn = body->gravityOn;
        }
        def.motion = motion;
        def.userData = obj->Id().Packed();
        // FASE5/P2: nome para os avisos de falha de forma
        def.debugName = obj->Name().c_str();

        // forma: colisor explícito OU caixa implícita da mesh
        const Vec3 scale = ScaleFromMatrix(world);
        const Vec3 absScale{std::abs(scale.x), std::abs(scale.y),
                           std::abs(scale.z)};
        const f32 uScale = std::max(absScale.x,
                                    std::max(absScale.y, absScale.z));
        bool meshDemoted = false;
        bool planeDemoted = false; // FASE5/P4: plano => só estático
        if (col != nullptr)
        {
            def.trigger = col->trigger;
            def.offset = col->offset;
            def.offsetEulerDeg = col->offsetEulerDeg;
            def.shape.kind = static_cast<vph::ShapeKind>(col->shape);
            switch (col->shape)
            {
            case 1: // esfera (escala uniforme)
                def.shape.radius = std::max(col->size.x, 0.01f) * uScale;
                break;
            case 2: // cápsula (escala uniforme)
                def.shape.radius = std::max(col->size.x, 0.01f) * uScale;
                def.shape.capsuleHalfHeight = std::max(col->size.y, 0.0f)
                                               * uScale;
                break;
            case 3: // plano — FASE5/P4: SÓ ESTÁTICO (o Jolt diz que o
                // PlaneShape "cannot be dynamic"; como na malha, o corpo
                // não-estático é REBAIXADO com aviso no terminal)
                if (motion != vph::MotionType::Static)
                {
                    def.motion = vph::MotionType::Static;
                    planeDemoted = true;
                }
                def.shape.halfExtents = {std::max(col->size.x, 0.05f)
                                         * uScale, 0.0f, 0.0f};
                break;
            case 4: // malha — SÓ ESTÁTICA (regra do Jolt): rebaixa
                if (motion != vph::MotionType::Static)
                {
                    def.motion = vph::MotionType::Static;
                    meshDemoted = true;
                }
                break;
            default: // caixa (escala por eixo)
                def.shape.halfExtents = {
                    std::max(col->size.x, 0.01f) * absScale.x,
                    std::max(col->size.y, 0.01f) * absScale.y,
                    std::max(col->size.z, 0.01f) * absScale.z};
                break;
            }
            if (col->shape == 4)
            {
                // triângulos no espaço do CORPO: M = inv(pose) * world
                // (a escala dos pais/objecto fica embutida nos vértices)
                std::vector<f32> tris;
                if (m_triFn != nullptr &&
                    m_triFn(m_triUser, col->meshName, &tris) &&
                    tris.size() >= 9)
                {
                    const Mat4 pose = Mat4::Compose(
                        def.position, def.rotation, Vec3::One());
                    const Mat4 m = Mat4::Inverse(pose) * world;
                    std::vector<f32> baked(tris.size());
                    for (usize i = 0; i + 2 < tris.size(); i += 3)
                    {
                        const Vec4 p = m * Vec4(tris[i], tris[i + 1],
                                                tris[i + 2], 1.0f);
                        baked[i] = p.x; baked[i + 1] = p.y;
                        baked[i + 2] = p.z;
                    }
                    def.shape.triangleVerts = baked.data();
                    def.shape.triangleCount =
                        static_cast<u32>(baked.size() / 9);
                    // baked vive nesta stack: AddBody copia AGORA
                    const u32 h = m_world->AddBody(def);
                    if (h == 0 && m_diag != nullptr)
                    {
                        // FASE5/P2: o objecto ficou SEM colisão — aviso
                        // com o nome no terminal (ver VPH-212)
                        m_diag->Report(vd::Severity::Warning,
                            VYGO_DIAG_CODE(Physics, 212),
                            "play: corpo '" + obj->Name() +
                                "' sem colisao (forma invalida)");
                        return;
                    }
                    if (h != 0)
                    {
                        BodyLink link;
                        link.objId = obj->Id();
                        link.handle = h;
                        link.rigid = false; // malha = estática
                        link.hasParent = obj->Parent() != nullptr;
                        m_links.push_back(link);
                    }
                    if (meshDemoted && m_diag != nullptr)
                        m_diag->Report(
                            vd::Severity::Warning,
                            VYGO_DIAG_CODE(Physics, 207),
                            "play: colisor de malha é SÓ ESTÁTICO — corpo '"
                                + obj->Name() + "' rebaixado a estático");
                    return;
                }
                // sem triângulos (asset não carregado): ignora o corpo
                if (m_diag != nullptr)
                    m_diag->Report(vd::Severity::Warning,
                                   VYGO_DIAG_CODE(Physics, 208),
                                   "play: malha '" + col->meshName +
                                       "' sem triângulos — corpo '" +
                                       obj->Name() + "' ignorado");
                return;
            }
        }
        else
        {
            // caixa implícita: meia-largura da mesh (provider/builtin)
            const auto* mr = obj->FindComponent<vo::VMeshRenderer>();
            Vec3 he{0.5f, 0.5f, 0.5f};
            if (mr != nullptr && m_extFn != nullptr)
            {
                const Vec3 ext = m_extFn(m_extUser, mr->meshName);
                if (ext.x > 0 && ext.y > 0 && ext.z > 0) he = ext;
            }
            def.shape.kind = vph::ShapeKind::Box;
            def.shape.halfExtents = {std::max(he.x, 0.01f) * absScale.x,
                                     std::max(he.y, 0.01f) * absScale.y,
                                     std::max(he.z, 0.01f) * absScale.z};
        }

        // FASE5/P4: aviso de rebaixo do PLANO (mesma política da malha)
        if (planeDemoted && m_diag != nullptr)
            m_diag->Report(vd::Severity::Warning,
                VYGO_DIAG_CODE(Physics, 213),
                "play: colisor de plano e SO ESTATICO — corpo '" +
                    obj->Name() + "' rebaixado a estatico");

        const u32 h = m_world->AddBody(def);
        if (h == 0)
        {
            // FASE5/P2: o objecto ficou SEM colisão — aviso com o nome
            // no terminal (VPH-212), nunca silêncio
            if (m_diag != nullptr)
                m_diag->Report(vd::Severity::Warning,
                    VYGO_DIAG_CODE(Physics, 212),
                    "play: corpo '" + obj->Name() +
                        "' sem colisao (forma invalida)");
            return;
        }
        BodyLink link;
        link.objId = obj->Id();
        link.handle = h;
        link.rigid = (def.motion == vph::MotionType::Rigid);
        link.hasParent = obj->Parent() != nullptr;
        m_links.push_back(link);
    });
}

// ------------------------------------------------- física -> cena

void PlayMode::SyncRigidBodiesToScene()
{
    for (const BodyLink& link : m_links)
    {
        if (!link.rigid || m_scene == nullptr) continue;
        vo::VObject* obj = m_scene->Find(link.objId);
        if (obj == nullptr) continue;

        Vec3 pos;
        Quat rot;
        if (!m_world->GetPose(link.handle, &pos, &rot)) continue;

        vo::VTransform* t = obj->GetTransform();
        if (!link.hasParent)
        {
            t->position = pos;
            t->rotation = rot;
        }
        else
        {
            // local = inversa da world do pai ∘ (pos,rot) do mundo
            const Mat4 parentWorld = obj->Parent()->WorldMatrix();
            const Vec4 lp = Mat4::Inverse(parentWorld) * Vec4(pos, 1.0f);
            t->position = {lp.x, lp.y, lp.z};
            t->rotation = RotationFromMatrix(parentWorld).Conjugated()
                          * rot;
        }
        // escala mantém-se (a física não escala objectos)
    }
}

void PlayMode::ReportTriggersToTerminal()
{
    if (m_world == nullptr) return;
    std::vector<vph::TriggerEvent> events;
    m_world->TakeTriggerEvents(&events);
    if (events.empty()) return;

    for (const vph::TriggerEvent& e : events)
    {
        if (m_scene == nullptr) continue;
        // FASE5/P3: casts EXPLICITOS u64 -> u32 — o braced-init com
        // expressões u64 era NARROWING (erro no clang/NDK; o gcc local
        // só avisava e passava)
        const u32 sensorIdx = static_cast<u32>(e.sensorUserData
                                               & 0xFFFF'FFFFu);
        const u32 sensorGen = static_cast<u32>(e.sensorUserData >> 32);
        const u32 otherIdx  = static_cast<u32>(e.otherUserData
                                               & 0xFFFF'FFFFu);
        const u32 otherGen  = static_cast<u32>(e.otherUserData >> 32);
        const vc::ObjectId sensorId{sensorIdx, sensorGen};
        const vc::ObjectId otherId{otherIdx, otherGen};
        const vo::VObject* s = m_scene->Find(sensorId);
        const vo::VObject* o = m_scene->Find(otherId);
        const std::string sn = (s != nullptr) ? s->Name() : "?";
        const std::string on = (o != nullptr) ? o->Name() : "?";
        ++m_stats.triggerEvents;
        if (m_diag != nullptr)
        {
            const u16 trigCode = e.entered ? 210 : 211; // u16: sem narrowing
            m_diag->Report(vd::Severity::Info,
                           VYGO_DIAG_CODE(Physics, trigCode),
                           std::string("TRIGGER: '") + sn + "' " +
                               (e.entered ? "disparou com '" : "saiu de '")
                               + on + "'",
                           {}, "bloco 4");
        }
    }
}

} // namespace vygo::ved
