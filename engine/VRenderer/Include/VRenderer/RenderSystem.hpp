// VYGO Engine — VRenderer/RenderSystem.hpp
// Sistema de renderização de frames: pipelines (sólido + linhas),
// buffers de vértices/índices, frames in flight, render pass e apresentação.
// Consome a cena (VObjects com VTransform/VMeshRenderer) — nenhum sistema
// paralelo de objetos.

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Macros.hpp"
#include "VCore/Math.hpp"
#include "VRenderer/Renderer.hpp"
#include "VRenderer/Swapchain.hpp"
#include "VRenderer/Geometry.hpp"

#include <string>
#include <vector>

namespace vygo::vr
{

class IPlatformSurface
{
public:
    virtual ~IPlatformSurface() = default;
    /// Extensões de instância Vulkan exigidas pela plataforma.
    [[nodiscard]] virtual std::vector<const char*> VulkanInstanceExtensions() const = 0;
    /// Cria a VkSurfaceKHR para a instância dada.
    virtual bool CreateVulkanSurface(VkInstance instance, VkSurfaceKHR* outSurface) const = 0;
};

/// Uma draw call em fila (materializado a partir da cena).
struct RenderItem
{
    vc::math::Mat4 model;
    vc::math::Vec3 color;      // tint (aplicado à cor do vértice no futuro)
    u32            meshId;     // id do mesh registado
    bool           isLine;     // usa pipeline de linhas (grelha/eixos/gizmos)
};

/// Push constants (128 bytes máx; 2 matrizes = 128 exatos).
struct PushConstants
{
    vc::math::Mat4 model;
    vc::math::Mat4 viewProj;
};
static_assert(sizeof(PushConstants) == 128, "push constants devem caber em 128 bytes");

/// Mesh de GPU (buffers criados uma vez, reutilizados por draw).
struct GpuMesh
{
    VkBuffer       vertexBuffer = VK_NULL_HANDLE;
    VkDeviceMemory vertexMemory = VK_NULL_HANDLE;
    VkBuffer       indexBuffer = VK_NULL_HANDLE;
    VkDeviceMemory indexMemory = VK_NULL_HANDLE;
    u32            vertexCount = 0;
    u32            indexCount = 0;
    std::string    name;
};

/// Frame data por frame in flight.
struct FrameSync
{
    VkCommandPool   commandPool = VK_NULL_HANDLE;
    VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
    VkSemaphore     imageAvailable = VK_NULL_HANDLE;
    VkSemaphore     renderFinished = VK_NULL_HANDLE;
    VkFence         inFlight = VK_NULL_HANDLE;
};

/// Configuração do sistema de render.
struct RenderSystemDesc
{
    u32  framesInFlight = 2;
    bool vsync = true;
    /// Offscreen: sem janela/apresentação (testes/screenshot); renderiza para
    /// imagem própria e permite leitura do resultado.
    bool offscreen = false;
    u32  offscreenWidth = 800;
    u32  offscreenHeight = 600;
};

/// Estatísticas de render (diagnóstico).
struct RenderStats
{
    u64 framesRendered = 0;
    u64 drawCalls = 0;
    u32 swapchainRecreations = 0;
    u32 meshesUploaded = 0;
};

/// Resultado do frame.
enum class FrameResult : u8 { Ok, NeedRecreate, NoDevice, Error, Skip };

class RenderSystem
{
public:
    RenderSystem() = default;
    ~RenderSystem() { Shutdown(); }

    VYGO_NON_COPYABLE(RenderSystem);

    /// Inicializa sobre um RendererContext já em DeviceReady + superfície.
    bool Initialize(RendererContext* ctx, IPlatformSurface* surface,
                    u32 width, u32 height, const RenderSystemDesc& desc = {});

    /// Registra geometria de CPU em GPU. Devolve meshId (>=0) ou -1.
    int UploadMesh(const GeneratedMesh& mesh, const std::string& name);

    /// Remove mesh de GPU.
    void DestroyMesh(int meshId);

    /// Renderiza um frame com os itens dados. Câmaras passam viewProj pronta.
    FrameResult RenderFrame(const std::vector<RenderItem>& items,
                            const vc::math::Mat4& viewProj);

    /// Notifica resize (próximo frame recria a swapchain).
    void NotifyResize(u32 width, u32 height)
    {
        m_pendingWidth = width;
        m_pendingHeight = height;
        m_resizePending = true;
    }

    void Shutdown();

    // ------------------------------------------------------------- estado
    [[nodiscard]] bool IsReady() const { return m_ready; }
    [[nodiscard]] const RenderStats& Stats() const { return m_stats; }
    [[nodiscard]] u32 Width() const { return m_width; }
    [[nodiscard]] u32 Height() const { return m_height; }
    [[nodiscard]] f32 Aspect() const { return (m_height > 0) ? static_cast<f32>(m_width) / static_cast<f32>(m_height) : 1.0f; }
    [[nodiscard]] u32 FramesInFlight() const { return m_desc.framesInFlight; }
    [[nodiscard]] u32 CurrentFrameIndex() const { return m_frameIndex; }

