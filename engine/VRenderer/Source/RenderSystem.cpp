// VYGO Engine — VRenderer/Source/RenderSystem.cpp
// Implementação do frame: sync, pipelines, buffers, record, present.

#include "VRenderer/RenderSystem.hpp"

#include "VDiagnostics/Diagnostics.hpp"

#include <algorithm>
#include <cstring>
#include <limits>

// shaders SPIR-V embutidos (gerados por scripts/compile_shaders.sh)
#include "BasicVert.spv.h"
#include "BasicFrag.spv.h"
#include "LineVert.spv.h"
#include "LineFrag.spv.h"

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
            if (g_rsHub)
                g_rsHub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Renderer, 32),
                                "RenderSystem: falha ao criar VkSurfaceKHR");
            return false;
        }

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
            if (g_rsHub)
                g_rsHub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Renderer, 33),
                                "RenderSystem: nenhuma fila apresenta na superficie");
            return false;
        }
        vkGetDeviceQueue(ctx->Device(), m_presentFamily, 0, &m_presentQueue);
    }

    if (!CreateRenderPass()) return false;
    if (!CreatePipelines()) return false;

    if (!m_desc.offscreen)
    {
        std::string err;
        if (!m_swapchain.Create(ctx->PhysicalDevice().handle, ctx->Device(), m_surfaceKHR,
                                ctx->GraphicsQueueFamily(), m_presentFamily,
                                m_width, m_height, m_desc.vsync, m_renderPass, &err))
        {
            if (g_rsHub)
                g_rsHub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Renderer, 34),
                                "RenderSystem: swapchain falhou: " + err);
            return false;
        }
        m_swapchainValid = true;
        m_width = m_swapchain.Width();
        m_height = m_swapchain.Height();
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
    dsLine.depthTestEnable = VK_FALSE; // linhas: sem depth (overlay de gizmos)
    dsLine.depthWriteEnable = VK_FALSE;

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

    vkDestroyShaderModule(dev, vertSolid, nullptr);
    vkDestroyShaderModule(dev, fragSolid, nullptr);
    vkDestroyShaderModule(dev, vertLine, nullptr);
    vkDestroyShaderModule(dev, fragLine, nullptr);

    if (!ok1 || !ok2)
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
        VkCommandPoolCreateInfo pc{};
        pc.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pc.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pc.queueFamilyIndex = m_ctx->GraphicsQueueFamily();
        if (vkCreateCommandPool(dev, &pc, nullptr, &f.commandPool) != VK_SUCCESS) return false;

        VkCommandBufferAllocateInfo cb{};
        cb.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cb.commandPool = f.commandPool;
        cb.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cb.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(dev, &cb, &f.commandBuffer) != VK_SUCCESS) return false;

        VkSemaphoreCreateInfo si{};
        si.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        if (vkCreateSemaphore(dev, &si, nullptr, &f.imageAvailable) != VK_SUCCESS) return false;
        if (vkCreateSemaphore(dev, &si, nullptr, &f.renderFinished) != VK_SUCCESS) return false;

        VkFenceCreateInfo fi{};
        fi.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fi.flags = VK_FENCE_CREATE_SIGNALED_BIT; // primeiro wait não bloqueia
        if (vkCreateFence(dev, &fi, nullptr, &f.inFlight) != VK_SUCCESS) return false;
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

FrameResult RenderSystem::RenderFrame(const std::vector<RenderItem>& items,
                                      const vc::math::Mat4& viewProj)
{
    if (!m_ready) return FrameResult::NoDevice;

    // resize pendente
    if (m_resizePending && !m_desc.offscreen)
    {
        std::string err;
        if (m_swapchain.Recreate(m_pendingWidth, m_pendingHeight, &err))
        {
            m_width = m_swapchain.Width();
            m_height = m_swapchain.Height();
            m_stats.swapchainRecreations++;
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
        vkResetFences(m_ctx->Device(), 1, &f.inFlight);

        bool recreate = false;
        if (!m_swapchain.AcquireNext(f.imageAvailable, &imageIndex, &recreate))
        {
            if (recreate)
            {
                std::string err;
                m_swapchain.Recreate(m_width, m_height, &err);
                m_stats.swapchainRecreations++;
                return FrameResult::NeedRecreate;
            }
            return FrameResult::Skip;
        }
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

    if (vkQueueSubmit(m_ctx->GraphicsQueue(), 1, &si, f.inFlight) != VK_SUCCESS)
    {
        if (g_rsHub)
            g_rsHub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Renderer, 40),
                            "vkQueueSubmit falhou");
        return FrameResult::Error;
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
        if (!m_swapchain.Present(m_presentQueue, imageIndex, f.renderFinished, &recreate))
        {
            if (recreate)
            {
                std::string err;
                m_swapchain.Recreate(m_width, m_height, &err);
                m_stats.swapchainRecreations++;
                return FrameResult::NeedRecreate;
            }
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

    // viewport + scissor dinâmicos
    VkViewport viewport{0.0f, 0.0f, static_cast<f32>(m_width), static_cast<f32>(m_height), 0.0f, 1.0f};
    VkRect2D scissor{{0, 0}, {m_width, m_height}};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &scissor);

    // 1. sólidos
    bool boundSolid = false;
    for (const RenderItem& item : items)
    {
        if (item.isLine) continue;
        if (item.meshId < 0 || static_cast<usize>(item.meshId) >= m_meshes.size()) continue;
        const GpuMesh& mesh = m_meshes[static_cast<usize>(item.meshId)];
        if (mesh.vertexBuffer == VK_NULL_HANDLE) continue;

        if (!boundSolid)
        {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_solidPipeline);
            boundSolid = true;
        }

        PushConstants push;
        push.model = item.model;
        push.viewProj = viewProj;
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

    // 2. linhas (grelha, eixos, futuros gizmos)
    bool boundLine = false;
    for (const RenderItem& item : items)
    {
        if (!item.isLine) continue;
        if (item.meshId < 0 || static_cast<usize>(item.meshId) >= m_meshes.size()) continue;
        const GpuMesh& mesh = m_meshes[static_cast<usize>(item.meshId)];
        if (mesh.vertexBuffer == VK_NULL_HANDLE) continue;

        if (!boundLine)
        {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_linePipeline);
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

    // overlay do editor (ImGui): dentro do render pass, após a cena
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

void RenderSystem::Shutdown()
{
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
    if (m_solidPipeline)  vkDestroyPipeline(dev, m_solidPipeline, nullptr);
    if (m_pipelineLayout) vkDestroyPipelineLayout(dev, m_pipelineLayout, nullptr);
    if (m_renderPass)     vkDestroyRenderPass(dev, m_renderPass, nullptr);
    if (m_surfaceKHR)     vkDestroySurfaceKHR(m_ctx->Instance(), m_surfaceKHR, nullptr);

    // anular tudo: Shutdown() é idempotente e o destrutor pode chamar de novo
    m_linePipeline = VK_NULL_HANDLE;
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

} // namespace vygo::vr
