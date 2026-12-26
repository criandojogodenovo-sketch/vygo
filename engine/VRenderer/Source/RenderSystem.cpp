// VYGO Engine — VRenderer/Source/RenderSystem.cpp
// Implementação do frame: sync, pipelines, buffers, record, present.

#include "VRenderer/RenderSystem.hpp"

#include "VDiagnostics/Diagnostics.hpp"

#include <algorithm>
#include <cstring>
#include <limits>

#if defined(__ANDROID__)
#include <android/log.h>
#define RS_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "VYGO", __VA_ARGS__)
#define RS_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "VYGO", __VA_ARGS__)
#else
#define RS_LOGI(...) ((void)0)
#define RS_LOGE(...) ((void)0)
#endif

// shaders SPIR-V embutidos (gerados por scripts/compile_shaders.sh)
#include "BasicVert.spv.h"
#include "BasicFrag.spv.h"
#include "LineVert.spv.h"
#include "LineFrag.spv.h"
#include "PbrVert.spv.h"
#include "PbrFrag.spv.h"
#include "VRenderer/TexturePool.hpp"

namespace vygo::vr
{

namespace
{
vd::DiagnosticsHub* g_rsHub = nullptr;

bool FindMemoryType(VkPhysicalDevice pd, u32 typeBits, VkMemoryPropertyFlags props, u32* out)
{
    VkPhysicalDeviceMemoryProperties mp{};
    vkGetPhysicalDeviceMemoryProperties(pd, &mp);
    for (u32 i = 0; i < mp.memoryTypeCount; ++i)
        if ((typeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & props) == props)
        {
            *out = i;
            return true;
        }
    return false;
}
} // namespace

void SetRenderSystemDiagnostics(vd::DiagnosticsHub* hub) { g_rsHub = hub; }

// ------------------------------------------------------------------ init

bool RenderSystem::Initialize(RendererContext* ctx, IPlatformSurface* surface,
                              u32 width, u32 height, const RenderSystemDesc& desc)
{
    m_ctx = ctx;
    m_surface = surface;
    m_desc = desc;
    m_width = (width > 0) ? width : 1;
    m_height = (height > 0) ? height : 1;

    if (ctx == nullptr || !ctx->IsDeviceReady())
    {
        if (g_rsHub)
            g_rsHub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Renderer, 30),
                            "RenderSystem: contexto sem dispositivo pronto");
        return false;
    }

    // superfície (janela) — exceto em offscreen
    if (!m_desc.offscreen)
    {
        if (m_surface == nullptr)
        {
            if (g_rsHub)
                g_rsHub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Renderer, 31),
                                "RenderSystem: sem superficie de plataforma");
            return false;
        }
        if (!m_surface->CreateVulkanSurface(ctx->Instance(), &m_surfaceKHR))
        {
            RS_LOGE("RenderSystem: falha ao criar VkSurfaceKHR (SDL erro acima)");
            if (g_rsHub)
                g_rsHub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Renderer, 32),
                                "RenderSystem: falha ao criar VkSurfaceKHR");
            return false;
        }
        RS_LOGI("VkSurfaceKHR criada para a janela SDL");

        // família de apresentação
        const VkPhysicalDevice pd = ctx->PhysicalDevice().handle;
        u32 familyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &familyCount, nullptr);
        std::vector<VkQueueFamilyProperties> families(familyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &familyCount, families.data());
        m_presentFamily = VK_QUEUE_FAMILY_IGNORED;
        for (u32 i = 0; i < familyCount; ++i)
        {
            VkBool32 present = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(pd, i, m_surfaceKHR, &present);
            if (present == VK_TRUE) { m_presentFamily = i; break; }
        }
        if (m_presentFamily == VK_QUEUE_FAMILY_IGNORED)
        {
            RS_LOGE("RenderSystem: nenhuma fila apresenta na superficie (surface support falhou)");
            if (g_rsHub)
                g_rsHub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Renderer, 33),
                                "RenderSystem: nenhuma fila apresenta na superficie");
            return false;
        }
        RS_LOGI("familia de apresentacao=%u (grafica=%u)",
                m_presentFamily, ctx->GraphicsQueueFamily());
        // 5B.2 (A.1): o device lógico só criou fila para a família GRÁFICA
        // (RendererContext::CreateLogicalDevice). Se a família de apresentação
        // for outra, vkGetDeviceQueue devolveria NULL e o primeiro
        // vkQueuePresentKHR seria SIGSEGV (ecrã preto + crash). Preferir a
        // família gráfica quando suporta present (caso esmagador em Adreno/
        // Mali); senão falhar limpo com diagnóstico.
        VkBool32 graphicsPresents = VK_FALSE;
        const u32 g = ctx->GraphicsQueueFamily();
        if (g < familyCount)
            vkGetPhysicalDeviceSurfaceSupportKHR(pd, g, m_surfaceKHR, &graphicsPresents);
        if (graphicsPresents == VK_TRUE)
        {
            m_presentFamily = g;
            m_presentQueue = ctx->GraphicsQueue();
        }
        else
        {
            if (g_rsHub)
                g_rsHub->Report(vd::Severity::Critical, VYGO_DIAG_CODE(Renderer, 41),
                    "present suportado so por familia sem fila criada no device; "
                    "recriar device com ambas as familias (nao implementado) — "
                    "encerrando com diagnostico em vez de SIGSEGV");
            return false;
        }
        if (m_presentQueue == VK_NULL_HANDLE)
            vkGetDeviceQueue(ctx->Device(), m_presentFamily, 0, &m_presentQueue);
    }

    if (!CreateRenderPass())
    {
        RS_LOGE("CreateRenderPass falhou (VRE-035/VRE-037)");
        return false;
    }
    RS_LOGI("render pass criado");

    // M7 FIX B: limite de lineWidth do device (gizmos visíveis em DPI
    // alto). limits.lineWidthRange[1] >= 1 sempre; wideLines ativado no
    // RendererContext (features).
    {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(m_ctx->PhysicalDevice().handle, &props);
        m_maxLineWidth = props.limits.lineWidthRange[1];
        if (m_maxLineWidth < 1.0f) m_maxLineWidth = 1.0f;
        RS_LOGI("lineWidthRange[1]=%.1f (M7: linhas de gizmo usam o clamp)",
                static_cast<double>(m_maxLineWidth));
    }

    if (!CreatePipelines())
    {
        RS_LOGE("CreatePipelines falhou (shaders/layout/pipeline)");
        return false;
    }
    RS_LOGI("pipelines graficos criados");
    if (!CreatePbrPipeline())
    {
        if (g_rsHub)
            g_rsHub->Report(vd::Severity::Warning, VYGO_DIAG_CODE(Renderer, 40),
                            "pipeline PBR indisponivel — assets sem materiais", {},
                            "degradacao: renders PNU ignorados ate reinicio");
    }
    else if (!CreateLightsResources())
    {
        if (g_rsHub)
            g_rsHub->Report(vd::Severity::Warning,
                            VYGO_DIAG_CODE(Renderer, 41),
                            "UBO de luzes indisponivel — PBR sem luzes dinamicas", {},
                            "degradacao: apenas ambiente constante");
    }

    if (!m_desc.offscreen)
    {
        std::string err;
        if (!m_swapchain.Create(ctx->PhysicalDevice().handle, ctx->Device(), m_surfaceKHR,
                                ctx->GraphicsQueueFamily(), m_presentFamily,
                                m_width, m_height, m_desc.vsync, m_renderPass, &err))
        {
            RS_LOGE("swapchain falhou: %s", err.c_str());
            if (g_rsHub)
                g_rsHub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Renderer, 34),
                                "RenderSystem: swapchain falhou: " + err);
            return false;
        }
        m_swapchainValid = true;
        m_width = m_swapchain.Width();
        m_height = m_swapchain.Height();
        RS_LOGI("swapchain ok: %ux%u imagens=%u", m_width, m_height,
                 m_swapchain.ImageCount());
    }
    else
    {
        if (!CreateOffscreenTarget()) return false;
    }

    if (!CreateFrameSync()) return false;

    m_ready = true;
    return true;
}

// ------------------------------------------------------------ render pass

bool RenderSystem::CreateRenderPass()
{
    VkFormat colorFormat = VK_FORMAT_R8G8B8A8_UNORM;
    if (!m_desc.offscreen)
    {
        colorFormat = Swapchain::QuerySurfaceFormat(m_ctx->PhysicalDevice().handle, m_surfaceKHR);
        if (colorFormat == VK_FORMAT_UNDEFINED)
        {
            if (g_rsHub)
                g_rsHub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Renderer, 37),
                                "superficie sem formatos utilizaveis");
            return false;
        }
    }

    VkAttachmentDescription color{};
    color.format = colorFormat;
    color.samples = VK_SAMPLE_COUNT_1_BIT;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    color.finalLayout = m_desc.offscreen ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                                         : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    VkAttachmentDescription depth{};
    depth.format = Swapchain::PickDepthFormat(m_ctx->PhysicalDevice().handle);
    depth.samples = VK_SAMPLE_COUNT_1_BIT;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depth.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    depth.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference colorRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference depthRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorRef;
    subpass.pDepthStencilAttachment = &depthRef;

    // dependência: espera cor antes de apresentar
    VkSubpassDependency dep{};
    dep.srcSubpass = VK_SUBPASS_EXTERNAL;
    dep.dstSubpass = 0;
    dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.srcAccessMask = 0;
    dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    const VkAttachmentDescription attachments[] = {color, depth};
    VkRenderPassCreateInfo rp{};
    rp.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    rp.attachmentCount = 2;
    rp.pAttachments = attachments;
    rp.subpassCount = 1;
    rp.pSubpasses = &subpass;
    rp.dependencyCount = 1;
    rp.pDependencies = &dep;

    if (vkCreateRenderPass(m_ctx->Device(), &rp, nullptr, &m_renderPass) != VK_SUCCESS)
    {
        if (g_rsHub)
            g_rsHub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Renderer, 35),
                            "vkCreateRenderPass falhou");
        return false;
    }
    return true;
}

// --------------------------------------------------------------- pipelines

