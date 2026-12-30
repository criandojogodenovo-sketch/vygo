// VYGO Engine — VPhysics/Source/PhysicsWorld.cpp
// Implementação do wrapper do Jolt Physics 5.3 (pimpl: o Jolt vive
// APENAS neste ficheiro — nenhum header da VYGO o inclui).
//
// Convenções VYGO→Jolt: Y-up, rotação por quaternion (x,y,z,w) na mesma
// ordem de ambos; a posição/rotação pedida ao AddBody é devolvida de
// volta pelo GetPose (o Jolt trata internamente do centro de massa).

#include "VPhysics/PhysicsWorld.hpp"

#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyManager.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/PlaneShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSystem.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <unordered_map>
#include <mutex>
#include <thread>

namespace vygo::vph
{

using namespace vygo::vc::math;

namespace
{

// --------------------------------------------------------------- conversões

[[nodiscard]] inline JPH::Vec3 ToJolt(const Vec3& v)
{
    return JPH::Vec3(v.x, v.y, v.z);
}
[[nodiscard]] inline JPH::Quat ToJolt(const Quat& q)
{
    return JPH::Quat(q.x, q.y, q.z, q.w);
}
[[nodiscard]] inline Vec3 FromJolt(JPH::Vec3Arg v)
{
    return {v.GetX(), v.GetY(), v.GetZ()};
}
[[nodiscard]] inline Quat FromJolt(const JPH::Quat& q)
{
    return {q.GetX(), q.GetY(), q.GetZ(), q.GetW()};
}

// --------------------------------------------- Trace/Assert do Jolt (5.3)
// A lib ESTÁTICA vem com um DummyTrace que faz JPH_ASSERT(false) — sem
// instalar JPH::Trace, QUALQUER mensagem interna do Jolt crasheia. O
// contrato é da própria API (ver IssueReporting.h). As mensagens vão
// para stderr (capturadas pelo StdioCapture do runtime -> terminal).
void PhysicsTrace(const char* inFMT, ...)
{
    char buffer[1024];
    va_list list;
    va_start(list, inFMT);
    std::vsnprintf(buffer, sizeof(buffer), inFMT, list);
    va_end(list);
    std::fprintf(stderr, "[VPH] %s\n", buffer);
    std::fflush(stderr);
}

#ifdef JPH_ENABLE_ASSERTS
bool PhysicsAssertFailed(const char* inExpression, const char* inMessage,
                         const char* inFile, JPH::uint inLine)
{
    std::fprintf(stderr,
                 "[VPH] ASSERT Jolt: %s (%s:%u)%s%s\n",
                 inExpression, inFile, inLine,
                 (inMessage != nullptr) ? " — " : "",
                 (inMessage != nullptr) ? inMessage : "");
    std::fflush(stderr);
    return true; // true => breakpoint (falha audível no Debug)
}
#endif

// ------------------------------------------------------------------- layers
// Duas object layers (estático/móvel) e duas broadphase layers. Estático
// vs estático nunca colide (economiza o broadphase — plano/chão/malhas
// entre si não têm interesse).

namespace jlayers
{
constexpr JPH::ObjectLayer kStatic = 0;
constexpr JPH::ObjectLayer kMovable = 1;
constexpr JPH::ObjectLayer kCount = 2;
} // namespace jlayers

class VygoBroadPhaseLayers final : public JPH::BroadPhaseLayerInterface
{
public:
    JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(
        JPH::ObjectLayer inLayer) const override
    {
        JPH_ASSERT(inLayer < jlayers::kCount);
        return JPH::BroadPhaseLayer(inLayer);
    }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_RENDERER)
    const char* GetBroadPhaseLayerName(
        JPH::BroadPhaseLayer inLayer) const override
    {
        switch (inLayer.GetValue())
        {
        case jlayers::kStatic: return "ESTATICO";
        case jlayers::kMovable: return "MOVEL";
        default: JPH_ASSERT(false); return "DESCONHECIDO";
        }
    }
#endif
};

class VygoObjectPairFilter final : public JPH::ObjectLayerPairFilter
{
public:
    bool ShouldCollide(JPH::ObjectLayer inObject1,
                       JPH::ObjectLayer inObject2) const override
    {
        if (inObject1 == jlayers::kStatic && inObject2 == jlayers::kStatic)
            return false; // estático-estático: nunca
        return true;
    }
};

class VygoObjectVsBPFilter final : public JPH::ObjectVsBroadPhaseLayerFilter
{
public:
    bool ShouldCollide(JPH::ObjectLayer inLayer1,
                       JPH::BroadPhaseLayer inLayer2) const override
    {
        const bool otherMovable =
            inLayer2.GetValue() == jlayers::kMovable;
        if (inLayer1 == jlayers::kStatic) return otherMovable;
        return true; // móvel colide com tudo
    }
};

} // namespace