    // ---------------------------------------------- leitura offscreen (testes)
    /// Copia a última imagem renderizada para RAM (RGBA8).
    /// Só em modo offscreen. Devolve pixels w*h*4 ou vazio.
    [[nodiscard]] std::vector<u8> ReadbackPixels();

    /// Handle do mesh built-in ("cube"/"grid"/"axes") — -1 se ausente.
    [[nodiscard]] int MeshId(const std::string& name) const;

    /// Device/context expostos para ferramentas futuras (VUI, gizmos).
    [[nodiscard]] VkDevice Device() const { return m_ctx ? m_ctx->Device() : VK_NULL_HANDLE; }

    // --------------------------------------------------- editor (Marco 3)
    /// Callback de overlay desenhado DENTRO do render pass, após a cena
    /// (ImGui e futuras UIs). Assinatura: (VkCommandBuffer).
    void SetOverlayCallback(void* user, void (*fn)(void*, VkCommandBuffer))
    {
        m_overlayUser = user;
        m_overlayFn = fn;
    }

    /// RenderPass do frame (para ImGui Vulkan backend init).
    [[nodiscard]] VkRenderPass RenderPass() const { return m_renderPass; }

    /// Fila gráfica + família (para ImGui init / futuras submissões).
    [[nodiscard]] VkQueue GraphicsQueue() const
    {
        return m_ctx ? m_ctx->GraphicsQueue() : VK_NULL_HANDLE;
    }
    [[nodiscard]] u32 GraphicsQueueFamily() const
    {
        return m_ctx ? m_ctx->GraphicsQueueFamily() : 0u;
    }

    /// Copia a imagem atual da swapchain para RAM (RGBA8) — screenshots
    /// da janela real do editor. Devolve vazio se indisponível.
    [[nodiscard]] std::vector<u8> ReadbackSwapchainPixels();

private:
    bool CreateRenderPass();
    bool CreatePipelines();
    bool CreateFrameSync();
    bool CreateOffscreenTarget();
    void RecordCommandBuffer(VkCommandBuffer cmd, u32 imageIndex,
                             const std::vector<RenderItem>& items,
                             const vc::math::Mat4& viewProj);
    bool CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                      VkMemoryPropertyFlags props,
                      VkBuffer* outBuffer, VkDeviceMemory* outMemory);
    void CopyBufferFixed(VkDeviceMemory memory, VkDeviceSize size, const void* data);

    RendererContext* m_ctx = nullptr;      // não é dono
    IPlatformSurface* m_surface = nullptr; // não é dono (pode ser null em offscreen)
    RenderSystemDesc m_desc{};

    VkSurfaceKHR  m_surfaceKHR = VK_NULL_HANDLE;
    VkQueue       m_presentQueue = VK_NULL_HANDLE;
    u32           m_presentFamily = VK_QUEUE_FAMILY_IGNORED;

    VkRenderPass  m_renderPass = VK_NULL_HANDLE;

    VkPipelineLayout m_pipelineLayout = VK_NULL_HANDLE;
    VkPipeline       m_solidPipeline = VK_NULL_HANDLE;
    VkPipeline       m_linePipeline = VK_NULL_HANDLE;

    Swapchain      m_swapchain;
    bool           m_swapchainValid = false;

    std::vector<GpuMesh>   m_meshes;
    std::vector<FrameSync> m_frames;

    // alvo offscreen (testes)
    VkImage        m_offscreenImage = VK_NULL_HANDLE;
    VkDeviceMemory m_offscreenMemory = VK_NULL_HANDLE;
    VkImageView    m_offscreenView = VK_NULL_HANDLE;
    VkImage        m_offscreenDepthImage = VK_NULL_HANDLE;
    VkDeviceMemory m_offscreenDepthMemory = VK_NULL_HANDLE;
    VkImageView    m_offscreenDepthView = VK_NULL_HANDLE;
    VkFramebuffer  m_offscreenFramebuffer = VK_NULL_HANDLE;
    VkBuffer       m_readbackBuffer = VK_NULL_HANDLE;
    VkDeviceMemory m_readbackMemory = VK_NULL_HANDLE;
    VkFence        m_readbackFence = VK_NULL_HANDLE;
    VkCommandPool  m_readbackPool = VK_NULL_HANDLE;
    VkCommandBuffer m_readbackCmd = VK_NULL_HANDLE;

    u32 m_width = 0, m_height = 0;
    u32 m_frameIndex = 0;
    bool m_ready = false;
    bool m_resizePending = false;
    u32 m_pendingWidth = 0, m_pendingHeight = 0;
    RenderStats m_stats{};

    // overlay do editor (ImGui) — desenhado no fim do render pass
    void* m_overlayUser = nullptr;
    void (*m_overlayFn)(void*, VkCommandBuffer) = nullptr;
    u32 m_currentImageIndex = 0;
};

} // namespace vygo::vr

namespace vygo::vd { class DiagnosticsHub; } // fwd

namespace vygo::vr
{
/// Injeta diagnóstico no render system (chamar antes de Initialize).
void SetRenderSystemDiagnostics(vd::DiagnosticsHub* hub);
} // namespace vygo::vr
