// VYGO Engine — VEditor/Source/SceneSerializer.cpp
// Formato .vscene v1 (JSON):
// {
//   "vygo_scene": true, "version": 1, "name": "MainScene",
//   "nextIdHint": 12,
//   "objects": [
//     { "id": 3, "name": "Cube", "parent": null,     // parent = id ou null
//       "components": [
//         { "type": "VTransform", "position": [x,y,z], "rotationQuat": [x,y,z,w],
//           "scale": [x,y,z] },
//         { "type": "VMeshRenderer", "mesh": "cube", "material": "" },
//         { "type": "VCamera", "fov": 60, "near": 0.1, "far": 100 }
//       ] }
//   ],
//   "activeCamera": 3
// }
// IDs são "handle estável" persistentes no ficheiro (índice+geração) —
// usados para reconstruir a hierarquia e a câmara ativa.

#include "VEditor/SceneSerializer.hpp"

#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"

#include <nlohmann/json.hpp>

#include <cstdio>
#include <fstream>
#include <sstream>
#include <filesystem>

namespace vygo::ved
{

using nlohmann::json;
using vygo::vo::VObject;

namespace
{

// ------------------------------------------------------------- helpers IO

bool WriteFileAtomic(const std::string& path, const std::string& content)
{
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f.is_open()) return false;
        f.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!f.good()) { f.close(); std::remove(tmp.c_str()); return false; }
    }
    // ETAPA 4 (MSVC CI): std::rename do UCRT falha com EEXIST quando o
    // destino existe (o SaveScene do editor/testes regrava por cima);
    // filesystem::rename faz REPLACE_EXISTING também no Windows
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    return !ec;
}

bool ReadFile(const std::string& path, std::string* out)
{
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    *out = ss.str();
    return true;
}

// ----------------------------------------------------------- serialização

json TransformToJson(const vygo::vo::VTransform& t)
{
    json j;
    j["type"] = "VTransform";
    j["position"] = {t.position.x, t.position.y, t.position.z};
    j["rotationQuat"] = {t.rotation.x, t.rotation.y, t.rotation.z, t.rotation.w};
    j["scale"] = {t.scale.x, t.scale.y, t.scale.z};
    return j;
}

json MeshRendererToJson(const vygo::vo::VMeshRenderer& m)
{
    json j;
    j["type"] = "VMeshRenderer";
    j["mesh"] = m.meshName;
    j["material"] = m.materialName;
    j["enabled"] = m.Enabled();
    return j;
}

json CameraToJson(const vygo::vo::VCamera& c)
{
    json j;
    j["type"] = "VCamera";
    j["fov"] = c.fovYDegrees;
    j["near"] = c.nearPlane;
    j["far"] = c.farPlane;
    return j;
}