bool RenderSystem::CreatePipelines()
{
    VkDevice dev = m_ctx->Device();

    // push constants: 2 matrizes (128 bytes)
    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(PushConstants);

    VkPipelineLayoutCreateInfo pl{};
    pl.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &pushRange;
    if (vkCreatePipelineLayout(dev, &pl, nullptr, &m_pipelineLayout) != VK_SUCCESS)
        return false;

    // vertex input: binding + 3 atributos (pos, normal, cor)
    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = sizeof(VertexPNC);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    VkVertexInputAttributeDescription attribs[3];
    attribs[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(VertexPNC, x)};
    attribs[1] = {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(VertexPNC, nx)};
    attribs[2] = {2, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(VertexPNC, r)};

    VkPipelineVertexInputStateCreateInfo vi{};
    vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vi.vertexBindingDescriptionCount = 1;
    vi.pVertexBindingDescriptions = &binding;
    // 5B.7: era 4 com array de 3 — a 4.ª descrição era lixo de pilha; o
    // driver lê fora dos limites → SIGSEGV (backtrace real:
    // vkCreateGraphicsPipelines <- CreatePipelines <- Initialize). O shader
    // consome 3 atributos (location 0/1/2 = pos/normal/color).
    vi.vertexAttributeDescriptionCount = 3;
    vi.pVertexAttributeDescriptions = attribs;

    VkPipelineInputAssemblyStateCreateInfo iaSolid{};
    iaSolid.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    iaSolid.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineInputAssemblyStateCreateInfo iaLine{};
    iaLine.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    iaLine.topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;

    VkPipelineViewportStateCreateInfo vp{};
    vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vp.viewportCount = 1;
    vp.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rs{};
    rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    // Nota: a projeção VYGO inverte Y (clip-space Vulkan), o que inverte o
    // winding aparente — triângulos CCW em mundo aparecem CW após projeção.
    rs.cullMode = VK_CULL_MODE_BACK_BIT;
    rs.frontFace = VK_FRONT_FACE_CLOCKWISE;
    rs.lineWidth = 1.0f;

    VkPipelineRasterizationStateCreateInfo rsLine = rs;
    rsLine.cullMode = VK_CULL_MODE_NONE;
    rsLine.polygonMode = VK_POLYGON_MODE_FILL;

    VkPipelineMultisampleStateCreateInfo ms{};
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo ds{};
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    ds.depthTestEnable = VK_TRUE;
    ds.depthWriteEnable = VK_TRUE;
    ds.depthCompareOp = VK_COMPARE_OP_LESS;

    VkPipelineDepthStencilStateCreateInfo dsLine{};
    dsLine.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    // M9/A4: linhas COM depth test, SEM write — grelha/eixos/gizmos
    // respeitam a geometria (ficam atrás dos objetos que os tapam) mas
    // nunca alteram o depth buffer. Antes depthTest=OFF fazia os gizmos
    // atravessarem os objetos (visíveis através de tudo).
    dsLine.depthTestEnable = VK_TRUE;
    dsLine.depthWriteEnable = VK_FALSE;
    dsLine.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

    // P2 (gizmos tapados): pipeline OVERLAY de linhas — SEM depth test.
    // Os gizmos do editor (alças de Move/Rotate/Scale) são a ferramenta
    // de interação: ficarem ocultos atrás do próprio objeto seleccionado
    // tornava impossível agarrar a alça. Desenhados DEPOIS de toda a
    // geometria com este pipeline, ficam SEMPRE visíveis (a grelha e os
    // eixos do mundo mantêm o dsLine com depth test).
    VkPipelineDepthStencilStateCreateInfo dsLineOverlay{};
    dsLineOverlay.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    dsLineOverlay.depthTestEnable = VK_FALSE;
    dsLineOverlay.depthWriteEnable = VK_FALSE;
    dsLineOverlay.depthCompareOp = VK_COMPARE_OP_ALWAYS;

    VkPipelineColorBlendAttachmentState blend{};
    blend.blendEnable = VK_FALSE;
    blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT
                         | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    VkPipelineColorBlendStateCreateInfo cb{};
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cb.attachmentCount = 1;
    cb.pAttachments = &blend;

    // estados dinâmicos: viewport + scissor
    VkDynamicState dynStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{};
    dyn.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dyn.dynamicStateCount = 2;
    dyn.pDynamicStates = dynStates;

    VkShaderModuleCreateInfo sci{};
    sci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;

    auto makeShader = [&](const u32* code, u32 wordCount, VkShaderModule* out) -> bool
    {
        sci.codeSize = wordCount * sizeof(u32);
        sci.pCode = code;
        return vkCreateShaderModule(dev, &sci, nullptr, out) == VK_SUCCESS;
    };

    VkShaderModule vertSolid, fragSolid, vertLine, fragLine;
    if (!makeShader(kVygoBasicVertSpv, kVygoBasicVertSpv_wordCount, &vertSolid)) return false;
    if (!makeShader(kVygoBasicFragSpv, kVygoBasicFragSpv_wordCount, &fragSolid)) return false;
    if (!makeShader(kVygoLineVertSpv, kVygoLineVertSpv_wordCount, &vertLine)) return false;
    if (!makeShader(kVygoLineFragSpv, kVygoLineFragSpv_wordCount, &fragLine)) return false;

    VkPipelineShaderStageCreateInfo stagesSolid[2]{};
    stagesSolid[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stagesSolid[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stagesSolid[0].module = vertSolid;
    stagesSolid[0].pName = "main";
    stagesSolid[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stagesSolid[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stagesSolid[1].module = fragSolid;
    stagesSolid[1].pName = "main";

    VkPipelineShaderStageCreateInfo stagesLine[2]{};
    stagesLine[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stagesLine[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stagesLine[0].module = vertLine;
    stagesLine[0].pName = "main";
    stagesLine[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stagesLine[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stagesLine[1].module = fragLine;
    stagesLine[1].pName = "main";

    VkGraphicsPipelineCreateInfo pci{};
    pci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pci.layout = m_pipelineLayout;
    pci.renderPass = m_renderPass;
    pci.subpass = 0;
    pci.pVertexInputState = &vi;
    pci.pViewportState = &vp;
    pci.pRasterizationState = &rs;
    pci.pMultisampleState = &ms;
    pci.pDepthStencilState = &ds;
    pci.pColorBlendState = &cb;
    pci.pDynamicState = &dyn;
    pci.stageCount = 2;
    pci.pStages = stagesSolid;
    pci.pInputAssemblyState = &iaSolid;

    const bool ok1 = vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &pci, nullptr, &m_solidPipeline) == VK_SUCCESS;

    pci.pStages = stagesLine;
    pci.pInputAssemblyState = &iaLine;
    pci.pRasterizationState = &rsLine;
    pci.pDepthStencilState = &dsLine;
    const bool ok2 = vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &pci, nullptr, &m_linePipeline) == VK_SUCCESS;

    // P2: overlay de linhas (gizmos) — mesma IA/ shaders, SEM depth test
    pci.pDepthStencilState = &dsLineOverlay;
    const bool ok3 = vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &pci, nullptr, &m_lineOverlayPipeline) == VK_SUCCESS;

    vkDestroyShaderModule(dev, vertSolid, nullptr);
    vkDestroyShaderModule(dev, fragSolid, nullptr);
    vkDestroyShaderModule(dev, vertLine, nullptr);
    vkDestroyShaderModule(dev, fragLine, nullptr);

    if (!ok1 || !ok2 || !ok3)
    {
        if (g_rsHub)
            g_rsHub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Renderer, 36),
                            "vkCreateGraphicsPipelines falhou");
        return false;
    }
    return true;
}

// ------------------------------------------------------------- frame sync

bool RenderSystem::CreateFrameSync()
{
    VkDevice dev = m_ctx->Device();
    m_frames.resize(m_desc.framesInFlight);

    for (auto& f : m_frames)
    {
        VkResult r;
        VkCommandPoolCreateInfo pc{};
        pc.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pc.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pc.queueFamilyIndex = m_ctx->GraphicsQueueFamily();
        r = vkCreateCommandPool(dev, &pc, nullptr, &f.commandPool);
        if (r != VK_SUCCESS) { RS_LOGE("vkCreateCommandPool VkResult=%d (%s)", (int)r, VkResultToString(r)); return false; }

        VkCommandBufferAllocateInfo cb{};
        cb.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cb.commandPool = f.commandPool;
        cb.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cb.commandBufferCount = 1;
        r = vkAllocateCommandBuffers(dev, &cb, &f.commandBuffer);
        if (r != VK_SUCCESS) { RS_LOGE("vkAllocateCommandBuffers VkResult=%d (%s)", (int)r, VkResultToString(r)); return false; }

        VkSemaphoreCreateInfo si{};
        si.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        r = vkCreateSemaphore(dev, &si, nullptr, &f.imageAvailable);
        if (r != VK_SUCCESS) { RS_LOGE("vkCreateSemaphore(imageAvailable) VkResult=%d (%s)", (int)r, VkResultToString(r)); return false; }
        r = vkCreateSemaphore(dev, &si, nullptr, &f.renderFinished);
        if (r != VK_SUCCESS) { RS_LOGE("vkCreateSemaphore(renderFinished) VkResult=%d (%s)", (int)r, VkResultToString(r)); return false; }

        VkFenceCreateInfo fi{};
        fi.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fi.flags = VK_FENCE_CREATE_SIGNALED_BIT; // primeiro wait não bloqueia
        r = vkCreateFence(dev, &fi, nullptr, &f.inFlight);
        if (r != VK_SUCCESS) { RS_LOGE("vkCreateFence VkResult=%d (%s)", (int)r, VkResultToString(r)); return false; }
    }

    // recursos de readback (screenshots da janela + modo offscreen)
    if (m_readbackPool == VK_NULL_HANDLE)
    {
        VkCommandPoolCreateInfo pc{};
        pc.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pc.queueFamilyIndex = m_ctx->GraphicsQueueFamily();
        if (vkCreateCommandPool(dev, &pc, nullptr, &m_readbackPool) != VK_SUCCESS)
            return false;

        VkCommandBufferAllocateInfo cb{};
        cb.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cb.commandPool = m_readbackPool;
        cb.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cb.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(dev, &cb, &m_readbackCmd) != VK_SUCCESS)
            return false;

        VkFenceCreateInfo fci{};
        fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        if (vkCreateFence(dev, &fci, nullptr, &m_readbackFence) != VK_SUCCESS)
            return false;
    }
    return true;
}

// ---------------------------------------------------------- offscreen target

bool RenderSystem::CreateOffscreenTarget()
{
    VkDevice dev = m_ctx->Device();
    const VkPhysicalDevice pd = m_ctx->PhysicalDevice().handle;

    // imagem cor RGBA8
    VkImageCreateInfo ii{};
    ii.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = VK_FORMAT_R8G8B8A8_UNORM;
    ii.extent = {m_width, m_height, 1};
    ii.mipLevels = 1;
    ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (vkCreateImage(dev, &ii, nullptr, &m_offscreenImage) != VK_SUCCESS) return false;

    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(dev, m_offscreenImage, &req);
    u32 memType = 0;
    if (!FindMemoryType(pd, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &memType)) return false;

    VkMemoryAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = memType;
    if (vkAllocateMemory(dev, &ai, nullptr, &m_offscreenMemory) != VK_SUCCESS) return false;
    vkBindImageMemory(dev, m_offscreenImage, m_offscreenMemory, 0);

    VkImageViewCreateInfo vi{};
    vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    vi.image = m_offscreenImage;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = VK_FORMAT_R8G8B8A8_UNORM;
    vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    vi.subresourceRange.levelCount = 1;
    vi.subresourceRange.layerCount = 1;
    if (vkCreateImageView(dev, &vi, nullptr, &m_offscreenView) != VK_SUCCESS) return false;

    // depth
    const VkFormat depthFormat = Swapchain::PickDepthFormat(pd);
    VkImageCreateInfo di = ii;
    di.format = depthFormat;
    di.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    VkImage depthImage;
    if (vkCreateImage(dev, &di, nullptr, &depthImage) != VK_SUCCESS) return false;

    vkGetImageMemoryRequirements(dev, depthImage, &req);
    if (!FindMemoryType(pd, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &memType)) return false;
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = memType;
    VkDeviceMemory depthMemory;
    if (vkAllocateMemory(dev, &ai, nullptr, &depthMemory) != VK_SUCCESS) return false;
    vkBindImageMemory(dev, depthImage, depthMemory, 0);

    VkImageViewCreateInfo dvi = vi;
    dvi.image = depthImage;
    dvi.format = depthFormat;
    dvi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    VkImageView depthView;
    if (vkCreateImageView(dev, &dvi, nullptr, &depthView) != VK_SUCCESS) return false;

    // framebuffer
    const VkImageView attachments[] = {m_offscreenView, depthView};
    VkFramebufferCreateInfo fb{};
    fb.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    fb.renderPass = m_renderPass;
    fb.attachmentCount = 2;
    fb.pAttachments = attachments;
    fb.width = m_width;
    fb.height = m_height;
    fb.layers = 1;
    if (vkCreateFramebuffer(dev, &fb, nullptr, &m_offscreenFramebuffer) != VK_SUCCESS) return false;

    // buffer de readback (host visible)
    const VkDeviceSize bufferSize = VkDeviceSize(m_width) * m_height * 4;
    if (!CreateBuffer(bufferSize, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      &m_readbackBuffer, &m_readbackMemory)) return false;

    // pool/cmd/fence de readback já criados em CreateFrameSync (partilhados)

    // guardar depth local (libertado no Shutdown)
    m_offscreenDepthImage = depthImage;
    m_offscreenDepthMemory = depthMemory;
    m_offscreenDepthView = depthView;
    return true;
}

// ------------------------------------------------------------------- meshes

int RenderSystem::UploadMesh(const GeneratedMesh& mesh, const std::string& name)
{
    if (!m_ready && m_ctx == nullptr) return -1;
    VkDevice dev = m_ctx->Device();

    GpuMesh gpu;
    gpu.name = name;

    const VkDeviceSize vSize = mesh.vertices.size() * sizeof(VertexPNC);
    if (!CreateBuffer(vSize, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      &gpu.vertexBuffer, &gpu.vertexMemory)) return -1;
    CopyBufferFixed(gpu.vertexMemory, vSize, mesh.vertices.data());
    gpu.vertexCount = static_cast<u32>(mesh.vertices.size());

    if (!mesh.indices.empty())
    {
        const VkDeviceSize iSize = mesh.indices.size() * sizeof(u32);
        if (!CreateBuffer(iSize, VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                          &gpu.indexBuffer, &gpu.indexMemory))
        {
            vkDestroyBuffer(dev, gpu.vertexBuffer, nullptr);
            vkFreeMemory(dev, gpu.vertexMemory, nullptr);
            return -1;
        }
        CopyBufferFixed(gpu.indexMemory, iSize, mesh.indices.data());
        gpu.indexCount = static_cast<u32>(mesh.indices.size());
    }

    m_meshes.push_back(gpu);
    m_stats.meshesUploaded++;
    return static_cast<int>(m_meshes.size() - 1);
}

void RenderSystem::UpdateDynamicMesh(int meshId, const GeneratedMesh& mesh)
{
    // M7 FIX B: atualização in-place de um mesh dinâmico (gizmos por
    // frame). Reutiliza o par VkBuffer/VkDeviceMemory SEM alocar novo —
    // antes, o SceneRenderer chamava UploadMesh por frame => vazamento
    // de 2 handles/frame (diagnóstico ASan/OOM gradual do Marco 6).
    if (meshId < 0 || static_cast<usize>(meshId) >= m_meshes.size()) return;
    GpuMesh& m = m_meshes[static_cast<usize>(meshId)];
    if (m.vertexBuffer == VK_NULL_HANDLE) return;

    const VkDeviceSize need = mesh.vertices.size() * sizeof(VertexPNC);
    if (need == 0) return;

    // crescer o buffer implica realocar (raro: gizmos variam pouco);
    // manter o tamanho atual se suficiente e copiar por cima
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(m_ctx->Device(), m.vertexBuffer, &req);
    if (req.size < need)
    {
        // realocação (cresceu): destruir e criar maior com folga 2x
        vkDestroyBuffer(m_ctx->Device(), m.vertexBuffer, nullptr);
        vkFreeMemory(m_ctx->Device(), m.vertexMemory, nullptr);
        const VkDeviceSize cap = need * 2;
        if (!CreateBuffer(cap, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                          VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                          &m.vertexBuffer, &m.vertexMemory))
        {
            m.vertexBuffer = VK_NULL_HANDLE; // próximo Update recria
            return;
        }
    }
    CopyBufferFixed(m.vertexMemory, need, mesh.vertices.data());
    m.vertexCount = static_cast<u32>(mesh.vertices.size());
    m_stats.meshesUploaded++; // contabiliza como upload dinâmico
}

void RenderSystem::DestroyMesh(int meshId)
{
    if (meshId < 0 || static_cast<usize>(meshId) >= m_meshes.size()) return;
    VkDevice dev = m_ctx->Device();
    GpuMesh& m = m_meshes[static_cast<usize>(meshId)];
    if (m.vertexBuffer) { vkDestroyBuffer(dev, m.vertexBuffer, nullptr); vkFreeMemory(dev, m.vertexMemory, nullptr); }
    if (m.indexBuffer)  { vkDestroyBuffer(dev, m.indexBuffer, nullptr);  vkFreeMemory(dev, m.indexMemory, nullptr); }
    m = GpuMesh{};
}

int RenderSystem::MeshId(const std::string& name) const
{
    for (usize i = 0; i < m_meshes.size(); ++i)
        if (m_meshes[i].name == name) return static_cast<int>(i);
    return -1;
}

// ------------------------------------------------------------------ buffers

bool RenderSystem::CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                                VkMemoryPropertyFlags props,
                                VkBuffer* outBuffer, VkDeviceMemory* outMemory)
{
    VkDevice dev = m_ctx->Device();

    VkBufferCreateInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bi.size = size;
    bi.usage = usage;
    bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(dev, &bi, nullptr, outBuffer) != VK_SUCCESS) return false;

    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(dev, *outBuffer, &req);

    u32 memType = 0;
    if (!FindMemoryType(m_ctx->PhysicalDevice().handle, req.memoryTypeBits, props, &memType))
    {
        vkDestroyBuffer(dev, *outBuffer, nullptr);
        return false;
    }

    VkMemoryAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = memType;
    if (vkAllocateMemory(dev, &ai, nullptr, outMemory) != VK_SUCCESS)
    {
        vkDestroyBuffer(dev, *outBuffer, nullptr);
        return false;
    }
    vkBindBufferMemory(dev, *outBuffer, *outMemory, 0);
    return true;
}