// ------------------------------------------------------------------- Impl

struct PhysicsWorld::Impl
{
    // estado de um handle (handle = índice+1; 0 = inválido)
    struct Slot
    {
        JPH::BodyID id{};
        u64 userData = 0; // FASE5/P3: 64-bit (ObjectId.Packed)
        bool sensor = false;
        bool alive = false;
    };

    Impl() = default;

    bool Initialize(const Vec3& gravity)
    {
        // o Jolt (build estático) exige o contrato de arranque da app:
        // allocator + Trace/AssertFailed + Factory antes de
        // RegisterTypes (sem isto: asserts "Need to supply an
        // allocator/factory first"). UMA vez por processo.
        std::lock_guard<std::mutex> lk(s_initMu);
        if (s_initCount == 0 && !JPH::Factory::sInstance)
        {
            JPH::RegisterDefaultAllocator();
            JPH::Trace = PhysicsTrace;
#ifdef JPH_ENABLE_ASSERTS
            JPH::AssertFailed = PhysicsAssertFailed;
#endif
            JPH::Factory::sInstance = new JPH::Factory();
            JPH::RegisterTypes();
            s_registeredTypes = true;
        }
        ++s_initCount;

        tempAllocator = std::make_unique<JPH::TempAllocatorImpl>(
            16u * 1024u * 1024u);
        const int hw = static_cast<int>(std::thread::hardware_concurrency());
        const int threads = (hw > 2) ? (hw - 1) : 1;
        jobs = std::make_unique<JPH::JobSystemThreadPool>(
            JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, threads);

        system.Init(kMaxBodies, 0, kMaxBodyPairs, kMaxContactConstraints,
                    bpLayers, objVsBp, pairFilter);
        system.SetGravity(ToJolt(gravity));
        system.SetContactListener(&contactListener);
        contactListener.owner = this;
        return true;
    }

    void Shutdown()
    {
        if (system.GetNumBodies() > 0)
        {
            // RemoveBody deixa os IDs de fora da simulação; DestroyBody
            // liberta a memória (ordem imposta pela API).
            JPH::BodyInterface& bi = system.GetBodyInterface();
            for (Slot& s : slots)
                if (s.alive) bi.RemoveBody(s.id);
            for (Slot& s : slots)
                if (s.alive) bi.DestroyBody(s.id);
        }
        {
            std::lock_guard<std::mutex> lk(s_initMu);
            if (s_initCount > 0) --s_initCount;
        }
        jobs.reset();
        tempAllocator.reset();
        slots.clear();
        freeHandles.clear();
        byId.clear();
        triggerEvents.clear();
    }

    ~Impl()
    {
        Shutdown();
    }

