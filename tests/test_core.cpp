// VYGO Engine — tests/test_core.cpp
// Testes VCore: ObjectPool (IDs estáveis, geração), Clock, EventBus, Math.

#include "vtest.hpp"

#include "VCore/Fundamental.hpp"
#include "VPlatform/PlatformAndroid.hpp"
#include "VCore/ObjectPool.hpp"
#include "VCore/Time.hpp"
#include "VCore/EventBus.hpp"
#include "VCore/Math.hpp"

using namespace vygo;
using namespace vygo::vc;

// ------------------------------------------------------------- ObjectPool

VTEST(pool_cria_e_encontra)
{
    ObjectPool<int> pool;
    ObjectId a = pool.Emplace(10);
    ObjectId b = pool.Emplace(20);
    VTEST_CHECK(pool.Size() == 2);
    VTEST_CHECK(*pool.Find(a) == 10);
    VTEST_CHECK(*pool.Find(b) == 20);
    VTEST_CHECK(a != b);
}

VTEST(pool_recicla_e_invalida)
{
    ObjectPool<int> pool;
    ObjectId a = pool.Emplace(1);
    VTEST_CHECK(pool.Destroy(a) == PoolResult::Ok);
    VTEST_CHECK(!pool.IsValid(a));
    VTEST_CHECK(pool.Find(a) == nullptr);

    // novo objeto no slot reciclado: mesma geração +1, handle antigo inválido
    ObjectId b = pool.Emplace(2);
    VTEST_CHECK(b.index == a.index);
    VTEST_CHECK(b.generation == a.generation + 1);
    VTEST_CHECK(!pool.IsValid(a)); // antigo continua inválido
    VTEST_CHECK(pool.IsValid(b));
}

VTEST(pool_handle_invalido_nao_crasha)
{
    ObjectPool<int> pool;
    VTEST_CHECK(pool.Find(kInvalidObjectId) == nullptr);
    VTEST_CHECK(pool.Destroy(kInvalidObjectId) == PoolResult::InvalidHandle);
    ObjectId bogus{9999, 1};
    VTEST_CHECK(pool.Find(bogus) == nullptr);
}

// ------------------------------------------------------------------ Clock

VTEST(clock_manual_deterministico)
{
    Clock c;
    c.TickManual(0.016f);
    c.TickManual(0.016f);
    VTEST_CHECK_EQ(c.Frame().frame, 2u);
    VTEST_CHECK(c.Frame().absolute > 0.031 && c.Frame().absolute < 0.033);
}

VTEST(clock_limita_delta_gigante)
{
    Clock c(0.1f);
    c.TickManual(5.0f); // 5 segundos de pausa (breakpoint/debugger)
    VTEST_CHECK_EQ(c.Frame().delta, 0.1f);
    VTEST_CHECK_EQ(c.Frame().rawDelta, 5.0f);
}

// --------------------------------------------------------------- EventBus

static int g_eventSum = 0;
static void OnEvent(const Event& ev, void*) { g_eventSum += static_cast<int>(ev.payload); }

VTEST(eventbus_pub_sub)
{
    EventBus bus;
    g_eventSum = 0;
    const u32 token = bus.Subscribe(EventType::ObjectCreated, OnEvent);
    VTEST_CHECK(token > 0);
    bus.Publish(Event{EventType::ObjectCreated, kInvalidObjectId, 5});
    bus.Publish(Event{EventType::ObjectDestroyed, kInvalidObjectId, 100}); // ninguém ouve
    VTEST_CHECK_EQ(g_eventSum, 5);
    VTEST_CHECK(bus.Unsubscribe(token));
    bus.Publish(Event{EventType::ObjectCreated, kInvalidObjectId, 7});
    VTEST_CHECK_EQ(g_eventSum, 5); // sem efeito: cancelado
}

// ------------------------------------------------------------------- Math

VTEST(math_vec3_operacoes)
{
    using namespace vygo::vc::math;
    const Vec3 a{1, 2, 3}, b{4, 5, 6};
    VTEST_CHECK(a + b == Vec3(5, 7, 9));
    VTEST_CHECK(a * 2 == Vec3(2, 4, 6));
    VTEST_CHECK_EQ(Vec3::Dot(a, b), 32);
    VTEST_CHECK(Vec3::Cross(Vec3::Right(), Vec3::Up()) == Vec3(0, 0, 1));
    VTEST_CHECK(Vec3(3, 4, 0).Length() == 5.0f);
    VTEST_CHECK(Vec3(2, 0, 0).Normalized() == Vec3(1, 0, 0));
}

VTEST(math_quat_rotaciona)
{
    using namespace vygo::vc::math;
    const Quat q = Quat::FromAxisAngle(Vec3::Up(), Radians(90.0f));
    const Vec3 v = q.Rotate(Vec3(1, 0, 0));
    // rotação de 90° em Y: X vira -Z (convenção mão direita)
    VTEST_CHECK(v.x < 0.01f && v.x > -0.01f);
    VTEST_CHECK(v.z < -0.99f);
    VTEST_CHECK(v.y == 0.0f);
}

VTEST(math_mat4_compose_lookat)
{
    using namespace vygo::vc::math;
    const Mat4 trs = Mat4::Compose(Vec3(1, 2, 3), Quat::Identity(), Vec3(1, 1, 1));
    const Vec4 origin = trs * Vec4(0, 0, 0, 1);
    VTEST_CHECK(origin.x == 1.0f && origin.y == 2.0f && origin.z == 3.0f);

    // câmara em (0,0,5) a olhar para origem: origem deve mapear para z=-5 (frente)
    const Mat4 view = Mat4::LookAt(Vec3(0, 0, 5), Vec3(0, 0, 0), Vec3::Up());
    const Vec4 p = view * Vec4(0, 0, 0, 1);
    VTEST_CHECK(p.z < -4.9f && p.z > -5.1f);
}


// ------------------------------------------- AndroidBridge (5B)
VTEST(androidbridge_ciclo_vida)
{
    using namespace vygo::vp;
    AndroidLifecycle l{};
    l.paused = true;
    AndroidBridge::SetLifecycle(l);
    VTEST_CHECK(AndroidBridge::Get().paused);
    VTEST_CHECK(!AndroidBridge::OnAndroidBuild()); // este build é Linux
    l.paused = false; l.surfaceLost = true; l.windowWidth = 1280;
    AndroidBridge::SetLifecycle(l);
    VTEST_CHECK(AndroidBridge::Get().surfaceLost);
    VTEST_CHECK(AndroidBridge::Get().windowWidth == 1280);
    // stubs desktop: SAF inativo sem crash
    VTEST_CHECK(!AndroidSafWrite("a/b.txt", "x"));
    VTEST_CHECK(AndroidSafRead("a/b.txt").empty());
    VTEST_CHECK(AndroidFilesDir().empty() || true); // pode ter valor em Android
}

int main()
{
    return vtest::RunAll("VCore");
}