void RenderSystem::CopyBufferFixed(VkDeviceMemory memory, VkDeviceSize size, const void* data)
{
    void* mapped = nullptr;
    if (vkMapMemory(m_ctx->Device(), memory, 0, size, 0, &mapped) != VK_SUCCESS)
        return;
    std::memcpy(mapped, data, static_cast<usize>(size));
    vkUnmapMemory(m_ctx->Device(), memory);
}

// ------------------------------------------------------------------- frame

// ------------------------------------------------- T3: pré-rotação (NDC)

// Derivação (conteúdo lógico W_l x H_l -> buffer W_b x H_b rodado):
// a projeção da cena/UI mapeia o conteúdo para NDC [-1,1]^2. O buffer é
// "a mesma imagem rodada pelo transform T". Queremos R tal que
// clip_b = R * clip_l produza exatamente isso, SEM esticar:
//  - 90°:  o buffer tem W_b=H_l, H_b=W_l. Um ponto NDC (x,y) do conteúdo
//          aparece no buffer em (y, -x) (rotação +90 em torno de Z, eixo
//          Y do buffer para baixo). Matriz: [c -s; s c] com c=0,s=1 e
//          inversão de sinal em Y (NDC Y cresce para cima, buffer para
//          baixo) — resultado: x_b = y_l ; y_b = -x_l.
//  - 180°: x_b = -x_l ; y_b = -y_l (W_b=W_l, H_b=H_l).
//  - 270°: x_b = -y_l ; y_b = x_l.
// Como [-1,1] mapeia 1:1 nos dois espaços (o aspect já foi composto na
// projection com o aspecto LÓGICO), a troca de eixos não estica.
vc::math::Mat4 RenderSystem::NdcRotation(VkSurfaceTransformFlagBitsKHR t,
                                         u32 contentW, u32 contentH)
{
    vc::math::Mat4 r = vc::math::Mat4::Identity();
    // membros [coluna][linha] (convenção do Math.hpp: m[c][r])
    switch (t)
    {
    case VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR:
        // x_b = y_l ; y_b = -x_l
        // (x_b = m[0][0]*x + m[1][0]*y => m[1][0]=1 dá x_b=y_l;
        //  y_b = m[0][1]*x + m[1][1]*y => m[0][1]=-1 dá y_b=-x_l)
        r = vc::math::Mat4::Identity();
        r.m[0][0] = 0.0f; r.m[0][1] = -1.0f;
        r.m[1][0] = 1.0f;  r.m[1][1] = 0.0f;
        break;
    case VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR:
        r.m[0][0] = -1.0f;
        r.m[1][1] = -1.0f;
        break;
    case VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR:
        // x_b = -y_l ; y_b = x_l
        r.m[0][0] = 0.0f; r.m[0][1] = 1.0f;
        r.m[1][0] = -1.0f; r.m[1][1] = 0.0f;
        break;
    default:
        break; // IDENTITY (e mirrors não suportados: identidade)
    }
    (void)contentW; (void)contentH; // NDC é normalizado; sem escala extra
    return r;
}