SerializeError SaveInternal(vs::SceneManager& scene, json* out,
                            SerializeStats* stats)
{
    json j;
    j["vygo_scene"] = true;
    j["version"] = kVSceneFormatVersion;
    j["name"] = scene.Name();

    json objects = json::array();
    u32 compCount = 0;

    scene.ForEach([&](VObject* obj)
    {
        json o;
        o["id"] = obj->Id().Packed();
        o["name"] = obj->Name();
        o["parent"] = (obj->Parent() != nullptr)
            ? json(obj->Parent()->Id().Packed()) : json(nullptr);

        json comps = json::array();
        for (usize ci = 0; ci < obj->ComponentCount(); ++ci)
        {
            // ComponentCount + iteração: usamos FindComponent por tipo
            (void)ci;
            break;
        }
        // componentes conhecidos (um por tipo na arquitetura atual)
        if (auto* t = obj->FindComponent<vygo::vo::VTransform>())
        {
            comps.push_back(TransformToJson(*t));
            ++compCount;
        }
        if (auto* m = obj->FindComponent<vygo::vo::VMeshRenderer>())
        {
            comps.push_back(MeshRendererToJson(*m));
            ++compCount;
        }
        if (auto* c = obj->FindComponent<vygo::vo::VCamera>())
        {
            comps.push_back(CameraToJson(*c));
            ++compCount;
        }
        if (auto* l = obj->FindComponent<vygo::vo::VLight>())
        {
            json lj;
            lj["type"] = "VLight";
            lj["lightType"] = l->type; // 0 dir / 1 point / 2 spot
            lj["color"] = {l->color.x, l->color.y, l->color.z};
            lj["intensity"] = l->intensity;
            lj["range"] = l->range;
            if (l->type == 2)
            {
                lj["innerCutoff"] = l->innerCutoffDeg;
                lj["outerCutoff"] = l->outerCutoffDeg;
            }
            lj["direction"] = {l->localDirection.x, l->localDirection.y,
                               l->localDirection.z};
            lj["enabled"] = l->enabled;
            comps.push_back(std::move(lj));
            ++compCount;
        }
        // FASE 4 (bloco 2): corpo físico — tipo de movimento, massa,
        // atrito, ressalto e gravidade por corpo
        if (auto* b = obj->FindComponent<vygo::vo::VBody>())
        {
            json bj;
            bj["type"] = "VBody";
            bj["bodyType"] = b->type; // 0 estático / 1 rígido / 2 cinemático
            bj["mass"] = b->mass;
            bj["friction"] = b->friction;
            bj["restitution"] = b->restitution;
            bj["gravityOn"] = b->gravityOn;
            bj["enabled"] = b->Enabled();
            comps.push_back(std::move(bj));
            ++compCount;
        }
        // FASE 4 (bloco 3): colisor — forma, tamanho, offset/rotação
        // LOCAL e trigger
        if (auto* c = obj->FindComponent<vygo::vo::VCollider>())
        {
            json cj;
            cj["type"] = "VCollider";
            cj["shape"] = c->shape; // 0 caixa/1 esfera/2 cápsula/3 plano/4 malha
            cj["size"] = {c->size.x, c->size.y, c->size.z};
            cj["offset"] = {c->offset.x, c->offset.y, c->offset.z};
            cj["offsetEuler"] = {c->offsetEulerDeg.x, c->offsetEulerDeg.y,
                                 c->offsetEulerDeg.z};
            cj["trigger"] = c->trigger;
            cj["mesh"] = c->meshName;
            cj["enabled"] = c->Enabled();
            comps.push_back(std::move(cj));
            ++compCount;
        }
        o["components"] = comps;
        objects.push_back(o);
    });

    j["objects"] = objects;
    j["activeCamera"] = (scene.ActiveCamera() != vygo::vc::kInvalidObjectId)
        ? json(scene.ActiveCamera().Packed()) : json(nullptr);

    *out = std::move(j);
    if (stats)
    {
        stats->objectCount = static_cast<u32>(objects.size());
        stats->componentCount = compCount;
    }
    return SerializeError::Fine();
}

// --------------------------------------------------------- desserialização