    // ---------------------------------------------------------- shapes
    /// Devolve settings criados com `new` (o refcount é gerido pelo
    /// JPH::Ref do caller — o Jolt usa contagem interna de referências).
    [[nodiscard]] JPH::ShapeSettings* BuildShapeSettings(
        const BodyDef& def) const
    {
        const ShapeDef& s = def.shape;
        switch (s.kind)
        {
        case ShapeKind::Box:
        {
            // FASE5/P2: o convex radius default (0.05) tem de caber na
            // MENOR meia-largura — caixas finas (plano com half 0.02)
            // falhavam "Invalid convex radius" e o AddBody devolvia 0
            // SEM colisão (o objecto atravessava o chão). Ajusta-se à
            // forma: min(default, menor half).
            const f32 minHalf = std::min(s.halfExtents.x,
                std::min(s.halfExtents.y, s.halfExtents.z));
            // metade da menor dimensão: caixas finas mantêm 50% da
            // espessura de colisão (o Jolt SUBTRAI o convex radius das
            // half extents — com radius==minHalf a caixa degenerava a 0)
            const f32 convex = std::min(0.05f, std::max(minHalf * 0.5f, 0.0f));
            return new JPH::BoxShapeSettings(ToJolt(s.halfExtents), convex);
        }
        case ShapeKind::Sphere:
            return new JPH::SphereShapeSettings(s.radius);
        case ShapeKind::Capsule:
            return new JPH::CapsuleShapeSettings(s.capsuleHalfHeight,
                                                 s.radius);
        case ShapeKind::Plane:
        {
            // plano finito (quadrado) no plano XZ LOCAL com normal +Y
            // (rodada pelo offset do colisor); equação n·p + c = 0
            // => c = -n·offset
            const Quat offRot =
                Quat::FromEulerDegrees(def.offsetEulerDeg);
            const Vec3 normal = offRot.Rotate(Vec3::Up()).Normalized();
            const JPH::Vec3 n = ToJolt(normal);
            const JPH::Plane plane(n, -n.Dot(ToJolt(def.offset)));
            return new JPH::PlaneShapeSettings(
                plane, nullptr, std::max(0.01f, s.halfExtents.x));
        }
        case ShapeKind::Mesh:
        {
            if (s.triangleVerts == nullptr || s.triangleCount == 0)
                return nullptr;
            auto* ms = new JPH::MeshShapeSettings();
            ms->mTriangleVertices.resize(s.triangleCount * 3);
            for (u32 i = 0; i < s.triangleCount * 3; ++i)
            {
                const f32* src = s.triangleVerts + i * 3;
                ms->mTriangleVertices[i] = JPH::Float3(src[0], src[1],
                                                        src[2]);
            }
            ms->mIndexedTriangles.resize(s.triangleCount);
            for (u32 t = 0; t < s.triangleCount; ++t)
            {
                ms->mIndexedTriangles[t] =
                    JPH::IndexedTriangle(static_cast<u32>(t * 3 + 0),
                                          static_cast<u32>(t * 3 + 1),
                                          static_cast<u32>(t * 3 + 2), 0);
            }
            return ms;
        }
        default:
            return nullptr;
        }
    }

    [[nodiscard]] JPH::Ref<JPH::Shape> BuildShape(const BodyDef& def)
    {
        JPH::Ref<JPH::ShapeSettings> settings(BuildShapeSettings(def));
        if (settings == nullptr) return nullptr;

        // offset/rotação LOCAL do colisor: envolve a forma base num
        // RotatedTranslated (custo zero quando a forma já está no sítio)
        const bool hasOffset = def.offset.LengthSq() > 1e-8f;
        const bool hasRot = def.offsetEulerDeg.LengthSq() > 1e-8f;
        if (hasOffset || hasRot)
        {
            const Quat q = Quat::FromEulerDegrees(def.offsetEulerDeg);
            settings = JPH::Ref<JPH::ShapeSettings>(
                new JPH::RotatedTranslatedShapeSettings(
                    ToJolt(def.offset), ToJolt(q), settings.GetPtr()));
        }

        const JPH::Shape::ShapeResult result = settings->Create();
        if (!result.IsValid())
        {
            // FASE5/P2: falha de criação da forma — aviso com o NOME do
            // objecto (quem ficou sem colisão) e o motivo exacto
            PhysicsTrace("corpo '%s': forma invalida: %s",
                         def.debugName != nullptr ? def.debugName
                                                  : "(sem nome)",
                         result.HasError() ? result.GetError().c_str()
                                           : "(sem detalhe)");
            return nullptr;
        }
        return result.Get();
    }

