// VYGO Engine — VPhysics/PhysicsWorld.hpp
// FASE 4: núcleo de física partilhado (Android/Windows/Linux) sobre o
// Jolt Physics 5.3 (MIT, third_party/jolt).
//
// Contrato:
//   - PASSO FIXO (1/60 s por defeito) com acumulador — Advance(dt)
//     executa 0..N passos fixos; nunca um passo de duração variável.
//   - Gravidade global configurável (por defeito (0, -9.81, 0), Y-up).
//   - Corpos: estático (imóvel), rígido (massa, atrito, ressalto,
//     gravidade por corpo ligada/desligada) e cinemático (empurra, não
//     é empurrado, ignora gravidade).
//   - Formas: caixa, esfera, cápsula, plano e malha (só estática).
//   - Triggers (sensores): não bloqueiam; geram eventos entrar/sair.
//   - Dormência automática (um corpo pardo fica a zero custo).
//
// Camadas: este módulo NÃO conhece VObjects/VScene/VEditor/VRenderer —
// recebe descrições puras (BodyDef) e devolve estado puro (posição/
// rotação/velocidade). Quem mapeia para a cena é a camada de cima
// (EditorCommands/PlayMode, FASE 4 bloco 4). O Jolt fica escondido
// atrás de um pimpl: nenhum header da VYGO inclui Jolt.

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Macros.hpp"
#include "VCore/Math.hpp"

#include <memory>
#include <vector>

namespace vygo::vph
{

/// Tipo de movimento de um corpo.
enum class MotionType : u8
{
    Static = 0,   // imóvel; colide com tudo o que se move
    Rigid  = 1,   // dinâmico: massa, gravidade, forças
    Kinematic = 2 // movido pelo utilizador; empurra sem ser empurrado
};

/// Formas de colisão.
enum class ShapeKind : u8
{
    Box = 0,
    Sphere,
    Capsule,
    Plane,
    Mesh
};

/// Descrição de uma forma. Os tamanhos são FINAIS — a camada acima já
/// multiplicou pela escala do objecto (o Jolt não escala corpos).
struct ShapeDef
{
    ShapeKind kind = ShapeKind::Box;
    /// caixa: meia-largura por eixo (halfExtents). plano: halfExtents.x
    /// é o meio-lado do quadrado.
    vc::math::Vec3 halfExtents{0.5f, 0.5f, 0.5f};
    /// esfera/cápsula: raio.
    f32 radius = 0.5f;
    /// cápsula: meia-altura da parte cilíndrica
    /// (altura total = 2 * (capsuleHalfHeight + radius)).
    f32 capsuleHalfHeight = 0.5f;
    /// malha (só estática): triângulos em floats — 9 valores por
    /// triângulo (3 vértices × xyz), no espaço LOCAL do objecto.
    /// Copiados no AddBody (o caller pode libertar depois).
    const f32* triangleVerts = nullptr;
    u32 triangleCount = 0;
};

/// Descrição de um corpo a criar no mundo.
struct BodyDef
{
    MotionType motion = MotionType::Static;
    /// posição/rotação do OBJECTO (rotação: quaternion x,y,z,w).
    vc::math::Vec3 position{};
    vc::math::Quat rotation{};
    /// deslocamento LOCAL do colisor em relação ao objecto.
    vc::math::Vec3 offset{};
    /// rotação LOCAL do colisor em relação ao objecto (graus).
    vc::math::Vec3 offsetEulerDeg{};
    f32 mass = 1.0f;          // rígido: massa (>0); resto: ignorada
    f32 friction = 0.2f;      // 0 = gelo, 1 = cola
    f32 restitution = 0.0f;   // 0 = sem ressalto, 1 = elástico
    bool gravityOn = true;    // rígido: afectado pela gravidade?
    bool trigger = false;     // sensor: não bloqueia, gera eventos
    /// FASE5/P2: nome do objecto para os AVISOS de falha de forma (o
    /// terminal mostra QUEM ficou sem colisão, não só o motivo).
    const char* debugName = nullptr;
    /// FASE5/P3: identificador LIVRE 64-bit — o ObjectId.Packed() da
    /// VYGO é u64 (geração<<32 | índice); era u32 e a GERAÇÃO perdia-se
    /// (os triggers mostravam '?' no terminal: o Find falhava).
    u64  userData = 0;
    ShapeDef shape;
};

/// Evento de trigger: um sensor tocou (entered=true) ou deixou de
/// tocar (entered=false) um corpo.
struct TriggerEvent
{
    u64  sensorUserData = 0; // FASE5/P3: u64 (ObjectId.Packed inteiro)
    u64  otherUserData = 0;
    bool entered = false;
};

/// Mundo de física (wrapper do Jolt). Uso de UM thread: criar, passar
/// corpos e chamar Advance/StepFixed sempre da mesma thread (a do SDL);
/// os eventos de trigger podem nascer em threads internas do Jolt e
/// são recolhidos com mutex interno.
class PhysicsWorld
{
public:
    // ctor/dtor FORA do header (pimpl): um ctor "= default" inline
    // instanciava o destrutor do unique_ptr com Impl incompleto
    PhysicsWorld();
    ~PhysicsWorld();