FrameResult RenderSystem::RenderFrame(const std::vector<RenderItem>& items,
                                      const vc::math::Mat4& viewProj,
                                      const TexturePool* currentTextures)
{
    if (!m_ready) return FrameResult::NoDevice;

    // Bloco 1: swapchain inválida (RecreateSurface falhou no último
    // restauro) — NUNCA se toca em handles mortos. O próximo restauro
    // da janela volta a tentar recriar tudo.
    if (!m_desc.offscreen && !m_swapchainValid) return FrameResult::Skip;

    // resize pendente
    if (m_resizePending && !m_desc.offscreen)
    {
        std::string err;
        if (m_swapchain.Recreate(m_pendingWidth, m_pendingHeight, &err))
        {
            m_width = m_swapchain.Width();
            m_height = m_swapchain.Height();
            m_stats.swapchainRecreations++;
            m_swapchainValid = true;
        }
        m_resizePending = false;
    }

    FrameSync& f = m_frames[m_frameIndex];

    // offscreen: sem acquire; usa o mesmo command buffer
    VkCommandBuffer cmd = f.commandBuffer;
    u32 imageIndex = 0;

    if (!m_desc.offscreen)
    {
        vkWaitForFences(m_ctx->Device(), 1, &f.inFlight, VK_TRUE, UINT64_MAX);

        // Bloco 1: o reset da fence só DEPOIS de um acquire com sucesso.
        // Antes: reset + acquire falhava -> saída antecipada deixava a
        // fence SEM sinal -> o próximo vkWaitForFences desta frame em voo
        // bloqueava PARA SEMPRE (ANR = "a app fecha ao importar"). Agora,
        // em qualquer saída antecipada a fence mantém-se sinalizada e o
        // próximo frame passa direto.
        bool recreate = false;
        bool surfaceLost = false;
        if (!m_swapchain.AcquireNext(f.imageAvailable, &imageIndex,
                                     &recreate, &surfaceLost))
        {
            if (surfaceLost)
            {
                // P5 (SURFACE_LOST / "superficie sem formatos"): a
                // VkSurfaceKHR MORREU (Android recria o ANativeWindow).
                // Recriar SÓ a swapchain chamava vkGetPhysicalDevice-
                // SurfaceFormatsKHR na superfície morta => 0 formatos =>
                // "superficie sem formatos" => swapchain destruída para
                // sempre (ecrã preto). AGORA: recriar a SUPERFÍCIE pela
                // plataforma UMA VEZ (cria nova ANTES de destruir a
                // antiga); se a janela ainda não estiver pronta
                // (CreateVulkanSurface falha), SALTA o frame e tenta de
                // novo no próximo — nunca em loop apertado, nunca
                // destrói a swapchain sobre a superfície morta.
                if (m_surface != nullptr &&
                    !RecreateSurface(m_width, m_height))
                {
                    // janela ainda sem superfície válida: esperar pelo
                    // próximo restauro (EXPOSED/RESTORED do SO)
                    if (g_rsHub)
                        g_rsHub->Report(
                            vd::Severity::Warning,
                            VYGO_DIAG_CODE(Renderer, 41),
                            "SURFACE_LOST: à espera de superfície válida "
                            "(frame saltado; nova tentativa no próximo "
                            "restauro)");
                    return FrameResult::Skip;
                }
                // superfície recriada com sucesso: o próximo acquire
                // segue sobre a nova swapchain
                return FrameResult::NeedRecreate;
            }
            if (recreate)
            {
                std::string err;
                m_swapchain.Recreate(m_width, m_height, &err);
                m_stats.swapchainRecreations++;
                return FrameResult::NeedRecreate;
            }
            return FrameResult::Skip;
        }
        vkResetFences(m_ctx->Device(), 1, &f.inFlight);
        cmd = f.commandBuffer;
        vkResetCommandBuffer(cmd, 0);
    }
    else
    {
        vkWaitForFences(m_ctx->Device(), 1, &f.inFlight, VK_TRUE, UINT64_MAX);
        vkResetFences(m_ctx->Device(), 1, &f.inFlight);
        vkResetCommandBuffer(cmd, 0);
    }

    m_currentImageIndex = imageIndex; // para screenshots da swapchain
    m_frameTextures = currentTextures;

    RecordCommandBuffer(cmd, imageIndex, items, viewProj);

    // submit
    VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    if (!m_desc.offscreen)
    {
        si.waitSemaphoreCount = 1;
        si.pWaitSemaphores = &f.imageAvailable;
        si.pWaitDstStageMask = &waitStage;
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &f.renderFinished;
    }
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;

    const VkResult submitR = vkQueueSubmit(m_ctx->GraphicsQueue(), 1, &si, f.inFlight);
    if (submitR != VK_SUCCESS)
    {
        RS_LOGE("vkQueueSubmit VkResult=%d (%s)",
                static_cast<int>(submitR), VkResultToString(submitR));
        if (g_rsHub)
            g_rsHub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Renderer, 40),
                            "vkQueueSubmit falhou");
        return FrameResult::Error;
    }
    if (!m_firstFrameLogged)
    {
        m_firstFrameLogged = true;
        RS_LOGI("VYGO_BOOT_012 primeiro command buffer submetido (frame=%u)",
                static_cast<unsigned>(m_stats.framesRendered + 1));
    }

    // offscreen: esperar e copiar para readback buffer
    if (m_desc.offscreen)
    {
        vkWaitForFences(m_ctx->Device(), 1, &f.inFlight, VK_TRUE, UINT64_MAX);

        // copiar para buffer legível
        VkCommandBufferBeginInfo bbi{};
        bbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        vkBeginCommandBuffer(m_readbackCmd, &bbi);
        VkBufferImageCopy region{};
        region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        region.imageSubresource.layerCount = 1;
        region.imageExtent = {m_width, m_height, 1};
        vkCmdCopyImageToBuffer(m_readbackCmd, m_offscreenImage,
                               VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               m_readbackBuffer, 1, &region);
        vkEndCommandBuffer(m_readbackCmd);

        VkSubmitInfo rsi{};
        rsi.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        rsi.commandBufferCount = 1;
        rsi.pCommandBuffers = &m_readbackCmd;
        vkQueueSubmit(m_ctx->GraphicsQueue(), 1, &rsi, m_readbackFence);
        vkWaitForFences(m_ctx->Device(), 1, &m_readbackFence, VK_TRUE, UINT64_MAX);
        vkResetFences(m_ctx->Device(), 1, &m_readbackFence);
    }
    else
    {
        bool recreate = false;
        if (m_swapchain.Present(m_presentQueue, imageIndex, f.renderFinished, &recreate))
        {
            if (!m_firstPresentLogged)
            {
                m_firstPresentLogged = true;
                RS_LOGI("VYGO_BOOT_011 primeiro present VkQueue OK (image=%u)",
                        imageIndex);
            }
        }
        else if (recreate)
        {
            std::string err;
            m_swapchain.Recreate(m_width, m_height, &err);
            m_stats.swapchainRecreations++;
            return FrameResult::NeedRecreate;
        }
        else
        {
            RS_LOGE("vkQueuePresentKHR falhou fora de recriacao de swapchain");
            return FrameResult::Error;
        }
    }

    m_frameIndex = (m_frameIndex + 1) % m_desc.framesInFlight;
    m_stats.framesRendered++;
    return FrameResult::Ok;
}

void RenderSystem::RecordCommandBuffer(VkCommandBuffer cmd, u32 imageIndex,
                                       const std::vector<RenderItem>& items,
                                       const vc::math::Mat4& viewProj)
{
    // T3: estado do frame para pré-rotação — exposto ao overlay ImGui e
    // ao input (mapear o toque do BUFFER para o espaço LÓGICO da UI,
    // o que o utilizador vê). IDENTITY => rotação nula.
    m_framePreRotated = !m_desc.offscreen && m_swapchain.NeedsContentRotation();
    m_frameTransform  = m_framePreRotated ? m_swapchain.Transform()
                                          : VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    m_frameContentW   = m_width;
    m_frameContentH   = m_height;
    if (m_framePreRotated && m_swapchain.IsRotated90())
        std::swap(m_frameContentW, m_frameContentH);

    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    vkBeginCommandBuffer(cmd, &bi);

    VkRenderPassBeginInfo rp{};
    rp.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    rp.renderPass = m_renderPass;
    rp.framebuffer = m_desc.offscreen ? m_offscreenFramebuffer
                                      : m_swapchain.Framebuffer(imageIndex);
    rp.renderArea.extent = {m_width, m_height};

    // fundo escuro VYGO (grafite)
    const VkClearValue clears[2] = {
        VkClearValue{{{0.071f, 0.075f, 0.086f, 1.0f}}}, // #12131D aprox.
        VkClearValue{{{1.0f, 0}}}                       // depth
    };
    rp.clearValueCount = 2;
    rp.pClearValues = clears;

    vkCmdBeginRenderPass(cmd, &rp, VK_SUBPASS_CONTENTS_INLINE);

    // T3: PRÉ-ROTAÇÃO (fallback: surface sem IDENTITY — Android antigo).
    // O buffer é apresentado já rodado pelo hardware; renderizamos o
    // conteúdo rodado NO MESMO SENTIDO para o utilizador o ver direito.
    // IDENTITY (caminho normal): rot=0 — custo zero, nada muda.
    // (m_framePreRotated/m_frameContentW/H já calculados no topo.)

    // viewport + scissor dinâmicos (espaço do BUFFER — conteúdo rodado)
    VkViewport viewport{0.0f, 0.0f, static_cast<f32>(m_width), static_cast<f32>(m_height), 0.0f, 1.0f};
    VkRect2D scissor{{0, 0}, {m_width, m_height}};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &scissor);

    // viewProj EFETIVO: rotação NDC aplicada ao conteúdo quando pré-rodado
    // (a cena é composta para o aspecto LÓGICO e a matriz roda-a para o
    // buffer W x H sem esticar).
    vc::math::Mat4 effViewProj = viewProj;
    if (m_framePreRotated)
    {
        const vc::math::Mat4 R = NdcRotation(m_frameTransform,
                                             m_frameContentW, m_frameContentH);
        effViewProj = R * viewProj;
    }

    // 1. sólidos — APENAS meshes PNC (m_meshIsPnu=false).
    // M10/T1: um mesh PNUT (importado; stride 56B vs 36B do PNC) cujo
    // material falhou caía aqui e era desenhado com o pipeline PNC —
    // bytes interpretados com stride errado => triângulos aleatórios.
    // PNUT segue EXCLUSIVAMENTE pelo pipeline PBR (2), com material
    // default se o próprio falhar (fallback válido, nunca lixo).
    bool boundSolid = false;
    for (const RenderItem& item : items)
    {
        if (item.isLine) continue;
        if (item.meshId < 0 || static_cast<usize>(item.meshId) >= m_meshes.size()) continue;
        // T1: nunca desenhar PNUT com o pipeline PNC
        if (item.meshId < static_cast<int>(m_meshIsPnu.size()) &&
            m_meshIsPnu[static_cast<usize>(item.meshId)])
            continue;
        const GpuMesh& mesh = m_meshes[static_cast<usize>(item.meshId)];
        if (mesh.vertexBuffer == VK_NULL_HANDLE) continue;

        if (!boundSolid)
        {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_solidPipeline);
            boundSolid = true;
        }

        PushConstants push;
        push.model = item.model;
        push.viewProj = effViewProj; // T3: com pré-rotação NDC se ativa
        vkCmdPushConstants(cmd, m_pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT,
                           0, sizeof(PushConstants), &push);

        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &mesh.vertexBuffer, &offset);
        if (mesh.indexCount > 0)
        {
            vkCmdBindIndexBuffer(cmd, mesh.indexBuffer, 0, VK_INDEX_TYPE_UINT32);
            vkCmdDrawIndexed(cmd, mesh.indexCount, 1, 0, 0, 0);
        }
        else
        {
            vkCmdDraw(cmd, mesh.vertexCount, 1, 0, 0);
        }
        m_stats.drawCalls++;
    }

    // 2. draws PBR (materiais do pipeline de assets) — após os sólidos
    //    M7 FIX B: PBR ANTES das linhas — os gizmos (linhas) ficam por
    //    CIMA de tudo (o modelo importado pintava por cima do gizmo)
    if (m_frameTextures != nullptr)
        DrawPbrItems(cmd, items, effViewProj, m_frameTextures); // T3

    // 3. linhas POR ÚLTIMO (grelha, eixos, gizmos) — overlay de tudo.
    //    M7 FIX B: vkCmdSetLineWidth com clamp do device (1px era
    //    subpíxel em DPI ~2.75: gizmo invisível).
    //    P2: as linhas comuns (grelha/eixos: isLine && !isOverlay) mantêm
    //    o pipeline COM depth test; os OVERLAY (gizmos do editor) vão
    //    num 2.º passe com o pipeline SEM depth test e linhas MAIS
    //    GROSSAS — o gizmo é a ferramenta de interação e tem de estar
    //    sempre visível, por cima da geometria.
    bool boundLine = false;
    bool boundOverlay = false;
    for (int pass = 0; pass < 2; ++pass)
    {
        const bool overlayPass = (pass == 1);
        for (const RenderItem& item : items)
        {
            if (!item.isLine) continue;
            if (item.isOverlay != overlayPass) continue;
            if (item.meshId < 0 || static_cast<usize>(item.meshId) >= m_meshes.size()) continue;
            const GpuMesh& mesh = m_meshes[static_cast<usize>(item.meshId)];
            if (mesh.vertexBuffer == VK_NULL_HANDLE) continue;

            if (overlayPass)
            {
                if (!boundOverlay)
                {
                    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                      m_lineOverlayPipeline);
                    // P2: linhas do gizmo MAIS GROSSAS que a grelha
                    // (clamp do device — wideLines quando disponível)
                    const f32 w = 3.0f < m_maxLineWidth ? 3.0f : m_maxLineWidth;
                    vkCmdSetLineWidth(cmd, w);
                    boundOverlay = true;
                }
            }
            else if (!boundLine)
            {
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                  m_linePipeline);
                vkCmdSetLineWidth(cmd, 2.0f < m_maxLineWidth ? 2.0f : m_maxLineWidth);
                boundLine = true;
            }

            PushConstants push;
            push.model = item.model;
            push.viewProj = viewProj;
            vkCmdPushConstants(cmd, m_pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT,
                               0, sizeof(PushConstants), &push);

            const VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &mesh.vertexBuffer, &offset);
            vkCmdDraw(cmd, mesh.vertexCount, 1, 0, 0);
            m_stats.drawCalls++;
        }
    }

    // overlay do editor (ImGui): dentro do render pass, após a cena.
    // T3: quando há pré-rotação (fallback sem IDENTITY), o overlay é
    // PRÉ-RODADO em RenderPreRotatedImGui() ANTES de chamar o callback
    // (a rotação dos vértices/clip-rects é feita no draw data). Com
    // IDENTITY (caminho normal) o callback desenha como sempre.
    if (m_overlayFn != nullptr)
        m_overlayFn(m_overlayUser, cmd);

    vkCmdEndRenderPass(cmd);
    vkEndCommandBuffer(cmd);
}

