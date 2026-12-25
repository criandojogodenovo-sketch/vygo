// VYGO Engine — VEditor/Source/ProjectManager.cpp

#include "VEditor/ProjectManager.hpp"
#include "VEditor/SceneSerializer.hpp"

#include <nlohmann/json.hpp>

#include <cstdio>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <sys/types.h>

#if defined(_WIN32)
#include <direct.h> // _mkdir
#include <filesystem>
#define VYGO_MKDIR(p) ::_mkdir(p)
#else
#define VYGO_MKDIR(p) ::mkdir(p, 0755)
#endif

namespace vygo::ved
{

using nlohmann::json;

namespace
{

const char* kManifestName = "project.vygo";

bool DirExists(const std::string& p)
{
    struct stat st{};
    if (::stat(p.c_str(), &st) != 0) return false;
#if defined(_WIN32)
    return (st.st_mode & _S_IFDIR) != 0;
#else
    return S_ISDIR(st.st_mode);
#endif
}

/// B4: um FICHEIRO existe (não directório — o DirExists acima via S_ISDIR
/// dizia sempre "não" para o project.vygo e a recusa de repetidos não
/// disparava).
bool FileExists(const std::string& p)
{
    struct stat st{};
    if (::stat(p.c_str(), &st) != 0) return false;
#if defined(_WIN32)
    return (st.st_mode & _S_IFREG) != 0;
#else
    return S_ISREG(st.st_mode);
#endif
}

bool MakeDir(const std::string& p)
{
    return VYGO_MKDIR(p.c_str()) == 0 || DirExists(p);
}

bool MakeDirs(const std::string& p) // cria caminho completo
{
    std::string cur;
    for (usize i = 0; i < p.size(); ++i)
    {
        if (p[i] == '/' && !cur.empty())
        {
            if (!MakeDir(cur)) return false;
        }
        cur += p[i];
    }
    return p.empty() || MakeDir(p);
}

bool WriteFile(const std::string& path, const std::string& content)
{
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f.is_open()) return false;
        f.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!f.good()) { f.close(); std::remove(tmp.c_str()); return false; }
    }
    // ETAPA 4 (MSVC CI): rename com substituição (ver SceneSerializer)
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

ProjectError WriteManifest(const ProjectDesc& d)
{
    json j;
    j["vygo_project"] = true;
    j["version"] = kProjectFormatVersion;
    j["name"] = d.name;
    j["activeScene"] = d.activeScene;
    json scenes = json::array();
    for (const auto& s : d.scenes)
        scenes.push_back({{"name", s.name}, {"path", s.relativePath}});
    j["scenes"] = scenes;

    const std::string path = d.rootDir + "/" + kManifestName;
    if (!WriteFile(path, j.dump(2)))
        return ProjectError::Fail("falha ao escrever " + path);
    return ProjectError::Fine();
}

} // namespace

const std::vector<std::string>& ProjectManager::StandardDirs()
{
    static const std::vector<std::string> dirs = {
        "Scenes", "Scripts", "Assets", "Assets/Models",
        "Assets/Textures", "Assets/Materials", "Settings"
    };
    return dirs;
}

ProjectError ProjectManager::Create(const std::string& rootDir,
                                    const std::string& name,
                                    ProjectDesc* outDesc)
{
    if (name.empty()) return ProjectError::Fail("nome de projeto vazio");
    if (rootDir.empty()) return ProjectError::Fail("diretorio raiz vazio");

    // B4: recusar nomes/pastas repetidos — criar por cima de um projecto
    // existente destruía o manifesto/cena silenciosamente. (A app Android
    // valida ANTES pelo nome em todas as raízes; o núcleo é autoritativo.)
    if (FileExists(rootDir + "/" + kManifestName))
        return ProjectError::Fail("ja existe um projeto em '" + rootDir +
                                  "' (nome repetido)");

    if (!MakeDirs(rootDir))
        return ProjectError::Fail("impossivel criar diretorio '" + rootDir + "'");

    for (const auto& d : StandardDirs())
        if (!MakeDirs(rootDir + "/" + d))
            return ProjectError::Fail("impossivel criar '" + rootDir + "/" + d + "'");

    ProjectDesc desc;
    desc.name = name;
    desc.rootDir = rootDir;
    desc.activeScene = "Main";
    desc.scenes.push_back({"Main", "Scenes/Main.vscene"});

    // cena inicial vazia (válido .vscene)
    {
        json scene;
        scene["vygo_scene"] = true;
        scene["version"] = kVSceneFormatVersion;
        scene["name"] = "Main";
        scene["objects"] = json::array();
        scene["activeCamera"] = nullptr;
        const std::string scenePath = rootDir + "/Scenes/Main.vscene";
        if (!WriteFile(scenePath, scene.dump(2)))
            return ProjectError::Fail("falha ao escrever cena inicial");
    }

    ProjectError e = WriteManifest(desc);
    if (!e.ok) return e;

    if (outDesc) *outDesc = desc;
    return ProjectError::Fine();
}

ProjectError ProjectManager::Open(const std::string& rootDir,
                                  ProjectDesc* outDesc)
{
    if (!DirExists(rootDir))
        return ProjectError::Fail("diretorio inexistente: " + rootDir);

    std::string content;
    if (!ReadFile(rootDir + "/" + kManifestName, &content))
        return ProjectError::Fail("sem " + std::string(kManifestName) +
                                  " em " + rootDir + " (e um projeto VYGO?)");

    json j;
    try
    {
        j = json::parse(content);
    }
    catch (const json::parse_error& ex)
    {
        return ProjectError::Fail(std::string("project.vygo corrompido: ") +
                                  ex.what());
    }

    if (!j.contains("vygo_project") || !j["vygo_project"].get<bool>())
        return ProjectError::Fail("project.vygo sem marcador vygo_project");

    const u32 version = j.value("version", 0u);
    if (version > kProjectFormatVersion)
        return ProjectError::Fail("versao " + std::to_string(version) +
                                  " nao suportada");

    ProjectDesc d;
    d.rootDir = rootDir;
    d.version = version;
    d.name = j.value("name", "Projeto");
    d.activeScene = j.value("activeScene", "");

    if (j.contains("scenes") && j["scenes"].is_array())
        for (const auto& s : j["scenes"])
            d.scenes.push_back({s.value("name", ""),
                                s.value("path", "")});

    // validar cenas registadas existirem
    for (const auto& s : d.scenes)
    {
        const std::string p = rootDir + "/" + s.relativePath;
        std::string tmp;
        if (!ReadFile(p, &tmp))
            return ProjectError::Fail("cena registada mas ausente: " +
                                      s.relativePath);
    }

    if (outDesc) *outDesc = d;
    return ProjectError::Fine();
}

ProjectError ProjectManager::Save(const ProjectDesc& desc)
{
    return WriteManifest(desc);
}

ProjectError ProjectManager::RegisterScene(ProjectDesc& desc,
                                           const std::string& name,
                                           const std::string& relPath)
{
    for (const auto& s : desc.scenes)
        if (s.name == name)
            return ProjectError::Fail("ja existe uma cena chamada '" + name + "'");
    desc.scenes.push_back({name, relPath});
    return WriteManifest(desc);
}

std::string ProjectManager::ResolvePath(const ProjectDesc& desc,
                                        const std::string& relPath)
{
    return desc.rootDir + "/" + relPath;
}

ProjectError ProjectManager::Validate(const std::string& rootDir)
{
    ProjectDesc d;
    return Open(rootDir, &d);
}

} // namespace vygo::ved
