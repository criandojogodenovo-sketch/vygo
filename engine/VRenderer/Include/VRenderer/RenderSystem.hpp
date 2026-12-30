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

class TexturePool;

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
    // P2 (gizmos tapados): desenha DEPOIS de tudo num pipeline de linhas
    // SEM teste de profundidade — os gizmos do editor ficam SEMPRE
    // visíveis por cima da geometria. A grelha/eixos mantêm o depth
    // test (isLine && !isOverlay).
    bool           isOverlay = false;
    // ---- PBR (M4): se materialId >= 0, usa pipeline PBR + material
    i32            materialId = -1; // -1 = pipeline clássico
    u32            submeshBaseIndex = 0; // primeiro índice (offset no draw)
    u32            submeshIndexCount = 0; // 0 = todo o mesh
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

    /// M7 FIX B: atualiza um mesh "dinâmico" (ex.: gizmos por frame) SEM
    /// alocar buffers novos. Requer UploadMesh prévio com o mesmo nome.
    /// Devolve meshId estável (ou -1 se inexistente). Sem isto, o gizmo
    /// vazava um par de VkBuffer/VkDeviceMemory POR FRAME (OOM gradual).
    void UpdateDynamicMesh(int meshId, const GeneratedMesh& mesh);

    /// Remove mesh de GPU.
    void DestroyMesh(int meshId);

    /// M7 FIX B: largura de linha suportada pelo device (clamp do pedido).
    [[nodiscard]] f32 MaxLineWidth() const { return m_maxLineWidth; }

    // ------------------------------------------------------- PBR (M4)
    /// Upload de mesh PBR com tangentes (VertexPNUT — preferido 5A.3).
    [[nodiscard]] int UploadMeshPNUT(const MeshPNUT& mesh,
                                      const std::string& name);

    /// ETAPA 3: upload de mesh PBR SEM tangentes (VertexPNU —
    /// primitivas builtin do menu "+"). As tangentes são derivadas dos
    /// UVs (dTangent); o pipeline PBR recebe VertexPNUT completo.
    [[nodiscard]] int UploadMeshPNU(const MeshPNU& mesh,
                                    const std::string& name);

    /// Material PBR: fatores + texturas por índice num TexturePool externo.
    /// O RenderSystem não é dono das texturas — recebe as views no bind
    /// (GetMaterialDescriptor). O pool é passado em CreateMaterial.
    struct GpuMaterial
    {
        vc::math::Vec4 baseColor{1, 1, 1, 1};
        vc::math::Vec3 emissive{0, 0, 0};
        f32 metallic = 1.0f;
        f32 roughness = 1.0f;
        i32 texBaseColor = -1;  // índices no TexturePool
        i32 texNormal = -1;
        i32 texMetalRough = -1;
        i32 texEmissive = -1;
        i32 texOcclusion = -1;
        bool doubleSided = false;

        // preenchido pelo RenderSystem
        VkDescriptorSet set = VK_NULL_HANDLE;
        VkBuffer ubo = VK_NULL_HANDLE;
        VkDeviceMemory uboMemory = VK_NULL_HANDLE;
        bool valid = false;
    };

    /// Cria material (texturas já no pool). Devolve índice ou -1.
    /// Reescreve o descriptor set com as views atuais do pool.
    [[nodiscard]] int CreateMaterial(const GpuMaterial& desc,
                                     const TexturePool* textures,
                                     const std::string& debugName);

    /// Re-bind de um material existente (após reimport de textura).
    bool RebindMaterial(int id, const TexturePool* textures);

    /// Atualiza fatores do material e reescreve o UBO (edição viva no editor).
    bool UpdateMaterialFactors(int id, vc::math::Vec4 baseColor,
                               vc::math::Vec3 emissive, f32 metallic,
                               f32 roughness);

    /// Acesso a material (Inspector).
    [[nodiscard]] const GpuMaterial& GetMaterial(int id) const;

    // --------------------------------------------- bloco 3: pré-visualização
    /// Descriptor set de PREVIEW de imagem para o ImGui (ImTextureID) —
    /// reutiliza o layout do PBR (binding 1 = sampler2D) com a view do
    /// textureId no pool. Cacheado por nome (não cria sets em excesso);
    /// VK_NULL_HANDLE sem PBR/dispositivo. Libertado no ShutdownPbr.
    [[nodiscard]] VkDescriptorSet PreviewDescriptor(const std::string& key,
                                                    i32 textureId,
                                                    const TexturePool* pool);

    /// Invalida material (liberta UBO; set devolvido ao pool).
    void DestroyMaterial(int id);

    // -------------------------------------------------- luzes (5A.4)
    /// Uma luz para o UBO global (layout tem de casar com o shader).
    struct ShaderLight
    {
        vc::math::Vec4 posDirType;   // xyz pos/dir; w tipo (0 dir,1 point,2 spot)
        vc::math::Vec4 colorRange;   // rgb cor*intensidade; a alcance
        vc::math::Vec4 dirCutoff;    // xyz direção spot; w cos(cutoff ext.)
        vc::math::Vec4 coneInner;    // bloco 7: w cos(cutoff INTERNO do spot)
    };
    static_assert(sizeof(ShaderLight) == 64, "UBO de luz: 4x vec4 = 64B");

    /// Coleta luzes da cena e escreve o UBO global (set=1 do pipeline PBR).
    /// Máximo 8 luzes (kMaxShaderLights); extra são ignoradas com aviso.
    /// A4: cameraPos = posição mundial da câmara (V do PBR — o
    /// specular depende dela; a UNORM swapchain recebe gama no shader).
    void SetLights(const ShaderLight* lights, u32 count,
                   const vc::math::Vec3& ambient,
                   const vc::math::Vec3& cameraPos = vc::math::Vec3(0, 0, 0));

    inline static constexpr u32 kMaxShaderLights = 8;

    [[nodiscard]] bool LightsReady() const { return m_lightsUbo != VK_NULL_HANDLE; }

    [[nodiscard]] bool PbrReady() const { return m_pbrPipeline != VK_NULL_HANDLE; }

    /// Renderiza um frame com os itens dados. Câmaras passam viewProj pronta.
    /// textures: pool para os draws PBR (pode ser nullptr → PBR indisponível).
    FrameResult RenderFrame(const std::vector<RenderItem>& items,
                            const vc::math::Mat4& viewProj,
                            const TexturePool* textures = nullptr);

    /// Notifica resize (próximo frame recria a swapchain).
    void NotifyResize(u32 width, u32 height)
    {
        m_pendingWidth = width;
        m_pendingHeight = height;
        m_resizePending = true;
    }

    /// FIX 9 (ecrã escuro): a superfície Vulkan do Android é destruída
    /// quando a app vai para background (ANativeWindow recriado ao
    /// voltar). Recria a VkSurfaceKHR pela PLATAFORMA (SDL cria a nova
    /// a partir da janela actual) e depois a swapchain. Devolve false
    /// se não conseguiu (mantém o render suspenso; tenta no próximo
    /// restore). Idempotente no desktop (superfície válida recriada).
    bool RecreateSurface(u32 width, u32 height);

    void Shutdown();

    // ------------------------------------------------------------- estado
    [[nodiscard]] bool IsReady() const { return m_ready; }
    [[nodiscard]] const RenderStats& Stats() const { return m_stats; }
    [[nodiscard]] u32 Width() const { return m_width; }
    [[nodiscard]] u32 Height() const { return m_height; }
    /// Aspecto LÓGICO do conteúdo (T3): em pré-rotação 90/270 o extent
    /// do buffer está trocado — a câmara compõe para o que o utilizador
    /// VÊ, não para o buffer (evita imagem esticada no fallback).
    [[nodiscard]] f32 Aspect() const
    {
        if (m_height == 0) return 1.0f;
        const f32 a = static_cast<f32>(m_width) / static_cast<f32>(m_height);
        return (!m_desc.offscreen && m_swapchain.IsRotated90()) ? 1.0f / a : a;
    }
    [[nodiscard]] u32 FramesInFlight() const { return m_desc.framesInFlight; }
    [[nodiscard]] u32 CurrentFrameIndex() const { return m_frameIndex; }

    /// Imagens efetivas da swapchain (Android: minImageCount+1 pode ser 3;
    /// o backend ImGui tem de casar com este número).
    [[nodiscard]] u32 SwapchainImageCount() const
    {
        return m_swapchainValid ? m_swapchain.ImageCount() : 2u;
    }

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

    // ------------------------------------------- comandos one-shot (M4)
    /// Begin de um command buffer one-shot (pool de readback).
    /// Devolve VK_NULL_HANDLE se indisponível; terminar com
    /// EndOneTimeCommands (submit + espera internos).
    [[nodiscard]] VkCommandBuffer BeginOneTimeCommands();
    void EndOneTimeCommands(VkCommandBuffer cmd);

    [[nodiscard]] VkPhysicalDevice PhysicalDeviceVk() const
    {
        return m_ctx ? m_ctx->PhysicalDevice().handle : VK_NULL_HANDLE;
    }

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
    // P2: pipeline de linhas SEM depth test (gizmos por cima de tudo)
    VkPipeline       m_lineOverlayPipeline = VK_NULL_HANDLE;

    Swapchain      m_swapchain;
    bool           m_swapchainValid = false;

    std::vector<GpuMesh>   m_meshes;
    std::vector<FrameSync> m_frames;
    f32 m_maxLineWidth = 1.0f; // M7 FIX B: limite do device (limits.lineWidthRange)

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
    bool m_firstFrameLogged = false;
    bool m_firstPresentLogged = false;
    bool m_resizePending = false;
    u32 m_pendingWidth = 0, m_pendingHeight = 0;
    RenderStats m_stats{};

    // overlay do editor (ImGui) — desenhado no fim do render pass
    void* m_overlayUser = nullptr;
    void (*m_overlayFn)(void*, VkCommandBuffer) = nullptr;
    u32 m_currentImageIndex = 0;

    // ------------------------------------------------------- PBR (M4)
    bool CreatePbrPipeline();
    int  UploadMeshPNUTInternal(const MeshPNUT& mesh, const std::string& name);
    void WriteMaterialUbo(GpuMaterial& m);
    bool WriteMaterialDescriptors(GpuMaterial& m, const TexturePool* pool);
    void DrawPbrItems(VkCommandBuffer cmd, const std::vector<RenderItem>& items,
                      const vc::math::Mat4& viewProj, const TexturePool* textures);
    void ShutdownPbr();

    VkPipelineLayout m_pbrLayout = VK_NULL_HANDLE;
    VkPipeline       m_pbrPipeline = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_pbrSetLayout = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_lightsSetLayout = VK_NULL_HANDLE;
    VkDescriptorPool      m_pbrDescriptorPool = VK_NULL_HANDLE;
    VkSampler             m_pbrSampler = VK_NULL_HANDLE;

    std::vector<GpuMaterial> m_materials;
    std::vector<i32>         m_materialFree; // ids reutilizáveis

    // info por meshId: se o mesh é PNU (true) ou PNC (false)
    std::vector<bool> m_meshIsPnu;

    // T1: material default (cinza fosco) para meshes PNUT cujo material
    // falhou — fallback do DrawPbrItems; -1 = ainda não criado/tentado
    int m_defaultMaterialId = -1;

    // pool de texturas ativo no frame (para o draw PBR)
    const TexturePool* m_frameTextures = nullptr;

    // --------------------------------------------- T3: pré-rotação do frame
    // Estado do frame corrente (preenchido em RecordCommandBuffer):
    // m_framePreRotated=true => o buffer é apresentado rodado pelo
    // hardware (fallback sem IDENTITY) e o conteúdo foi pré-rodado.
    // Exposto para o overlay ImGui pré-rodar a UI e para o input mapear
    // o toque (buffer) para o espaço lógico do conteúdo (o que se vê).
    bool m_framePreRotated = false;
    VkSurfaceTransformFlagBitsKHR m_frameTransform =
        VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    u32 m_frameContentW = 0; // dimensões LÓGICAS do conteúdo
    u32 m_frameContentH = 0;