// ---------------------------------------------------------------- readback

std::vector<u8> RenderSystem::ReadbackSwapchainPixels()
{
    if (m_desc.offscreen) return ReadbackPixels();
    if (m_ctx == nullptr || m_readbackPool == VK_NULL_HANDLE) return {};

    VkDevice dev = m_ctx->Device();
    VkImage image = m_swapchain.Image(m_currentImageIndex);
    if (image == VK_NULL_HANDLE) return {};

    // buffer temporário para a cópia
    const VkDeviceSize size = VkDeviceSize(m_width) * m_height * 4;
    VkBuffer buf = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    if (!CreateBuffer(size, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      &buf, &mem))
        return {};

    // espera o frame em curso terminar antes de ler a imagem
    vkDeviceWaitIdle(dev);

    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    if (vkBeginCommandBuffer(m_readbackCmd, &bi) != VK_SUCCESS)
    {
        vkDestroyBuffer(dev, buf, nullptr);
        vkFreeMemory(dev, mem, nullptr);
        return {};
    }

    // barreira: PRESENT_SRC -> TRANSFER_SRC
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.srcAccessMask = VK_ACCESS_MEMORY_READ_BIT;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(m_readbackCmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr,
                         0, nullptr, 1, &barrier);

    VkBufferImageCopy region{};
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent = {m_width, m_height, 1};
    vkCmdCopyImageToBuffer(m_readbackCmd, image,
                           VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buf, 1, &region);

    // barreira de volta
    VkImageMemoryBarrier back = barrier;
    back.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    back.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT;
    back.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    back.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    vkCmdPipelineBarrier(m_readbackCmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr,
                         0, nullptr, 1, &back);
    vkEndCommandBuffer(m_readbackCmd);

    VkSubmitInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &m_readbackCmd;
    if (vkQueueSubmit(m_ctx->GraphicsQueue(), 1, &si, m_readbackFence) != VK_SUCCESS ||
        vkWaitForFences(dev, 1, &m_readbackFence, VK_TRUE, UINT64_MAX) != VK_SUCCESS)
    {
        vkResetFences(dev, 1, &m_readbackFence);
        vkDestroyBuffer(dev, buf, nullptr);
        vkFreeMemory(dev, mem, nullptr);
        return {};
    }
    vkResetFences(dev, 1, &m_readbackFence);

    std::vector<u8> pixels(static_cast<usize>(size));
    void* mapped = nullptr;
    if (vkMapMemory(dev, mem, 0, size, 0, &mapped) != VK_SUCCESS)
    {
        pixels.clear();
    }
    else
    {
        std::memcpy(pixels.data(), mapped, static_cast<usize>(size));
        vkUnmapMemory(dev, mem);
    }

    vkDestroyBuffer(dev, buf, nullptr);
    vkFreeMemory(dev, mem, nullptr);
    return pixels;
}

std::vector<u8> RenderSystem::ReadbackPixels()
{
    if (!m_desc.offscreen || m_readbackBuffer == VK_NULL_HANDLE) return {};

    const VkDeviceSize size = VkDeviceSize(m_width) * m_height * 4;
    void* mapped = nullptr;
    if (vkMapMemory(m_ctx->Device(), m_readbackMemory, 0, size, 0, &mapped) != VK_SUCCESS)
        return {};

    std::vector<u8> pixels(static_cast<usize>(size));
    std::memcpy(pixels.data(), mapped, static_cast<usize>(size));
    vkUnmapMemory(m_ctx->Device(), m_readbackMemory);
    return pixels;
}

// ----------------------------------------------------------------- shutdown

bool RenderSystem::RecreateSurface(u32 width, u32 height)
{
    // FIX 9 (ecrã escuro ao voltar do background): no Android o
    // ANativeWindow é DESTRUÍDO em background e RECONSTRUÍDO ao voltar
    // — a VkSurfaceKHR antiga aponta para uma janela morta (a swapchain
    // recriada sobre ela continuava preta).
    //
    // Bloco 1 (crash ao voltar do selector SAF): a ordem ANTES era
    // "destruir swapchain -> destruir superfície -> criar nova -> criar
    // swapchain". Se a criação da NOVA superfície falhava (janela ainda
    // sem ANativeWindow), ficávamos SEM superfície E SEM swapchain — e o
    // RenderFrame seguinte chamava vkAcquireNextImageKHR com handles
    // mortos (crash no driver). Ordem segura: criar a nova superfície
    // PRIMEIRO; só depois de ela existir destruir a antiga; se a nova
    // swapchain falhar, marcar inválida (RenderFrame salta os frames até
    // ao próximo restauro, sem tocar em handles mortos).
    if (!m_ready || m_desc.offscreen) return false;
    if (m_ctx == nullptr || m_surface == nullptr) return false;

    // 1) nova VkSurfaceKHR pela plataforma (SDL usa a janela ACTUAL).
    //    Se falhar, a antiga continua viva: o render prossegue nela
    //    (return false = o Runtime tenta de novo no próximo restauro).
    VkSurfaceKHR newSurface = VK_NULL_HANDLE;
    if (!m_surface->CreateVulkanSurface(m_ctx->Instance(), &newSurface))
    {
        RS_LOGE("FIX9: falha ao criar VkSurfaceKHR (SDL erro acima)");
        if (g_rsHub)
            g_rsHub->Report(vd::Severity::Error,
                            VYGO_DIAG_CODE(Renderer, 38),
                            "RecreateSurface: falha ao criar VkSurfaceKHR — "
                            "mantida a superfície anterior");
        return false;
    }

    // 2) com a nova superfície criada, libertar a antiga em segurança
    vkDeviceWaitIdle(m_ctx->Device());
    m_swapchain.Destroy(); // liberta as VkImage da swapchain antiga
    if (m_surfaceKHR != VK_NULL_HANDLE)
    {
        vkDestroySurfaceKHR(m_ctx->Instance(), m_surfaceKHR, nullptr);
    }
    m_surfaceKHR = newSurface;

    // 3) nova swapchain sobre a nova superfície
    std::string err;
    if (!m_swapchain.Create(m_ctx->PhysicalDevice().handle, m_ctx->Device(),
                            m_surfaceKHR, m_ctx->GraphicsQueueFamily(),
                            m_presentFamily, width, height, m_desc.vsync,
                            m_renderPass, &err))
    {
        RS_LOGE("FIX9: swapchain falhou ao recriar: %s", err.c_str());
        if (g_rsHub)
            g_rsHub->Report(vd::Severity::Error,
                            VYGO_DIAG_CODE(Renderer, 39),
                            "RecreateSurface: swapchain: " + err);
        m_swapchainValid = false;
        return false;
    }
    m_swapchainValid = true;
    m_width = m_swapchain.Width();
    m_height = m_swapchain.Height();
    m_stats.swapchainRecreations++;
    RS_LOGI("FIX9: superfície+swapchain recriadas (%ux%u)", m_width, m_height);
    return true;
}

void RenderSystem::Shutdown()
{
    ShutdownPbr();
    if (m_ctx == nullptr) return;
    VkDevice dev = m_ctx->Device();
    if (dev == VK_NULL_HANDLE) return;
    if (!m_ready && m_frames.empty() && m_meshes.empty() &&
        m_renderPass == VK_NULL_HANDLE && m_pipelineLayout == VK_NULL_HANDLE)
    {
        return; // já desligado
    }

    vkDeviceWaitIdle(dev);

    for (auto& m : m_meshes)
    {
        if (m.vertexBuffer) { vkDestroyBuffer(dev, m.vertexBuffer, nullptr); vkFreeMemory(dev, m.vertexMemory, nullptr); }
        if (m.indexBuffer)  { vkDestroyBuffer(dev, m.indexBuffer, nullptr);  vkFreeMemory(dev, m.indexMemory, nullptr); }
    }
    m_meshes.clear();

    for (auto& f : m_frames)
    {
        if (f.commandPool)   vkDestroyCommandPool(dev, f.commandPool, nullptr);
        if (f.imageAvailable) vkDestroySemaphore(dev, f.imageAvailable, nullptr);
        if (f.renderFinished) vkDestroySemaphore(dev, f.renderFinished, nullptr);
        if (f.inFlight)      vkDestroyFence(dev, f.inFlight, nullptr);
    }
    m_frames.clear();

    if (m_readbackBuffer) { vkDestroyBuffer(dev, m_readbackBuffer, nullptr); vkFreeMemory(dev, m_readbackMemory, nullptr); }
    if (m_readbackPool) vkDestroyCommandPool(dev, m_readbackPool, nullptr);
    if (m_readbackFence) vkDestroyFence(dev, m_readbackFence, nullptr);

    if (m_offscreenFramebuffer) vkDestroyFramebuffer(dev, m_offscreenFramebuffer, nullptr);
    if (m_offscreenView) vkDestroyImageView(dev, m_offscreenView, nullptr);
    if (m_offscreenImage) { vkDestroyImage(dev, m_offscreenImage, nullptr); vkFreeMemory(dev, m_offscreenMemory, nullptr); }
    if (m_offscreenDepthView) vkDestroyImageView(dev, m_offscreenDepthView, nullptr);
    if (m_offscreenDepthImage) { vkDestroyImage(dev, m_offscreenDepthImage, nullptr); vkFreeMemory(dev, m_offscreenDepthMemory, nullptr); }

    m_swapchain.Destroy();

    if (m_linePipeline)   vkDestroyPipeline(dev, m_linePipeline, nullptr);
    if (m_lineOverlayPipeline) vkDestroyPipeline(dev, m_lineOverlayPipeline, nullptr); // P2
    if (m_solidPipeline)  vkDestroyPipeline(dev, m_solidPipeline, nullptr);
    if (m_pipelineLayout) vkDestroyPipelineLayout(dev, m_pipelineLayout, nullptr);
    if (m_renderPass)     vkDestroyRenderPass(dev, m_renderPass, nullptr);
    if (m_surfaceKHR)     vkDestroySurfaceKHR(m_ctx->Instance(), m_surfaceKHR, nullptr);

    // anular tudo: Shutdown() é idempotente e o destrutor pode chamar de novo
    m_linePipeline = VK_NULL_HANDLE;
    m_lineOverlayPipeline = VK_NULL_HANDLE; // P2
    m_solidPipeline = VK_NULL_HANDLE;
    m_pipelineLayout = VK_NULL_HANDLE;
    m_renderPass = VK_NULL_HANDLE;
    m_surfaceKHR = VK_NULL_HANDLE;
    m_readbackBuffer = VK_NULL_HANDLE;
    m_readbackMemory = VK_NULL_HANDLE;
    m_readbackPool = VK_NULL_HANDLE;
    m_readbackFence = VK_NULL_HANDLE;
    m_readbackCmd = VK_NULL_HANDLE;
    m_offscreenFramebuffer = VK_NULL_HANDLE;
    m_offscreenView = VK_NULL_HANDLE;
    m_offscreenImage = VK_NULL_HANDLE;
    m_offscreenMemory = VK_NULL_HANDLE;
    m_offscreenDepthView = VK_NULL_HANDLE;
    m_offscreenDepthImage = VK_NULL_HANDLE;
    m_offscreenDepthMemory = VK_NULL_HANDLE;
    m_ready = false;
}