SerializeError LoadInternal(vs::SceneManager& scene, const json& j,
                            SerializeStats* stats)
{
    if (!j.is_object())
        return SerializeError::Fail("ficheiro nao e um objeto JSON");

    if (!j.contains("vygo_scene") || !j["vygo_scene"].get<bool>())
        return SerializeError::Fail("ficheiro sem marcador vygo_scene (nao e uma cena VYGO)");

    if (!j.contains("version"))
        return SerializeError::Fail("ficheiro sem versao de formato");
    const u32 version = j["version"].get<u32>();
    if (version > kVSceneFormatVersion)
        return SerializeError::Fail("versao " + std::to_string(version) +
                                    " superior a suportada (" +
                                    std::to_string(kVSceneFormatVersion) + ")");

    // nome
    std::string name = "Scene";
    if (j.contains("name") && j["name"].is_string())
        name = j["name"].get<std::string>();

    if (!j.contains("objects") || !j["objects"].is_array())
        return SerializeError::Fail("cena sem array 'objects'");

    // primeira passada: validar IDs únicos e estrutura
    std::vector<vygo::vc::ObjectId> ids;
    for (const auto& o : j["objects"])
    {
        if (!o.is_object() || !o.contains("id") || !o.contains("name"))
            return SerializeError::Fail("objeto invalido (sem id/nome)");
        const u64 packed = o["id"].get<u64>();
        ids.push_back(vygo::vc::ObjectId{static_cast<u32>(packed & 0xFFFF'FFFFu),
                                         static_cast<u32>(packed >> 32)});
    }
    for (usize a = 0; a < ids.size(); ++a)
        for (usize b = a + 1; b < ids.size(); ++b)
            if (ids[a].Packed() == ids[b].Packed())
                return SerializeError::Fail("IDs duplicados no ficheiro: " +
                                            std::to_string(ids[a].Packed()));

    scene.Clear();
    scene.SetName(name);

    // criar todos os objetos primeiro (sem hierarquia) e mapear
    // id-do-ficheiro -> objeto novo (ids novos diferem dos do ficheiro)
    std::vector<VObject*> created;
    std::vector<u64> fileIds;
    u32 compCount = 0;
    for (const auto& o : j["objects"])
    {
        const std::string objName = o["name"].get<std::string>();
        const vygo::vc::ObjectId newId = scene.CreateObject(objName);
        VObject* obj = scene.Find(newId);
        if (obj == nullptr)
            return SerializeError::Fail("falha ao criar objeto " + objName);
        created.push_back(obj);
        fileIds.push_back(o["id"].get<u64>());
    }

    // componentes + relações (por índice — ordem preservada)
    auto findById = [&](u64 raw) -> VObject*
    {
        for (usize i = 0; i < fileIds.size(); ++i)
            if (fileIds[i] == raw) return created[i];
        return nullptr;
    };

    for (usize i = 0; i < j["objects"].size(); ++i)
    {
        const auto& o = j["objects"][i];
        VObject* obj = created[i];

        if (o.contains("components") && o["components"].is_array())
        {
            for (const auto& c : o["components"])
            {
                if (!c.contains("type")) continue;
                const std::string type = c["type"].get<std::string>();

                if (type == "VTransform")
                {
                    auto* t = obj->GetTransform();
                    if (c.contains("position") && c["position"].is_array()
                        && c["position"].size() == 3)
                        t->position = {c["position"][0].get<f32>(),
                                       c["position"][1].get<f32>(),
                                       c["position"][2].get<f32>()};
                    if (c.contains("rotationQuat") && c["rotationQuat"].is_array()
                        && c["rotationQuat"].size() == 4)
                        t->rotation = {c["rotationQuat"][0].get<f32>(),
                                       c["rotationQuat"][1].get<f32>(),
                                       c["rotationQuat"][2].get<f32>(),
                                       c["rotationQuat"][3].get<f32>()};
                    if (c.contains("scale") && c["scale"].is_array()
                        && c["scale"].size() == 3)
                        t->scale = {c["scale"][0].get<f32>(),
                                    c["scale"][1].get<f32>(),
                                    c["scale"][2].get<f32>()};
                    ++compCount;
                }
                else if (type == "VLight")
                {
                    auto* l = obj->AddComponent<vygo::vo::VLight>();
                    if (l != nullptr)
                    {
                        if (c.contains("lightType"))
                            l->type = c["lightType"].get<u8>();
                        if (c.contains("color") && c["color"].is_array()
                            && c["color"].size() == 3)
                            l->color = {c["color"][0].get<f32>(),
                                        c["color"][1].get<f32>(),
                                        c["color"][2].get<f32>()};
                        l->intensity = c.value("intensity", 1.0f);
                        l->range = c.value("range", 10.0f);
                        l->innerCutoffDeg = c.value("innerCutoff", 25.0f);
                        l->outerCutoffDeg = c.value("outerCutoff", 35.0f);
                        if (c.contains("direction") && c["direction"].is_array()
                            && c["direction"].size() == 3)
                            l->localDirection = {c["direction"][0].get<f32>(),
                                                 c["direction"][1].get<f32>(),
                                                 c["direction"][2].get<f32>()};
                        if (c.contains("enabled"))
                            l->enabled = c["enabled"].get<bool>();
                        ++compCount;
                    }
                }
                else if (type == "VMeshRenderer")
                {
                    auto* m = obj->AddComponent<vygo::vo::VMeshRenderer>();
                    if (m != nullptr)
                    {
                        if (c.contains("mesh") && c["mesh"].is_string())
                            m->meshName = c["mesh"].get<std::string>();
                        if (c.contains("material") && c["material"].is_string())
                            m->materialName = c["material"].get<std::string>();
                        if (c.contains("enabled"))
                            m->SetEnabled(c["enabled"].get<bool>());
                        ++compCount;
                    }
                }
                else if (type == "VCamera")
                {
                    auto* cam = obj->AddComponent<vygo::vo::VCamera>();
                    if (cam != nullptr)
                    {
                        if (c.contains("fov")) cam->fovYDegrees = c["fov"].get<f32>();
                        if (c.contains("near")) cam->nearPlane = c["near"].get<f32>();
                        if (c.contains("far")) cam->farPlane = c["far"].get<f32>();
                        ++compCount;
                    }
                }
                else if (type == "VBody")
                {
                    // FASE 4 (bloco 2): corpo físico (campos antigos em
                    // falta => defeitos da struct, cenas antigas sobem)
                    auto* b = obj->AddComponent<vygo::vo::VBody>();
                    if (b != nullptr)
                    {
                        if (c.contains("bodyType"))
                            b->type = c["bodyType"].get<u8>();
                        b->mass = c.value("mass", 1.0f);
                        b->friction = c.value("friction", 0.2f);
                        b->restitution = c.value("restitution", 0.0f);
                        b->gravityOn = c.value("gravityOn", true);
                        if (c.contains("enabled"))
                            b->SetEnabled(c["enabled"].get<bool>());
                        ++compCount;
                    }
                }
                else if (type == "VCollider")
                {
                    // FASE 4 (bloco 3): colisor (campos em falta =>
                    // defeitos; cenas antigas sobem)
                    auto* cl = obj->AddComponent<vygo::vo::VCollider>();
                    if (cl != nullptr)
                    {
                        if (c.contains("shape"))
                            cl->shape = c["shape"].get<u8>();
                        if (c.contains("size") && c["size"].is_array()
                            && c["size"].size() == 3)
                            cl->size = {c["size"][0].get<f32>(),
                                        c["size"][1].get<f32>(),
                                        c["size"][2].get<f32>()};
                        if (c.contains("offset") && c["offset"].is_array()
                            && c["offset"].size() == 3)
                            cl->offset = {c["offset"][0].get<f32>(),
                                          c["offset"][1].get<f32>(),
                                          c["offset"][2].get<f32>()};
                        if (c.contains("offsetEuler") &&
                            c["offsetEuler"].is_array()
                            && c["offsetEuler"].size() == 3)
                            cl->offsetEulerDeg = {
                                c["offsetEuler"][0].get<f32>(),
                                c["offsetEuler"][1].get<f32>(),
                                c["offsetEuler"][2].get<f32>()};
                        if (c.contains("trigger"))
                            cl->trigger = c["trigger"].get<bool>();
                        if (c.contains("mesh") && c["mesh"].is_string())
                            cl->meshName = c["mesh"].get<std::string>();
                        if (c.contains("enabled"))
                            cl->SetEnabled(c["enabled"].get<bool>());
                        ++compCount;
                    }
                }
                // tipos desconhecidos: ignorados com aviso implícito
                // (compatibilidade futura — ver PROJECT_FORMAT.md)
            }
        }

        // hierarquia (após todos criados — ids novos já existem)
        if (o.contains("parent") && !o["parent"].is_null())
        {
            VObject* parent = findById(o["parent"].get<u64>());
            if (parent == nullptr)
                return SerializeError::Fail("objeto '" + obj->Name() +
                                            "' referencia pai inexistente");
            const auto r = scene.SetParent(obj->Id(), parent->Id());
            if (r == vs::SceneResult::CycleDetected)
                return SerializeError::Fail("ciclo na hierarquia ao carregar");
        }
    }

    // câmara ativa
    if (j.contains("activeCamera") && !j["activeCamera"].is_null())
    {
        if (VObject* cam = findById(j["activeCamera"].get<u64>()))
            scene.SetActiveCamera(cam->Id());
    }

    if (stats)
    {
        stats->objectCount = static_cast<u32>(created.size());
        stats->componentCount = compCount;
    }
    return SerializeError::Fine();
}

} // namespace