public:
    /// T3: true se o frame corrente está pré-rodado (fallback).
    [[nodiscard]] bool FramePreRotated() const { return m_framePreRotated; }
    /// T3: dimensões lógicas do conteúdo do frame corrente.
    [[nodiscard]] u32 FrameContentWidth() const { return m_frameContentW; }
    [[nodiscard]] u32 FrameContentHeight() const { return m_frameContentH; }
    /// T3: transform do frame corrente (IDENTITY no caminho normal).
    [[nodiscard]] VkSurfaceTransformFlagBitsKHR FrameTransform() const
    {
        return m_frameTransform;
    }
    /// T3: matriz NDC que roda o CONTEÚDO para o buffer pré-rodado
    /// (fallback sem IDENTITY). contentW/H = dimensões lógicas.
    [[nodiscard]] static vc::math::Mat4 NdcRotation(
        VkSurfaceTransformFlagBitsKHR t, u32 contentW, u32 contentH);
    /// T3: mapeia coordenadas do BUFFER (px da swapchain, espaço do
    /// toque/cursor) para o espaço LÓGICO do conteúdo (cena/UI). Com
    /// IDENTITY é a identidade. Inverso do NdcRotation aplicado ao
    /// render — garante "o toque coincide com o que se vê".
    [[nodiscard]] static void MapBufferToContent(
        VkSurfaceTransformFlagBitsKHR t, u32 bufW, u32 bufH,
        f32 inX, f32 inY, f32* outX, f32* outY)
    {
        switch (t)
        {
        case VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR:
            // conteúdo rodado +90 no buffer: x_logic = inY,
            // y_logic = bufW - inX (ver derivação em NdcRotation)
            *outX = inY;
            *outY = static_cast<f32>(bufW) - inX;
            break;
        case VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR:
            *outX = static_cast<f32>(bufW) - inX;
            *outY = static_cast<f32>(bufH) - inY;
            break;
        case VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR:
            *outX = static_cast<f32>(bufH) - inY;
            *outY = inX;
            break;
        default:
            *outX = inX;
            *outY = inY;
            break;
        }
    }

private:

    // -------------------------------------------------- luzes (5A.4)
    bool CreateLightsResources(); // layout+pool+ubo+set (uma vez)
    void ShutdownLights();
    void BindLights(VkCommandBuffer cmd); // set 1 antes do primeiro draw PBR

    VkBuffer       m_lightsUbo = VK_NULL_HANDLE;
    VkDeviceMemory m_lightsUboMemory = VK_NULL_HANDLE;
    VkDescriptorSet m_lightsSet = VK_NULL_HANDLE;
    bool m_lightsDirty = false;

    // bloco 3: descriptors de pré-visualização (cache por nome)
    std::vector<std::pair<std::string, VkDescriptorSet>> m_previewSets;

    friend class TexturePool;
};

} // namespace vygo::vr

namespace vygo::vd { class DiagnosticsHub; } // fwd

namespace vygo::vr
{
/// Injeta diagnóstico no render system (chamar antes de Initialize).
void SetRenderSystemDiagnostics(vd::DiagnosticsHub* hub);
} // namespace vygo::vr