// --------------------------------------------------- comandos one-shot M4

VkCommandBuffer RenderSystem::BeginOneTimeCommands()
{
    if (m_readbackPool == VK_NULL_HANDLE) return VK_NULL_HANDLE;
    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(m_readbackCmd, &bi) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    return m_readbackCmd;
}

void RenderSystem::EndOneTimeCommands(VkCommandBuffer cmd)
{
    if (cmd == VK_NULL_HANDLE || cmd != m_readbackCmd) return;
    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    if (vkQueueSubmit(m_ctx->GraphicsQueue(), 1, &si, m_readbackFence)
            != VK_SUCCESS)
        return;
    vkWaitForFences(m_ctx->Device(), 1, &m_readbackFence, VK_TRUE,
                    UINT64_MAX);
    vkResetFences(m_ctx->Device(), 1, &m_readbackFence);
}


// =========================================================== PBR (Marco 4)

bool RenderSystem::CreatePbrPipeline()
{
    VkDevice dev = m_ctx->Device();

    // set 0 (material): UBO + 5 samplers (occlusion novo em 5A.3)
    const VkDescriptorSetLayoutBinding bindings[6] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {5, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
    };
    VkDescriptorSetLayoutCreateInfo dsl{};
    dsl.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    dsl.bindingCount = 6;
    dsl.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(dev, &dsl, nullptr, &m_pbrSetLayout) != VK_SUCCESS)
        return false;

    // set 1 (luzes): UBO global (5A.4)
    const VkDescriptorSetLayoutBinding lightBinding = {
        0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1,
        VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo dslLights{};
    dslLights.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    dslLights.bindingCount = 1;
    dslLights.pBindings = &lightBinding;
    if (vkCreateDescriptorSetLayout(dev, &dslLights, nullptr,
                                    &m_lightsSetLayout) != VK_SUCCESS)
        return false;

    const VkDescriptorPoolSize poolSizes[2] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 160},   // 128 materiais + extras
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 768},
    };
    VkDescriptorPoolCreateInfo dpi{};
    dpi.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    dpi.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    dpi.maxSets = 160;
    dpi.poolSizeCount = 2;
    dpi.pPoolSizes = poolSizes;
    if (vkCreateDescriptorPool(dev, &dpi, nullptr, &m_pbrDescriptorPool) != VK_SUCCESS)
        return false;

    VkSamplerCreateInfo sinfo{};
    sinfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sinfo.magFilter = VK_FILTER_LINEAR;
    sinfo.minFilter = VK_FILTER_LINEAR;
    sinfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sinfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sinfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sinfo.maxLod = VK_LOD_CLAMP_NONE;
    if (vkCreateSampler(dev, &sinfo, nullptr, &m_pbrSampler) != VK_SUCCESS)
        return false;

    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(PushConstants);
    const VkDescriptorSetLayout setLayouts[2] = {m_pbrSetLayout,
                                                m_lightsSetLayout};
    VkPipelineLayoutCreateInfo pli{};
    pli.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pli.setLayoutCount = 2;
    pli.pSetLayouts = setLayouts;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pushRange;
    if (vkCreatePipelineLayout(dev, &pli, nullptr, &m_pbrLayout) != VK_SUCCESS)
        return false;

    const VkVertexInputBindingDescription binding = {
        0, sizeof(VertexPNUT), VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription attribs[4] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(VertexPNUT, x)},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(VertexPNUT, nx)},
        {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(VertexPNUT, u)},
        {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(VertexPNUT, tx)},
    };
    VkPipelineVertexInputStateCreateInfo vi{};
    vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vi.vertexBindingDescriptionCount = 1;
    vi.pVertexBindingDescriptions = &binding;
    vi.vertexAttributeDescriptionCount = 4;
    vi.pVertexAttributeDescriptions = attribs;

    VkPipelineInputAssemblyStateCreateInfo ia{};
    ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkViewport viewport{0, 0, static_cast<f32>(m_width), static_cast<f32>(m_height), 0, 1};
    VkRect2D scissor{{0, 0}, {m_width, m_height}};
    VkPipelineViewportStateCreateInfo vp{};
    vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vp.viewportCount = 1;
    vp.pViewports = &viewport;
    vp.scissorCount = 1;
    vp.pScissors = &scissor;

    VkPipelineRasterizationStateCreateInfo rs{};
    rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE; // materiais double-sided comuns no GLTF
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo ms{};
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo dst{};
    dst.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    dst.depthTestEnable = VK_TRUE;
    dst.depthWriteEnable = VK_TRUE;
    dst.depthCompareOp = VK_COMPARE_OP_LESS;

    VkPipelineColorBlendAttachmentState att{};
    att.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                          VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo cb{};
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cb.attachmentCount = 1;
    cb.pAttachments = &att;

    VkShaderModule vert = VK_NULL_HANDLE, frag = VK_NULL_HANDLE;
    auto makeShader = [dev](const u32* code, usize words,
                             VkShaderModule* out) -> bool
    {
        VkShaderModuleCreateInfo ci{};
        ci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        ci.codeSize = words * 4;
        ci.pCode = code;
        return vkCreateShaderModule(dev, &ci, nullptr, out) == VK_SUCCESS;
    };
    if (!makeShader(kVygoPbrVertSpv, kVygoPbrVertSpv_wordCount, &vert))
        return false;
    if (!makeShader(kVygoPbrFragSpv, kVygoPbrFragSpv_wordCount, &frag))
    {
        vkDestroyShaderModule(dev, vert, nullptr);
        return false;
    }
    const VkPipelineShaderStageCreateInfo stages[2] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
         VK_SHADER_STAGE_VERTEX_BIT, vert, "main", nullptr},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
         VK_SHADER_STAGE_FRAGMENT_BIT, frag, "main", nullptr},
    };

    VkGraphicsPipelineCreateInfo pi{};
    pi.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pi.layout = m_pbrLayout;
    pi.renderPass = m_renderPass;
    pi.subpass = 0;
    pi.pVertexInputState = &vi;
    pi.pInputAssemblyState = &ia;
    pi.pViewportState = &vp;
    pi.pRasterizationState = &rs;
    pi.pMultisampleState = &ms;
    pi.pDepthStencilState = &dst;
    pi.pColorBlendState = &cb;
    pi.stageCount = 2;
    pi.pStages = stages;

    const VkResult r = vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &pi, nullptr, &m_pbrPipeline);
    vkDestroyShaderModule(dev, vert, nullptr);
    vkDestroyShaderModule(dev, frag, nullptr);
    return r == VK_SUCCESS;
}

int RenderSystem::UploadMeshPNUTInternal(const MeshPNUT& mesh, const std::string& name)
{
    if (mesh.vertices.empty() || mesh.indices.empty()) return -1;
    const u32 vcount = static_cast<u32>(mesh.vertices.size());
    for (u32 idx : mesh.indices)
        if (idx >= vcount) return -1;

    VkDevice dev = m_ctx->Device();
    const VkDeviceSize vSize = VkDeviceSize(vcount) * sizeof(VertexPNUT);
    const VkDeviceSize iSize = VkDeviceSize(mesh.indices.size()) * sizeof(u32);

    // staging (vértices + índices num buffer só)
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory stagingMem = VK_NULL_HANDLE;
    if (!CreateBuffer(vSize + iSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                      VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      &staging, &stagingMem))
        return -1;
    {
        void* mapped = nullptr;
        if (vkMapMemory(dev, stagingMem, 0, vSize + iSize, 0, &mapped) != VK_SUCCESS)
        {
            vkDestroyBuffer(dev, staging, nullptr);
            vkFreeMemory(dev, stagingMem, nullptr);
            return -1;
        }
        std::memcpy(mapped, mesh.vertices.data(), static_cast<usize>(vSize));
        std::memcpy(static_cast<char*>(mapped) + vSize,
                    mesh.indices.data(), static_cast<usize>(iSize));
        vkUnmapMemory(dev, stagingMem);
    }

    GpuMesh gm;
    if (!CreateBuffer(vSize, VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                              VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                      VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                      &gm.vertexBuffer, &gm.vertexMemory) ||
        !CreateBuffer(iSize, VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                              VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                      VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                      &gm.indexBuffer, &gm.indexMemory))
    {
        vkDestroyBuffer(dev, staging, nullptr);
        vkFreeMemory(dev, stagingMem, nullptr);
        if (gm.vertexBuffer != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(dev, gm.vertexBuffer, nullptr);
            vkFreeMemory(dev, gm.vertexMemory, nullptr);
        }
        return -1;
    }

    VkCommandBuffer cmd = BeginOneTimeCommands();
    if (cmd == VK_NULL_HANDLE)
    {
        vkDestroyBuffer(dev, staging, nullptr);
        vkFreeMemory(dev, stagingMem, nullptr);
        vkDestroyBuffer(dev, gm.vertexBuffer, nullptr);
        vkFreeMemory(dev, gm.vertexMemory, nullptr);
        vkDestroyBuffer(dev, gm.indexBuffer, nullptr);
        vkFreeMemory(dev, gm.indexMemory, nullptr);
        return -1;
    }
    VkBufferCopy c1{0, 0, vSize};
    vkCmdCopyBuffer(cmd, staging, gm.vertexBuffer, 1, &c1);
    VkBufferCopy c2{vSize, 0, iSize};
    vkCmdCopyBuffer(cmd, staging, gm.indexBuffer, 1, &c2);
    EndOneTimeCommands(cmd);
    vkDestroyBuffer(dev, staging, nullptr);
    vkFreeMemory(dev, stagingMem, nullptr);

    gm.vertexCount = vcount;
    gm.indexCount = static_cast<u32>(mesh.indices.size());
    gm.name = name;

    m_meshes.push_back(std::move(gm));
    const int id = static_cast<int>(m_meshes.size() - 1);
    m_meshIsPnu.resize(m_meshes.size(), false);
    m_meshIsPnu[id] = true;
    m_stats.meshesUploaded++;
    return id;
}

int RenderSystem::UploadMeshPNUT(const MeshPNUT& mesh, const std::string& name)
{
    if (!m_ready) return -1;
    return UploadMeshPNUTInternal(mesh, name);
}

