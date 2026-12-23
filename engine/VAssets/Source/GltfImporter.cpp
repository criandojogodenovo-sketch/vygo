// VYGO Engine — VAssets/Source/GltfImporter.cpp
// GLTF 2.0/GLB → ImportedModel via cgltf (ADR-0011).
// Regras: nenhum accessor lido sem validar tipo/tamanho; materiais
// ausentes → material default; nodes formam a ModelScene em pré-ordem.

#include "VAssets/GltfImporter.hpp"
#include "VAssets/AssetPath.hpp"

#define CGLTF_IMPLEMENTATION
#include <cgltf.h>

#include <cmath>
#include <cstring>
#include <unordered_map>

namespace vygo::va
{

using vc::math::Quat;
using vc::math::Vec3;
using vc::math::Vec4;

namespace
{

std::string Err(const std::string& name, const std::string& stage,
                const std::string& cause)
{
    return "[" + name + "] import '" + stage + "': " + cause;
}

} // namespace

namespace gltf_detail
{

bool DecodeFloatAccessor(const void* cgltfAccessor, std::vector<f32>& out)
{
    const cgltf_accessor* acc = static_cast<const cgltf_accessor*>(cgltfAccessor);
    if (acc == nullptr) return false;
    if (acc->type == cgltf_type_invalid || acc->count == 0) return false;

    out.reserve(out.size() + acc->count * 4);
    for (cgltf_size i = 0; i < acc->count; ++i)
    {
        cgltf_float vals[4]{};
        const cgltf_bool ok =
            cgltf_accessor_read_float(acc, i, vals, 4);
        if (!ok) return false;
        // nº componentes conforme o tipo do accessor
        cgltf_size comps = 1;
        switch (acc->type)
        {
            case cgltf_type_vec2: comps = 2; break;
            case cgltf_type_vec3: comps = 3; break;
            case cgltf_type_vec4:
            case cgltf_type_mat2:
            case cgltf_type_mat3:
            case cgltf_type_mat4: comps = 4; break;
            default: comps = 1; break;
        }
        for (cgltf_size c = 0; c < comps; ++c) out.push_back(vals[c]);
    }
    return true;
}

} // namespace gltf_detail

std::shared_ptr<ImportedModel> ImportGltf(const char* data, usize size,
                                          const std::string& debugName,
                                          std::string* outError)
{
    auto fail = [&](const std::string& stage, const std::string& cause)
        -> std::shared_ptr<ImportedModel>
    {
        if (outError) *outError = Err(debugName, stage, cause);
        return {};
    };

    cgltf_options opts{};
    cgltf_data* gltf = nullptr;
    cgltf_result r = cgltf_parse(&opts, data, size, &gltf);
    if (r != cgltf_result_success)
        return fail("parse", r == cgltf_result_data_too_short
                          ? "ficheiro truncado ou vazio"
                          : "GLTF invalido (estrutura)");
    struct GltfGuard
    {
        cgltf_data* d;
        ~GltfGuard() { cgltf_free(d); }
    } guard{gltf};

    // cgltf resolve uris relativas a partir de gltf_path (diretório do fonte)
    const std::string srcPath = debugName; // caminho tal como dado pelo caller
    const std::string baseDir = AssetPath::Parent(srcPath);
    const char* gltfPath = (baseDir == "." || baseDir.empty())
        ? srcPath.c_str()   // uri relativa ao CWD
        : srcPath.c_str();
    if (cgltf_load_buffers(&opts, gltf, gltfPath) != cgltf_result_success)
        return fail("buffers", "buffer externo ilegivel ou dados invalidos");
    if (cgltf_validate(gltf) != cgltf_result_success)
        return fail("validate", "GLTF inconsistente (referencias internas)");

    if (gltf->meshes_count == 0)
        return fail("meshes", "GLTF sem meshes (nada a importar)");

    const cgltf_scene* scene =
        (gltf->scene != nullptr) ? gltf->scene
        : (gltf->scenes_count > 0 ? &gltf->scenes[0] : nullptr);
    if (scene == nullptr || scene->nodes_count == 0)
        return fail("scene", "GLTF sem cena/nodes");

    auto model = std::make_shared<ImportedModel>();
    model->data.name = AssetPath::Stem(debugName);
    MeshData& mesh = model->data.mesh;

    // ------------------------------------------------ materiais primeiro
    for (usize mi = 0; mi < gltf->materials_count; ++mi)
    {
        const cgltf_material& gm = gltf->materials[mi];
        const cgltf_pbr_metallic_roughness& pbr = gm.pbr_metallic_roughness;

        MaterialData m;
        m.name = gm.name ? gm.name : ("material" + std::to_string(mi));
        m.baseColorFactor = Vec4(pbr.base_color_factor[0],
                                 pbr.base_color_factor[1],
                                 pbr.base_color_factor[2],
                                 pbr.base_color_factor[3]);
        m.metallicFactor = static_cast<f32>(pbr.metallic_factor);
        m.roughnessFactor = static_cast<f32>(pbr.roughness_factor);
        m.emissiveFactor = Vec3(gm.emissive_factor[0],
                                gm.emissive_factor[1],
                                gm.emissive_factor[2]);
        m.doubleSided = gm.double_sided != 0;

        auto addTex = [&](const cgltf_texture_view& tv, TextureRef::Slot slot)
        {
            if (tv.texture == nullptr || tv.texture->image == nullptr) return;
            TextureRef t;
            t.slot = slot;
            t.uvSet = static_cast<u32>(tv.texcoord);
            t.scaleFactor = static_cast<f32>(tv.scale);
            const cgltf_image* img = tv.texture->image;
            if (img->uri != nullptr && img->uri[0] != '\0')
                t.path = AssetPath::Normalize(img->uri);
            else
                t.path = "embedded://" + AssetPath::FileName(debugName) +
                         "#" + std::to_string(
                             static_cast<usize>(img - gltf->images));
            m.textures.push_back(std::move(t));
        };
        addTex(pbr.base_color_texture, TextureRef::Slot::BaseColor);
        addTex(gm.normal_texture, TextureRef::Slot::Normal);
        addTex(pbr.metallic_roughness_texture,
               TextureRef::Slot::MetallicRoughness);
        addTex(gm.occlusion_texture, TextureRef::Slot::Occlusion);
        addTex(gm.emissive_texture, TextureRef::Slot::Emissive);

        model->data.materials.push_back(std::move(m));
    }
    if (model->data.materials.empty())
    {
        MaterialData def;
        def.name = "default";
        model->data.materials.push_back(std::move(def));
    }

    // --------------------------------------------------- percurso de nodes
    Vec3 bmin{1e30f, 1e30f, 1e30f};
    Vec3 bmax{-1e30f, -1e30f, -1e30f};

    // índice do node gltf -> índice em ModelScene (pré-ordem)
    std::unordered_map<const cgltf_node*, usize> nodeIndex;

    // processa um node: regista no ModelScene e empilha filhos
    // (iterativo com pilha explícita; filhos invertidos para pré-ordem)
    std::vector<cgltf_node*> stack;
    for (usize i = 0; i < scene->nodes_count; ++i)
        stack.push_back(scene->nodes[i]);

    while (!stack.empty())
    {
        cgltf_node* node = stack.back();
        stack.pop_back();

        const usize myIndex = model->scene.nodes.size();
        nodeIndex[node] = myIndex;

        ModelNode mn;
        mn.name = node->name ? node->name : "";
        cgltf_float m16[16];
        cgltf_node_transform_local(node, m16);
        // cgltf devolve matriz coluna-major (m16[col*4+row])
        mn.position = Vec3(m16[12], m16[13], m16[14]);
        // rotação: extrair quaternion da 3x3 superior
        {
            // m = [[c0x c1x c2x], ...] colunas
            const f32 m00 = m16[0], m10 = m16[1], m20 = m16[2];
            const f32 m01 = m16[4], m11 = m16[5], m21 = m16[6];
            const f32 m02 = m16[8], m12 = m16[9], m22 = m16[10];
            f32 tr = m00 + m11 + m22;
            Quat q;
            if (tr > 0)
            {
                const f32 s = std::sqrt(tr + 1.0f) * 2.0f;
                q = Quat((m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s,
                         s * 0.25f);
            }
            else if (m00 > m11 && m00 > m22)
            {
                const f32 s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
                q = Quat(s * 0.25f, (m01 + m10) / s, (m02 + m20) / s,
                         (m21 - m12) / s);
            }
            else if (m11 > m22)
            {
                const f32 s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
                q = Quat((m01 + m10) / s, s * 0.25f, (m12 + m21) / s,
                         (m02 - m20) / s);
            }
            else
            {
                const f32 s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
                q = Quat((m02 + m20) / s, (m12 + m21) / s, s * 0.25f,
                         (m10 - m01) / s);
            }
            mn.rotation = q.Normalized();
            // escala: comprimento das colunas
            const f32 sx = std::sqrt(m00 * m00 + m10 * m10 + m20 * m20);
            const f32 sy = std::sqrt(m01 * m01 + m11 * m11 + m21 * m21);
            const f32 sz = std::sqrt(m02 * m02 + m12 * m12 + m22 * m22);
            mn.scale = Vec3(sx > 1e-6f ? sx : 1.0f, sy > 1e-6f ? sy : 1.0f,
                            sz > 1e-6f ? sz : 1.0f);
        }

        if (node->mesh != nullptr)
        {
            mn.meshSubmeshStart = mesh.submeshes.size();
            for (usize pi = 0; pi < node->mesh->primitives_count; ++pi)
            {
                const cgltf_primitive& prim = node->mesh->primitives[pi];
                if (prim.type != cgltf_primitive_type_triangles) continue;

                // atributos
                const cgltf_attribute* posAttr = nullptr;
                const cgltf_attribute* nrmAttr = nullptr;
                const cgltf_attribute* uvAttr = nullptr;
                const cgltf_attribute* tanAttr = nullptr;
                for (usize ai = 0; ai < prim.attributes_count; ++ai)
                {
                    const cgltf_attribute& a = prim.attributes[ai];
                    switch (a.type)
                    {
                        case cgltf_attribute_type_position: posAttr = &a; break;
                        case cgltf_attribute_type_normal:   nrmAttr = &a; break;
                        case cgltf_attribute_type_texcoord:
                            if (a.data != nullptr &&
                                a.data == (uvAttr ? uvAttr->data : nullptr))
                                break; // já temos
                            if (uvAttr == nullptr ||
                                a.index < uvAttr->index)
                                uvAttr = &a;
                            break;
                        case cgltf_attribute_type_tangent:  tanAttr = &a; break;
                        default: break;
                    }
                }
                if (posAttr == nullptr || posAttr->data == nullptr)
                    return fail("vertices", "primitiva sem POSITION");

                const usize vtxBase = mesh.VertexCount();
                const usize indexBase = mesh.indices.size();

                // POSITION
                std::vector<f32> pos;
                if (!gltf_detail::DecodeFloatAccessor(posAttr->data, pos))
                    return fail("vertices", "POSITION ilegivel");
                const usize vcount = pos.size() / 3;
                if (vcount == 0) return fail("vertices", "0 vertices");
                for (f32 v : pos)
                    if (!std::isfinite(v))
                        return fail("vertices", "POSITION com NaN/inf");
                mesh.positions.insert(mesh.positions.end(),
                                      pos.begin(), pos.end());
                for (usize v = 0; v < vcount; ++v)
                {
                    bmin.x = std::min(bmin.x, pos[v * 3 + 0]);
                    bmin.y = std::min(bmin.y, pos[v * 3 + 1]);
                    bmin.z = std::min(bmin.z, pos[v * 3 + 2]);
                    bmax.x = std::max(bmax.x, pos[v * 3 + 0]);
                    bmax.y = std::max(bmax.y, pos[v * 3 + 1]);
                    bmax.z = std::max(bmax.z, pos[v * 3 + 2]);
                }

                // NORMAL
                if (nrmAttr != nullptr && nrmAttr->data != nullptr)
                {
                    std::vector<f32> nrm;
                    if (gltf_detail::DecodeFloatAccessor(nrmAttr->data, nrm))
                    {
                        if (nrm.size() / 3 != vcount)
                            return fail("vertices", "NORMAL count errado");
                        mesh.normals.insert(mesh.normals.end(),
                                            nrm.begin(), nrm.end());
                    }
                }
                // UV (primeiro set)
                if (uvAttr != nullptr && uvAttr->data != nullptr)
                {
                    std::vector<f32> uv;
                    if (gltf_detail::DecodeFloatAccessor(uvAttr->data, uv))
                    {
                        if (uv.size() / 2 != vcount)
                            return fail("vertices", "UV count errado");
                        mesh.uvs.insert(mesh.uvs.end(), uv.begin(), uv.end());
                    }
                }
                // TANGENT
                if (tanAttr != nullptr && tanAttr->data != nullptr)
                {
                    std::vector<f32> tan;
                    if (gltf_detail::DecodeFloatAccessor(tanAttr->data, tan))
                    {
                        if (tan.size() / 4 != vcount)
                            return fail("vertices", "TANGENT count errado");
                        mesh.tangents.insert(mesh.tangents.end(),
                                             tan.begin(), tan.end());
                    }
                }

                // INDICES
                if (prim.indices != nullptr)
                {
                    const cgltf_accessor* ia = prim.indices;
                    mesh.indices.reserve(mesh.indices.size() + ia->count);
                    for (cgltf_size i = 0; i < ia->count; ++i)
                    {
                        const cgltf_size idx = cgltf_accessor_read_index(ia, i);
                        const u64 abs = u64(idx) + vtxBase;
                        if (abs > std::numeric_limits<u32>::max())
                            return fail("indices", "indice fora de u32");
                        mesh.indices.push_back(static_cast<u32>(abs));
                    }
                }
                else
                {
                    if (vcount % 3 != 0)
                        return fail("indices",
                                    "sem indices e count nao triangular");
                    for (usize i = 0; i < vcount; ++i)
                        mesh.indices.push_back(static_cast<u32>(vtxBase + i));
                }

                SubMeshData sm;
                sm.firstIndex = static_cast<u32>(indexBase);
                sm.indexCount =
                    static_cast<u32>(mesh.indices.size() - indexBase);
                sm.materialIndex = (prim.material != nullptr)
                    ? static_cast<u32>(prim.material - gltf->materials)
                    : 0;
                sm.sourceName = mn.name;
                mesh.submeshes.push_back(std::move(sm));
            }
            mn.meshSubmeshCount = mesh.submeshes.size() - mn.meshSubmeshStart;
        }

        model->scene.nodes.push_back(std::move(mn));

        // filhos em ordem inversa => pop devolve o 1º filho (pré-ordem)
        for (usize c = node->children_count; c-- > 0;)
            stack.push_back(node->children[c]);
    }

    // raízes + children (agora todos os índices existem)
    for (usize i = 0; i < scene->nodes_count; ++i)
        model->scene.roots.push_back(i); // raízes foram processadas primeiro
    // NOTA: raízes são os primeiros scene->nodes_count processados, mas os
    // índices do ModelScene não coincidem com essa ordem quando há filhos;
    // obtemos os índices reais: um node raiz é o processado quando o stack
    // inicial o consumiu — guardamos os primeiros índices por ordem de
    // processamento (o map preserva por endereço).
    model->scene.roots.clear();
    for (usize i = 0; i < scene->nodes_count; ++i)
    {
        auto it = nodeIndex.find(scene->nodes[i]);
        model->scene.roots.push_back(it->second);
    }
    // children: percorrer os nodes gltf em qualquer ordem e ligar
    for (usize i = 0; i < gltf->nodes_count; ++i)
    {
        const cgltf_node* n = &gltf->nodes[i];
        auto it = nodeIndex.find(n);
        if (it == nodeIndex.end()) continue; // node fora da cena default
        const usize pi = it->second;
        for (usize c = 0; c < n->children_count; ++c)
        {
            auto cit = nodeIndex.find(n->children[c]);
            if (cit != nodeIndex.end())
                model->scene.nodes[pi].children.push_back(cit->second);
        }
    }

    mesh.bounds.min = bmin;
    mesh.bounds.max = bmax;
    if (!mesh.bounds.IsValid())
        return fail("bounds", "modelo degenerado");

    const char* vErr = MeshData::Validate(mesh);
    if (vErr != nullptr) return fail("validate-mesh", vErr);

    return model;
}

} // namespace vygo::va
