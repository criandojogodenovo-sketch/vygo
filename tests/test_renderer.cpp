// VYGO Engine — tests/test_renderer.cpp
// Testes do VRenderer: inicialização Vulkan honesta (com ou sem ICD).

#include "vtest.hpp"

#include "VRenderer/Renderer.hpp"
#include "VDiagnostics/Diagnostics.hpp"

using namespace vygo;

// O teste aceita qualquer um dos estados honestos, mas verifica as
// invariantes: DeviceReady implica InstanceReady e queues válidas;
// sem ICD o estado tem de ser InstanceReady (loader presente) ou Failed
// com nota explicativa — nunca "DeviceReady" falso.

VTEST(renderer_estado_consistente)
{
    auto hub = vd::DiagnosticsHub::CreateDefault(false);
    vr::SetDiagnostics(hub.get());

    vr::RendererContext ctx;
    const vr::RendererState st = ctx.Initialize({});

    if (st == vr::RendererState::DeviceReady)
    {
        VTEST_CHECK(ctx.PhysicalDevice().handle != VK_NULL_HANDLE);
        VTEST_CHECK(!ctx.PhysicalDevice().name.empty());
        VTEST_CHECK(ctx.PhysicalDevice().graphicsQueueFamily != VK_QUEUE_FAMILY_IGNORED);
        VTEST_CHECK(ctx.Device() != VK_NULL_HANDLE);
        VTEST_CHECK(ctx.GraphicsQueue() != VK_NULL_HANDLE);
        VTEST_CHECK(ctx.IsDeviceReady());
        VTEST_CHECK(!ctx.PhysicalDevice().name.empty());
    }
    else if (st == vr::RendererState::InstanceReady)
    {
        // ambiente sem GPU: a instância existe mas não há dispositivo
        VTEST_CHECK(ctx.Instance() != VK_NULL_HANDLE);
        VTEST_CHECK(!ctx.IsDeviceReady());
        VTEST_CHECK(ctx.Trace().physicalDevicesFound == 0);
        VTEST_CHECK(!ctx.Trace().notes.empty()); // explica-se a si próprio
    }
    else
    {
        // Failed/LoaderReady: tem de haver nota explicativa
        VTEST_CHECK(!ctx.Trace().notes.empty());
    }
}

VTEST(renderer_describe_state_legivel)
{
    vr::RendererContext ctx;
    const std::string s = ctx.DescribeState();
    VTEST_CHECK(!s.empty());
    VTEST_CHECK(s != "desconhecido");
}

VTEST(renderer_shutdown_idempotente)
{
    vr::RendererContext ctx;
    ctx.Initialize({});
    ctx.Shutdown();
    ctx.Shutdown(); // não pode crashar
    VTEST_CHECK(ctx.State() == vr::RendererState::Uninitialized);
    VTEST_CHECK(ctx.Instance() == VK_NULL_HANDLE);
}

int main()
{
    return vtest::RunAll("VRenderer");
}