    VYGO_NON_COPYABLE(PhysicsWorld);

    /// Inicializa o mundo (pode repetir-se após Shutdown).
    [[nodiscard]] bool Initialize(
        vc::math::Vec3 gravity = {0.0f, -9.81f, 0.0f},
        f32 fixedStep = 1.0f / 60.0f);
    void Shutdown();
    [[nodiscard]] bool IsValid() const { return m_impl != nullptr; }

    // ------------------------------------------------------------ passo
    [[nodiscard]] f32 FixedStep() const { return m_fixedStep; }

    /// Executa EXACTAMENTE um passo fixo (testes determinísticos).
    void StepFixed();

    /// Avança dt segundos pelo acumulador de passo fixo. Devolve o nº
    /// de passos fixos executados. O dt é limitado (0.25 s máx) e o
    /// acumulador nunca executa mais de kMaxStepsPerAdvance num único
    /// Advance (a "espiral da morte" descarta o excedente).
    [[nodiscard]] u32 Advance(f32 dt);

    // -------------------------------------------------------- gravidade
    void SetGravity(const vc::math::Vec3& g);
    [[nodiscard]] vc::math::Vec3 Gravity() const;

    // ------------------------------------------------------------- corpos
    /// Cria um corpo. Devolve um handle > 0 (0 = falhou: malha com
    /// corpo não-estático, shape inválido, mundo cheio).
    [[nodiscard]] u32 AddBody(const BodyDef& def);
    /// Remove um corpo (ignora handle inválido).
    void RemoveBody(u32 bodyHandle);
    [[nodiscard]] usize BodyCount() const;
    /// Corpos ACTIVOS (não dormentes) — diagnóstico/terminal.
    [[nodiscard]] usize ActiveBodyCount() const;

    /// Pose actual (posição/rotação do OBJECTO) de um corpo.
    [[nodiscard]] bool GetPose(u32 bodyHandle, vc::math::Vec3* outPos,
                               vc::math::Quat* outRot) const;
    /// Velocidade linear actual (vector nulo se inválido/estático).
    [[nodiscard]] vc::math::Vec3 Velocity(u32 bodyHandle) const;

    // ---------------------------------------------------------- triggers
    /// Esvazia os eventos de trigger acumulados desde a última leitura.
    void TakeTriggerEvents(std::vector<TriggerEvent>* out);

    /// Máximo de passos por Advance (constante de projecto).
    static constexpr u32 kMaxStepsPerAdvance = 8;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    f32 m_fixedStep = 1.0f / 60.0f;
    f32 m_accumulator = 0.0f;
};

} // namespace vygo::vph