// ETAPA 3: primitivas builtin (esfera/plano/cilindro/cone/torus/...)
// chegam SEM tangentes; o pipeline PBR espera VertexPNUT. Derivamos a
// tangente por triângulo a partir dos UVs (delta UV vs delta pos) —
// igual ao cálculo do GltfImporter para modelos — com acumulação por
// vértice partilhado (normais suaves da esfera/torus mantêm-se).
int RenderSystem::UploadMeshPNU(const MeshPNU& mesh, const std::string& name)
{
    if (!m_ready) return -1;

    MeshPNUT out;
    out.vertices.resize(mesh.vertices.size());
    for (usize i = 0; i < mesh.vertices.size(); ++i)
    {
        const VertexPNU& v = mesh.vertices[i];
        out.vertices[i] = VertexPNUT(v.x, v.y, v.z, v.nx, v.ny, v.nz,
                                     v.u, v.v, 1.0f, 0.0f, 0.0f, 1.0f);
    }
    // tangentes por triângulo (posição + uv), acumuladas no vértice
    if (mesh.indices.size() >= 3)
    {
        for (usize t = 0; t + 2 < mesh.indices.size(); t += 3)
        {
            const u32 i0 = mesh.indices[t];
            const u32 i1 = mesh.indices[t + 1];
            const u32 i2 = mesh.indices[t + 2];
            const VertexPNU& a = mesh.vertices[i0];
            const VertexPNU& b = mesh.vertices[i1];
            const VertexPNU& c = mesh.vertices[i2];
            const vc::math::Vec3 e1{b.x - a.x, b.y - a.y, b.z - a.z};
            const vc::math::Vec3 e2{c.x - a.x, c.y - a.y, c.z - a.z};
            const f32 du1 = b.u - a.u, dv1 = b.v - a.v;
            const f32 du2 = c.u - a.u, dv2 = c.v - a.v;
            const f32 det = du1 * dv2 - du2 * dv1;
            if (std::abs(det) < 1e-8f) continue; // UV degenerado
            const f32 inv = 1.0f / det;
            const vc::math::Vec3 tangent =
                (e1 * dv2 - e2 * dv1) * inv;
            for (const u32 idx : {i0, i1, i2})
            {
                VertexPNUT& outV = out.vertices[idx];
                outV.tx += tangent.x;
                outV.ty += tangent.y;
                outV.tz += tangent.z;
            }
        }
    }
    // normalizar tangentes acumuladas (ortonormalização de Gram-
    // Schmidt contra a normal, como no importador)
    for (VertexPNUT& v : out.vertices)
    {
        const vc::math::Vec3 t{v.tx, v.ty, v.tz};
        const vc::math::Vec3 n{v.nx, v.ny, v.nz};
        const vc::math::Vec3 g =
            (t - n * vc::math::Vec3::Dot(n, t));
        if (g.LengthSq() > 1e-10f)
        {
            const vc::math::Vec3 gn = g.Normalized();
            v.tx = gn.x; v.ty = gn.y; v.tz = gn.z;
        }
        // w = sinal do bitangent (padrão GLTF; UVs geradas por nós são
        // consistentes => +1)
        v.tw = 1.0f;
    }
    out.indices = mesh.indices;
    return UploadMeshPNUTInternal(out, name);
}

// ------------------------------------------------------------- materiais

void RenderSystem::WriteMaterialUbo(GpuMaterial& m)
{
    if (m.ubo == VK_NULL_HANDLE) return;
    // layout no shader: baseColor vec4, emissive vec4, params vec4
    struct UboData
    {
        vc::math::Vec4 base;
        vc::math::Vec4 emissive;
        vc::math::Vec4 params;
    } data{};
    data.base = m.baseColor;
    data.emissive = vc::math::Vec4(m.emissive.x, m.emissive.y, m.emissive.z, 0);
    f32 flags = 0.0f;
    if (m.texBaseColor >= 0) flags += 1.0f;
    if (m.texNormal >= 0) flags += 2.0f;
    if (m.texMetalRough >= 0) flags += 4.0f;
    if (m.texEmissive >= 0) flags += 8.0f;
    if (m.texOcclusion >= 0) flags += 16.0f;
    data.params = vc::math::Vec4(m.metallic, m.roughness, flags, 0);

    void* mapped = nullptr;
    if (vkMapMemory(m_ctx->Device(), m.uboMemory, 0, sizeof(UboData), 0,
                    &mapped) != VK_SUCCESS)
        return;
    std::memcpy(mapped, &data, sizeof(UboData));
    vkUnmapMemory(m_ctx->Device(), m.uboMemory);
}