// ------------------------------------------------------------------- API

SerializeError SceneSerializer::Save(const vs::SceneManager& scene,
                                     const std::string& path,
                                     SerializeStats* stats)
{
    // Nota: SaveInternal usa ForEach/FindComponent (API não const-correct
    // da cena) — cast seguro: gravação não modifica estado.
    vs::SceneManager& mutableScene = const_cast<vs::SceneManager&>(scene);
    json j;
    SerializeError e = SaveInternal(mutableScene, &j, stats);
    if (!e.ok) return e;

    const std::string content = j.dump(2); // indentado — legível
    if (!WriteFileAtomic(path, content))
        return SerializeError::Fail("falha ao escrever '" + path +
                                    "' (permissoes? disco cheio?)");
    return SerializeError::Fine();
}

SerializeError SceneSerializer::SaveRaw(const std::string& content,
                                        const std::string& path)
{
    // FASE5/P5: o autosave durante o play grava o snapshot pré-play
    // byte a byte (a MESMA string que o StopPlay repõe) — sem voltar a
    // serializar a cena viva, que está em estado SIMULADO.
    if (content.empty())
        return SerializeError::Fail("conteudo vazio — nada gravado em '" +
                                    path + "'");
    if (!WriteFileAtomic(path, content))
        return SerializeError::Fail("falha ao escrever '" + path +
                                    "' (permissoes? disco cheio?)");
    return SerializeError::Fine();
}