    // ------------------------------------------------------ contact listener
    struct ContactListener final : public JPH::ContactListener
    {
        Impl* owner = nullptr;

        void OnContactAdded(const JPH::Body& inBody1, const JPH::Body& inBody2,
                            const JPH::ContactManifold&,
                            JPH::ContactSettings&) override
        {
            if (!inBody1.IsSensor() && !inBody2.IsSensor()) return;
            std::lock_guard<std::mutex> lk(owner->eventsMu);
            TriggerEvent ev;
            ev.entered = true;
            if (inBody1.IsSensor())
            {
                ev.sensorUserData = userDataOf(inBody1);
                ev.otherUserData = userDataOf(inBody2);
            }
            else
            {
                ev.sensorUserData = userDataOf(inBody2);
                ev.otherUserData = userDataOf(inBody1);
            }
            owner->triggerEvents.push_back(ev);
        }

        void OnContactRemoved(const JPH::SubShapeIDPair& inPair) override
        {
            // sem referências a Body aqui: mapeia pelos IDs registados
            std::lock_guard<std::mutex> lk(owner->eventsMu);
            auto a = owner->byId.find(inPair.GetBody1ID());
            auto b = owner->byId.find(inPair.GetBody2ID());
            if (a == owner->byId.end() || b == owner->byId.end()) return;
            const bool aSensor = owner->slots[a->second - 1].sensor;
            const bool bSensor = owner->slots[b->second - 1].sensor;
            if (!aSensor && !bSensor) return;
            TriggerEvent ev;
            ev.entered = false;
            if (aSensor)
            {
                ev.sensorUserData = owner->slots[a->second - 1].userData;
                ev.otherUserData = owner->slots[b->second - 1].userData;
            }
            else
            {
                ev.sensorUserData = owner->slots[b->second - 1].userData;
                ev.otherUserData = owner->slots[a->second - 1].userData;
            }
            owner->triggerEvents.push_back(ev);
        }

    private:
        static u64 userDataOf(const JPH::Body& b)
        {
            // FASE5/P3: 64-bit COMPLETO (a máscara &0xFFFF'FFFF antiga
            // descartava a GERAÇÃO do ObjectId — triggers mostravam '?')
            return static_cast<u64>(b.GetUserData());
        }
    };

    // -------------------------------------------------------------- estado
    static constexpr u32 kMaxBodies = 8192;
    static constexpr u32 kMaxBodyPairs = 16384;
    static constexpr u32 kMaxContactConstraints = 8192;

    JPH::PhysicsSystem system;
    VygoBroadPhaseLayers bpLayers;
    VygoObjectPairFilter pairFilter;
    VygoObjectVsBPFilter objVsBp;
    ContactListener contactListener;
    std::unique_ptr<JPH::TempAllocatorImpl> tempAllocator;
    std::unique_ptr<JPH::JobSystemThreadPool> jobs;

    std::vector<Slot> slots;
    std::vector<u32> freeHandles;
    std::unordered_map<JPH::BodyID, u32> byId; // BodyID -> handle
    std::vector<TriggerEvent> triggerEvents;
    std::mutex eventsMu;
    bool broadphaseDirty = false;

    // tipos do Jolt registados uma vez por processo (várias instâncias
    // de PhysicsWorld em testes partilham a factory global)
    static std::mutex s_initMu;
    static int s_initCount;
    static bool s_registeredTypes;
};

std::mutex PhysicsWorld::Impl::s_initMu;
int PhysicsWorld::Impl::s_initCount = 0;
bool PhysicsWorld::Impl::s_registeredTypes = false;