bool RenderSystem::WriteMaterialDescriptors(GpuMaterial& m, const TexturePool* pool)
{
    if (pool == nullptr || m.set == VK_NULL_HANDLE) return false;
    VkDevice dev = m_ctx->Device();

    // amostra as views dos slots presentes (ou view dummy da textura 0)
    const GpuTexture& dummy = pool->Get(0);
    // FASE1/P0.2: pool SEM dummy (index 0 vazio) => não escrever um set
    // com views VK_NULL_HANDLE (crash no driver). Falhar controladamente:
    // o material fica inválido para o draw e o fallback decide.
    if (dummy.view == VK_NULL_HANDLE) return false;
    const GpuTexture& tBase = (m.texBaseColor >= 0) ? pool->Get(m.texBaseColor) : dummy;
    const GpuTexture& tNorm = (m.texNormal >= 0) ? pool->Get(m.texNormal) : dummy;
    const GpuTexture& tMR    = (m.texMetalRough >= 0) ? pool->Get(m.texMetalRough) : dummy;
    const GpuTexture& tEmis  = (m.texEmissive >= 0) ? pool->Get(m.texEmissive) : dummy;
    const GpuTexture& tOcc   = (m.texOcclusion >= 0) ? pool->Get(m.texOcclusion) : dummy;
    if (tBase.view == VK_NULL_HANDLE)
        return false; // pool vazio e material pede texturas

    const VkDescriptorBufferInfo uboInfo{m.ubo, 0, VK_WHOLE_SIZE};
    const VkDescriptorImageInfo imgBase{m_pbrSampler, tBase.view,
                                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo imgNorm{m_pbrSampler, tNorm.view,
                                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo imgMR{m_pbrSampler, tMR.view,
                                      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo imgEmis{m_pbrSampler, tEmis.view,
                                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo imgOcc{m_pbrSampler, tOcc.view,
                                       VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};

    VkWriteDescriptorSet writes[6]{};
    for (VkWriteDescriptorSet& w : writes)
    {
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = m.set;
        w.descriptorCount = 1;
    }
    writes[0].dstBinding = 0;
    writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    writes[0].pBufferInfo = &uboInfo;
    writes[1].dstBinding = 1;
    writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[1].pImageInfo = &imgBase;
    writes[2].dstBinding = 2;
    writes[2].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[2].pImageInfo = &imgNorm;
    writes[3].dstBinding = 3;
    writes[3].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[3].pImageInfo = &imgMR;
    writes[4].dstBinding = 4;
    writes[4].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[4].pImageInfo = &imgEmis;
    writes[5].dstBinding = 5;
    writes[5].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[5].pImageInfo = &imgOcc;
    vkUpdateDescriptorSets(dev, 6, writes, 0, nullptr);
    return true;
}

int RenderSystem::CreateMaterial(const GpuMaterial& desc, const TexturePool* textures,
                                 const std::string& debugName)
{
    (void)debugName;
    if (!m_ready || m_pbrSetLayout == VK_NULL_HANDLE) return -1;
    VkDevice dev = m_ctx->Device();

    GpuMaterial m = desc;
    if (!CreateBuffer(48, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                      VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      &m.ubo, &m.uboMemory))
        return -1;

    VkDescriptorSetAllocateInfo dsi{};
    dsi.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    dsi.descriptorPool = m_pbrDescriptorPool;
    dsi.descriptorSetCount = 1;
    dsi.pSetLayouts = &m_pbrSetLayout;
    if (vkAllocateDescriptorSets(dev, &dsi, &m.set) != VK_SUCCESS)
    {
        vkDestroyBuffer(dev, m.ubo, nullptr);
        vkFreeMemory(dev, m.uboMemory, nullptr);
        return -1;
    }

    m.valid = true;
    WriteMaterialUbo(m);
    // ETAPA 4 (raiz do SEGV na CI): descriptors não escritos (pool sem
    // dummy) deixavam o material "válido" com um set NUNCA inicializado
    // => primeiro draw PNU ligava descriptors lixo => SEGV no driver.
    // Falhar controlado (o chamador decide o fallback).
    if (!WriteMaterialDescriptors(m, textures))
    {
        vkDestroyBuffer(dev, m.ubo, nullptr);
        vkFreeMemory(dev, m.uboMemory, nullptr);
        m.valid = false;
        return -1;
    }

    if (!m_materialFree.empty())
    {
        const i32 id = m_materialFree.back();
        m_materialFree.pop_back();
        m_materials[id] = std::move(m);
        return id;
    }
    m_materials.push_back(std::move(m));
    return static_cast<int>(m_materials.size() - 1);
}

bool RenderSystem::RebindMaterial(int id, const TexturePool* textures)
{
    if (id < 0 || id >= static_cast<int>(m_materials.size())) return false;
    GpuMaterial& m = m_materials[id];
    if (!m.valid) return false;
    WriteMaterialUbo(m);
    return WriteMaterialDescriptors(m, textures);
}

const RenderSystem::GpuMaterial& RenderSystem::GetMaterial(int id) const
{
    static const GpuMaterial kInvalid{};
    if (id < 0 || id >= static_cast<int>(m_materials.size())) return kInvalid;
    return m_materials[id];
}

void RenderSystem::DestroyMaterial(int id)
{
    if (id < 0 || id >= static_cast<int>(m_materials.size())) return;
    GpuMaterial& m = m_materials[id];
    if (!m.valid) return;
    VkDevice dev = m_ctx->Device();
    vkFreeDescriptorSets(dev, m_pbrDescriptorPool, 1, &m.set);
    vkDestroyBuffer(dev, m.ubo, nullptr);
    vkFreeMemory(dev, m.uboMemory, nullptr);
    m = GpuMaterial{};
    m_materialFree.push_back(id);
}

// ------------------------------------------------------------- draw PBR

void RenderSystem::DrawPbrItems(VkCommandBuffer cmd,
                                const std::vector<RenderItem>& items,
                                const vc::math::Mat4& viewProj,
                                const TexturePool* textures)
{
    if (m_pbrPipeline == VK_NULL_HANDLE || textures == nullptr) return;

    // T1/FASE1-P0.2: fallback — se o material do item falhou (id<0/
    // inválido), desenhar com o material DEFAULT (cinza fosco). CRÍTICO:
    // o default é criado com o POOL DO FRAME (nunca nullptr). Com nullptr
    // o WriteMaterialDescriptors não escrevia os 6 bindings => descriptor
    // set incompleto => samplers inválidos => crash no driver Android
    // (era a causa do "import GLB fecha a app": material falhava no
    // rebind e o primeiro draw do fallback matava o processo).
    if (m_defaultMaterialId < 0)
        m_defaultMaterialId = CreateMaterial(GpuMaterial{}, textures,
                                             "default-fallback");
    // segurança extra: se o default existir mas os descriptors não forem
    // escritos (ex.: criado noutra altura sem pool), re-escrever com o
    // pool atual (dummy 1x1 branco nos slots sem textura).
    else if (m_defaultMaterialId < static_cast<int>(m_materials.size()) &&
             m_materials[m_defaultMaterialId].valid)
        RebindMaterial(m_defaultMaterialId, textures);
    const int fallbackMat = m_defaultMaterialId; // pode continuar -1
    // (se nem o default pôde ser criado, os itens sem material são
    //  saltados — nunca desenhados com pipeline errado)

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pbrPipeline);
    BindLights(cmd); // set 1: UBO de luzes

    for (const RenderItem& it : items)
    {
        if (it.meshId < 0 || it.meshId >= static_cast<int>(m_meshes.size()))
            continue;
        if (it.meshId >= static_cast<int>(m_meshIsPnu.size()) ||
            !m_meshIsPnu[it.meshId])
            continue; // mesh PNC ou tabela por cobrir: outro pipeline

        int matId = it.materialId;
        if (matId < 0 || matId >= static_cast<int>(m_materials.size()) ||
            !m_materials[matId].valid)
            matId = fallbackMat; // T1: fallback default
        // ETAPA 4 (raiz do SEGV na CI): fallback inválido (set nunca
        // escrito) também não se desenha — descriptors lixo matam o
        // driver; não desenhar é honesto, desenhar lixo não é
        if (matId < 0 || matId >= static_cast<int>(m_materials.size()) ||
            !m_materials[matId].valid)
            continue;
        const GpuMaterial& mat = m_materials[matId];
        const GpuMesh& mesh = m_meshes[it.meshId];

        PushConstants pc;
        pc.model = it.model;
        pc.viewProj = viewProj;
        vkCmdPushConstants(cmd, m_pbrLayout, VK_SHADER_STAGE_VERTEX_BIT,
                           0, sizeof(PushConstants), &pc);

        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                m_pbrLayout, 0, 1, &mat.set, 0, nullptr);

        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &mesh.vertexBuffer, &offset);
        vkCmdBindIndexBuffer(cmd, mesh.indexBuffer, 0, VK_INDEX_TYPE_UINT32);

        const u32 indexCount = (it.submeshIndexCount > 0)
            ? it.submeshIndexCount : mesh.indexCount;
        const u32 firstIndex = it.submeshIndexCount > 0
            ? it.submeshBaseIndex : 0;
        vkCmdDrawIndexed(cmd, indexCount, 1, firstIndex, 0, 0);
        m_stats.drawCalls++;
    }
}

// ------------------------------------------- bloco 3: prévia de imagem (ImGui)

VkDescriptorSet RenderSystem::PreviewDescriptor(const std::string& key,
                                                i32 textureId,
                                                const TexturePool* pool)
{
    if (m_ctx == nullptr || m_pbrSetLayout == VK_NULL_HANDLE ||
        m_pbrDescriptorPool == VK_NULL_HANDLE || pool == nullptr)
        return VK_NULL_HANDLE;

    // cache por chave (uma prévia por ficheiro — sem explodir o pool)
    for (const auto& [k, set] : m_previewSets)
        if (k == key) return set;

    if (textureId < 0 ||
        textureId >= static_cast<i32>(pool->Count()))
        return VK_NULL_HANDLE;
    const GpuTexture& tex = pool->Get(static_cast<usize>(textureId));
    if (!tex.valid || tex.view == VK_NULL_HANDLE) return VK_NULL_HANDLE;

    VkDescriptorSet set = VK_NULL_HANDLE;
    VkDescriptorSetAllocateInfo dsi{};
    dsi.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    dsi.descriptorPool = m_pbrDescriptorPool;
    dsi.descriptorSetCount = 1;
    dsi.pSetLayouts = &m_pbrSetLayout;
    if (vkAllocateDescriptorSets(m_ctx->Device(), &dsi, &set) != VK_SUCCESS)
        return VK_NULL_HANDLE;

    // binding 1 do layout do PBR = sampler2D (compatível com o backend
    // ImGui Vulkan: ImTextureID = VkDescriptorSet)
    const VkDescriptorImageInfo info{m_pbrSampler, tex.view,
                                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet w{};
    w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w.dstSet = set;
    w.dstBinding = 1;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    w.pImageInfo = &info;
    vkUpdateDescriptorSets(m_ctx->Device(), 1, &w, 0, nullptr);

    m_previewSets.emplace_back(key, set);
    return set;
}

void RenderSystem::ShutdownPbr()
{
    // luzes ANTES: o set vive no pool de descriptors destruído abaixo
    ShutdownLights();
    VkDevice dev = (m_ctx != nullptr) ? m_ctx->Device() : VK_NULL_HANDLE;
    if (dev == VK_NULL_HANDLE) return;
    // bloco 3: sets de pré-visualização (mesmo pool)
    for (auto& [key, set] : m_previewSets)
        if (set != VK_NULL_HANDLE)
            vkFreeDescriptorSets(dev, m_pbrDescriptorPool, 1, &set);
    m_previewSets.clear();
    for (GpuMaterial& m : m_materials)
    {
        if (!m.valid) continue;
        vkFreeDescriptorSets(dev, m_pbrDescriptorPool, 1, &m.set);
        vkDestroyBuffer(dev, m.ubo, nullptr);
        vkFreeMemory(dev, m.uboMemory, nullptr);
    }
    m_materials.clear();
    m_materialFree.clear();
    m_defaultMaterialId = -1; // T1: default pertencia a m_materials (limpo)
    if (m_pbrPipeline != VK_NULL_HANDLE)
        vkDestroyPipeline(dev, m_pbrPipeline, nullptr);
    if (m_pbrLayout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(dev, m_pbrLayout, nullptr);
    if (m_pbrSampler != VK_NULL_HANDLE)
        vkDestroySampler(dev, m_pbrSampler, nullptr);
    if (m_pbrDescriptorPool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(dev, m_pbrDescriptorPool, nullptr);
    if (m_pbrSetLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(dev, m_pbrSetLayout, nullptr);
    m_pbrPipeline = VK_NULL_HANDLE;
    m_pbrLayout = VK_NULL_HANDLE;
    m_pbrSampler = VK_NULL_HANDLE;
    m_pbrDescriptorPool = VK_NULL_HANDLE;
    m_pbrSetLayout = VK_NULL_HANDLE;
}


bool RenderSystem::UpdateMaterialFactors(int id, vc::math::Vec4 baseColor,
                                         vc::math::Vec3 emissive, f32 metallic,
                                         f32 roughness)
{
    if (id < 0 || id >= static_cast<int>(m_materials.size())) return false;
    GpuMaterial& m = m_materials[id];
    if (!m.valid) return false;
    m.baseColor = baseColor;
    m.emissive = emissive;
    m.metallic = metallic;
    m.roughness = roughness;
    WriteMaterialUbo(m);
    return true;
}


// ------------------------------------------------------------- luzes 5A.4

bool RenderSystem::CreateLightsResources()
{
    VkDevice dev = m_ctx->Device();
    // UBO: ambient vec4 + 8 luzes * 64B (bloco 7: +coneInner) + extra
    // vec4 = 16 + 512 + 16 = 544B
    if (!CreateBuffer(544, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                      VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      &m_lightsUbo, &m_lightsUboMemory))
        return false;

    VkDescriptorSetAllocateInfo dsi{};
    dsi.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    dsi.descriptorPool = m_pbrDescriptorPool;
    dsi.descriptorSetCount = 1;
    dsi.pSetLayouts = &m_lightsSetLayout;
    if (vkAllocateDescriptorSets(dev, &dsi, &m_lightsSet) != VK_SUCCESS)
        return false;

    const VkDescriptorBufferInfo info{m_lightsUbo, 0, VK_WHOLE_SIZE};
    VkWriteDescriptorSet w{};
    w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w.dstSet = m_lightsSet;
    w.dstBinding = 0;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    w.pBufferInfo = &info;
    vkUpdateDescriptorSets(dev, 1, &w, 0, nullptr);
    return true;
}

void RenderSystem::SetLights(const ShaderLight* lights, u32 count,
                             const vc::math::Vec3& ambient,
                             const vc::math::Vec3& cameraPos)
{
    if (m_lightsUbo == VK_NULL_HANDLE) return;
    if (count > kMaxShaderLights) count = kMaxShaderLights;

    // layout do shader: vec4 ambient; LightData[8] {3 vec4}; vec4 extra
    struct UboLayout
    {
        f32 ambient[4];
        f32 lightData[kMaxShaderLights][16]; // bloco 7: 4x vec4
        f32 extra[4];
    } data{};
    data.ambient[0] = ambient.x;
    data.ambient[1] = ambient.y;
    data.ambient[2] = ambient.z;
    data.ambient[3] = static_cast<f32>(count);
    // A4: extra.xyz = posição da câmara (V do PBR — ver pbr.frag)
    data.extra[0] = cameraPos.x;
    data.extra[1] = cameraPos.y;
    data.extra[2] = cameraPos.z;
    data.extra[3] = 0.0f;
    for (u32 i = 0; i < count; ++i)
    {
        f32* l = data.lightData[i];
        const ShaderLight& src = lights[i];
        l[0] = src.posDirType.x; l[1] = src.posDirType.y;
        l[2] = src.posDirType.z; l[3] = src.posDirType.w;
        l[4] = src.colorRange.x;  l[5] = src.colorRange.y;
        l[6] = src.colorRange.z;  l[7] = src.colorRange.w;
        l[8] = src.dirCutoff.x;   l[9] = src.dirCutoff.y;
        l[10] = src.dirCutoff.z;  l[11] = src.dirCutoff.w;
        l[12] = src.coneInner.x;  l[13] = src.coneInner.y;
        l[14] = src.coneInner.z;  l[15] = src.coneInner.w;
    }
    void* mapped = nullptr;
    if (vkMapMemory(m_ctx->Device(), m_lightsUboMemory, 0, sizeof(UboLayout),
                    0, &mapped) != VK_SUCCESS)
        return;
    std::memcpy(mapped, &data, sizeof(UboLayout));
    vkUnmapMemory(m_ctx->Device(), m_lightsUboMemory);
    m_lightsDirty = true;
}

void RenderSystem::BindLights(VkCommandBuffer cmd)
{
    if (m_lightsSet == VK_NULL_HANDLE) return;
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                            m_pbrLayout, 1, 1, &m_lightsSet, 0, nullptr);
}

void RenderSystem::ShutdownLights()
{
    VkDevice dev = (m_ctx != nullptr) ? m_ctx->Device() : VK_NULL_HANDLE;
    if (dev == VK_NULL_HANDLE) return;
    if (m_lightsSet != VK_NULL_HANDLE)
    {
        vkFreeDescriptorSets(dev, m_pbrDescriptorPool, 1, &m_lightsSet);
        m_lightsSet = VK_NULL_HANDLE;
    }
    if (m_lightsUbo != VK_NULL_HANDLE)
    {
        vkDestroyBuffer(dev, m_lightsUbo, nullptr);
        m_lightsUbo = VK_NULL_HANDLE;
    }
    if (m_lightsUboMemory != VK_NULL_HANDLE)
    {
        vkFreeMemory(dev, m_lightsUboMemory, nullptr);
        m_lightsUboMemory = VK_NULL_HANDLE;
    }
    if (m_lightsSetLayout != VK_NULL_HANDLE)
    {
        vkDestroyDescriptorSetLayout(dev, m_lightsSetLayout, nullptr);
        m_lightsSetLayout = VK_NULL_HANDLE;
    }
}

} // namespace vygo::vr
