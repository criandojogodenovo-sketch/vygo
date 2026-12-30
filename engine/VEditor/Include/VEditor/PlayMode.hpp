// VYGO Engine — VEditor/PlayMode.hpp
// FASE 4 (bloco 4): MODO PLAY partilhado (Android/Windows/Linux).
//
// Play / Pausa / Parar sobre o núcleo VPhysics (Jolt):
//   - EnterPlay: fotografa a cena (JSON em memória) e cria o mundo de
//     física a partir dos componentes (VBody + VCollider). Sem VCollider,
//     o corpo usa a caixa da mesh; VCollider trigger SEM corpo entra
//     como sensor estático (é assim que um volume dispara).
//   - Tick(dt): passo fixo 1/60 com acumulador; sincroniza os corpos
//     RÍGIDOS de volta para os VTransform (pais incluídos, via inversa
//     da world matrix do pai). Triggers vão ao terminal (VPH-2xx).
//   - PausePlay/ResumePlay: pausa/continua a simulação.
//   - StopPlay: DESTRÓI a física e repõe a cena EXACTA do snapshot —
//     SEM marcar alterações (o dirty da camada de comandos fica como
//     estava; nada do que aconteceu no Play é gravado).
//   - Em segundo plano (lifecycle != Running) quem chama PAUSA: o
//     hook do editor pára a simulação quando a app sai do primeiro
//     plano (Android onPause) — a simulação nunca avança às escuras.
//
// Sem UI e sem platformincludes: a UI (ImGui e Android Views) só chama
// EditorCommands::EnterPlay/PausePlay/ResumePlay/StopPlay.

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Math.hpp"
#include "VEditor/Editor.hpp"      // MeshHalfExtentsFn
#include "VPhysics/PhysicsWorld.hpp"

#include <string>
#include <unordered_map>
#include <vector>

namespace vygo::vs { class SceneManager; }
namespace vygo::vo { class VObject; }
namespace vygo::vd { class DiagnosticsHub; }

namespace vygo::ved
{

/// Estado do modo play.
enum class PlayState : u8 { Stopped = 0, Playing = 1, Paused = 2 };

/// Estatísticas da sessão de play (overlay/terminal).
struct PlayStats
{
    u32 physicsSteps = 0;  // passos fixos executados
    f32 simSeconds = 0.0f; // tempo simulado
    u32 triggerEvents = 0; // eventos entrar/sair
};

/// Triângulos de uma malha (colisor de malha): o CALLER resolve o nome
/// (asset importado ou builtin) e devolve floats xyz por triângulo.
using MeshTrianglesFn = bool (*)(void* user, const std::string& meshName,
                                 std::vector<f32>* outTriangles);

class PlayMode
{
public:
    PlayMode() = default;
    ~PlayMode() = default;

    VYGO_NON_COPYABLE(PlayMode);

    // ------------------------------------------------------------ binds
    void BindScene(vs::SceneManager* scene) { m_scene = scene; }
    void BindDiagnostics(vd::DiagnosticsHub* diag) { m_diag = diag; }
    /// Provider de meia-largura de malhas (caixa implícita/malha).
    void BindMeshExtents(void* user, Editor::MeshHalfExtentsFn fn)
    {
        m_extUser = user;
        m_extFn = fn;
    }
    /// Provider de triângulos de malhas (colisor de malha, estático).
    void BindMeshTriangles(void* user, MeshTrianglesFn fn)
    {
        m_triUser = user;
        m_triFn = fn;
    }

    // ------------------------------------------------------------ estado
    [[nodiscard]] PlayState State() const { return m_state; }
    [[nodiscard]] bool IsActive() const
    {
        return m_state != PlayState::Stopped;
    }
    [[nodiscard]] const PlayStats& Stats() const { return m_stats; }
    /// Física pronta? (false se EnterPlay falhou — o jogo continua sem
    /// física, degradação controlada)
    [[nodiscard]] bool HasPhysics() const
    {
        return m_world != nullptr && m_world->IsValid();
    }
    /// FASE5/P5: a cena de ANTES do play (JSON do EnterPlay) — o
    /// autosave em background grava ESTE snapshot quando a app sai
    /// durante o play, nunca o estado simulado. Vazio quando parado.
    [[nodiscard]] const std::string& Snapshot() const { return m_snapshot; }

    // ------------------------------------------------------------- ciclo
    /// Entra em play. Devolve false se não houver cena ligada (o resto
    /// degrada: sem física joga-se o jogo com a cena parada).
    [[nodiscard]] bool EnterPlay();
    void PausePlay();    // Playing -> Paused
    void ResumePlay();   // Paused -> Playing
    /// Pára e repõe a cena EXACTA (sem marcar alterações).
    void StopPlay();

    /// Avança a simulação (chamado por frame com o dt do relógio — ou
    /// com 1/60 exacto em testes/E2E determinístico).
    void Tick(f32 dt);

    /// Gravidade da simulação (editável futuramente nas definições).
    void SetGravity(const vc::math::Vec3& g);
    [[nodiscard]] vc::math::Vec3 Gravity() const;

private:
    struct BodyLink
    {
        vc::ObjectId objId{};
        u32 handle = 0;
        bool rigid = false;     // sincroniza física -> cena
        bool hasParent = false; // precisa da inversa do pai
    };

    void BuildWorldFromScene();
    void SyncRigidBodiesToScene();
    void ReportTriggersToTerminal();
    [[nodiscard]] static vc::math::Quat RotationOf(
        const vc::math::Mat4& world);

    vs::SceneManager* m_scene = nullptr;
    vd::DiagnosticsHub* m_diag = nullptr;
    PlayState m_state = PlayState::Stopped;

    std::unique_ptr<vph::PhysicsWorld> m_world;
    std::string m_snapshot;             // cena EXACTA pré-play
    std::vector<BodyLink> m_links;      // corpos criados
    PlayStats m_stats{};
    vc::math::Vec3 m_gravity{0.0f, -9.81f, 0.0f};

    void* m_extUser = nullptr;
    Editor::MeshHalfExtentsFn m_extFn = nullptr;
    void* m_triUser = nullptr;
    MeshTrianglesFn m_triFn = nullptr;
};

} // namespace vygo::ved