SerializeError SceneSerializer::Load(vs::SceneManager& scene,
                                     const std::string& path,
                                     SerializeStats* stats)
{
    std::string content;
    if (!ReadFile(path, &content))
        return SerializeError::Fail("impossivel abrir '" + path + "'");

    json j;
    try
    {
        j = json::parse(content);
    }
    catch (const json::parse_error& ex)
    {
        return SerializeError::Fail(std::string("JSON invalido: ") + ex.what(),
                                    static_cast<int>(ex.byte));
    }
    return LoadInternal(scene, j, stats);
}

SerializeError SceneSerializer::Validate(const std::string& path)
{
    vs::SceneManager probe("probe");
    return Load(probe, path);
}

SerializeError SceneSerializer::LoadFromString(vs::SceneManager& scene,
                                               const std::string& content)
{
    json j;
    try
    {
        j = json::parse(content);
    }
    catch (const json::parse_error& ex)
    {
        return SerializeError::Fail(std::string("JSON invalido: ") + ex.what(),
                                    static_cast<int>(ex.byte));
    }
    return LoadInternal(scene, j, nullptr);
}

SerializeError SceneSerializer::SaveToString(const vs::SceneManager& scene,
                                             std::string* out,
                                             SerializeStats* stats)
{
    vs::SceneManager& mutableScene = const_cast<vs::SceneManager&>(scene);
    json j;
    SerializeError e = SaveInternal(mutableScene, &j, stats);
    if (!e.ok) return e;
    *out = j.dump(2);
    return SerializeError::Fine();
}

} // namespace vygo::ved