// ------------------------------------------------------------- ciclo de vida

PhysicsWorld::PhysicsWorld() = default;

PhysicsWorld::~PhysicsWorld()
{
    Shutdown();
}

bool PhysicsWorld::Initialize(Vec3 gravity, f32 fixedStep)
{
    Shutdown();
    if (fixedStep <= 0.0001f) return false;
    m_fixedStep = fixedStep;
    m_accumulator = 0.0f;
    m_impl = std::make_unique<Impl>();
    return m_impl->Initialize(gravity);
}

void PhysicsWorld::Shutdown()
{
    if (m_impl != nullptr)
    {
        m_impl->Shutdown();
        m_impl.reset();
    }
    m_accumulator = 0.0f;
}

void PhysicsWorld::SetGravity(const Vec3& g)
{
    if (m_impl != nullptr) m_impl->system.SetGravity(ToJolt(g));
}

Vec3 PhysicsWorld::Gravity() const
{
    return (m_impl != nullptr) ? FromJolt(m_impl->system.GetGravity())
                               : Vec3{};
}

// ------------------------------------------------------------------- passo

void PhysicsWorld::StepFixed()
{
    if (m_impl == nullptr) return;
    Impl& impl = *m_impl;
    if (impl.broadphaseDirty)
    {
        impl.system.OptimizeBroadPhase();
        impl.broadphaseDirty = false;
    }
    (void)impl.system.Update(m_fixedStep, 1, impl.tempAllocator.get(),
                             impl.jobs.get());
}

u32 PhysicsWorld::Advance(f32 dt)
{
    if (m_impl == nullptr) return 0;
    m_accumulator += std::min(dt, 0.25f);
    u32 steps = 0;
    while (m_accumulator >= m_fixedStep - 1e-6f &&
           steps < kMaxStepsPerAdvance)
    {
        StepFixed();
        m_accumulator -= m_fixedStep;
        ++steps;
    }
    // espiral da morte: se ainda restam passos a mais (CPU não deu),
    // descarta o excedente para não acumular dívida de simulação
    if (steps == kMaxStepsPerAdvance) m_accumulator = 0.0f;
    return steps;
}

// ------------------------------------------------------------------- corpos

u32 PhysicsWorld::AddBody(const BodyDef& def)
{
    if (m_impl == nullptr) return 0;
    Impl& impl = *m_impl;

    // malha: SÓ estática (o Jolt não simula malhas dinâmicas)
    if (def.shape.kind == ShapeKind::Mesh &&
        def.motion != MotionType::Static)
        return 0;

    JPH::Ref<JPH::Shape> shape = impl.BuildShape(def);
    if (shape == nullptr) return 0;

    const JPH::EMotionType motion =
        (def.motion == MotionType::Static) ? JPH::EMotionType::Static
        : (def.motion == MotionType::Kinematic) ? JPH::EMotionType::Kinematic
                                                : JPH::EMotionType::Dynamic;
    const JPH::ObjectLayer layer =
        (def.motion == MotionType::Static) ? jlayers::kStatic
                                           : jlayers::kMovable;

    JPH::BodyCreationSettings settings(
        shape, ToJolt(def.position), ToJolt(def.rotation), motion, layer);
    settings.mUserData = def.userData;
    settings.mFriction = def.friction;
    settings.mRestitution = def.restitution;
    settings.mIsSensor = def.trigger;
    settings.mGravityFactor = def.gravityOn ? 1.0f : 0.0f;
    settings.mAllowSleeping = true;
    if (def.motion == MotionType::Rigid)
    {
        // massa dada pelo utilizador; inércia calculada a partir da forma
        settings.mOverrideMassProperties =
            JPH::EOverrideMassProperties::CalculateInertia;
        settings.mMassPropertiesOverride.mMass =
            std::max(def.mass, 0.01f);
    }

    JPH::BodyInterface& bi = impl.system.GetBodyInterface();
    const JPH::BodyID id = bi.CreateAndAddBody(
        settings,
        def.motion == MotionType::Rigid ? JPH::EActivation::Activate
                                       : JPH::EActivation::DontActivate);
    if (id.IsInvalid())
    {
        PhysicsTrace("corpo '%s': falha ao criar no mundo",
                     def.debugName != nullptr ? def.debugName
                                              : "(sem nome)");
        return 0;
    }

    // handle
    u32 handle = 0;
    if (!impl.freeHandles.empty())
    {
        handle = impl.freeHandles.back();
        impl.freeHandles.pop_back();
    }
    else if (impl.slots.size() < Impl::kMaxBodies)
    {
        impl.slots.push_back({});
        handle = static_cast<u32>(impl.slots.size());
    }
    else
    {
        bi.RemoveBody(id);
        bi.DestroyBody(id);
        return 0;
    }

    Impl::Slot& slot = impl.slots[handle - 1];
    slot.id = id;
    slot.userData = def.userData;
    slot.sensor = def.trigger;
    slot.alive = true;
    impl.byId[id] = handle;
    impl.broadphaseDirty = true;
    return handle;
}

void PhysicsWorld::RemoveBody(u32 bodyHandle)
{
    if (m_impl == nullptr || bodyHandle == 0 ||
        bodyHandle > m_impl->slots.size())
        return;
    Impl::Slot& slot = m_impl->slots[bodyHandle - 1];
    if (!slot.alive) return;
    JPH::BodyInterface& bi = m_impl->system.GetBodyInterface();
    bi.RemoveBody(slot.id);
    bi.DestroyBody(slot.id);
    m_impl->byId.erase(slot.id);
    slot.alive = false;
    slot.id = JPH::BodyID();
    m_impl->freeHandles.push_back(bodyHandle);
}

usize PhysicsWorld::BodyCount() const
{
    usize n = 0;
    if (m_impl != nullptr)
        for (const Impl::Slot& s : m_impl->slots)
            if (s.alive) ++n;
    return n;
}

usize PhysicsWorld::ActiveBodyCount() const
{
    if (m_impl == nullptr) return 0;
    usize n = 0;
    JPH::BodyInterface& bi = m_impl->system.GetBodyInterface();
    for (const Impl::Slot& s : m_impl->slots)
        if (s.alive && bi.IsActive(s.id)) ++n;
    return n;
}

bool PhysicsWorld::GetPose(u32 bodyHandle, Vec3* outPos,
                           Quat* outRot) const
{
    if (m_impl == nullptr || bodyHandle == 0 ||
        bodyHandle > m_impl->slots.size())
        return false;
    const Impl::Slot& slot = m_impl->slots[bodyHandle - 1];
    if (!slot.alive) return false;
    JPH::RVec3 pos;
    JPH::Quat rot;
    m_impl->system.GetBodyInterface().GetPositionAndRotation(slot.id, pos,
                                                              rot);
    if (outPos != nullptr) *outPos = FromJolt(pos);
    if (outRot != nullptr) *outRot = FromJolt(rot);
    return true;
}

Vec3 PhysicsWorld::Velocity(u32 bodyHandle) const
{
    if (m_impl == nullptr || bodyHandle == 0 ||
        bodyHandle > m_impl->slots.size())
        return Vec3{};
    const Impl::Slot& slot = m_impl->slots[bodyHandle - 1];
    if (!slot.alive) return Vec3{};
    return FromJolt(m_impl->system.GetBodyInterface().GetLinearVelocity(
        slot.id));
}

void PhysicsWorld::TakeTriggerEvents(std::vector<TriggerEvent>* out)
{
    if (out == nullptr || m_impl == nullptr) return;
    std::lock_guard<std::mutex> lk(m_impl->eventsMu);
    *out = std::move(m_impl->triggerEvents);
    m_impl->triggerEvents.clear();
}

} // namespace vygo::vph
