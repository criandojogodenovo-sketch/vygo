// VYGO Engine — VEditor/ProjectManager.hpp
// Gestão de projetos VYGO: estrutura de diretórios, project.vygo (JSON),
// cenas (.vscene), identificação de recursos.

#pragma once

#include "VCore/Fundamental.hpp"

#include <string>
#include <vector>

namespace vygo::vs { class SceneManager; }

namespace vygo::ved
{

/// Versão do formato project.vygo.
inline constexpr u32 kProjectFormatVersion = 1;

/// Erro de projeto (com mensagem humana).
struct ProjectError
{
    bool ok = true;
    std::string message;
    [[nodiscard]] operator bool() const { return ok; }
    [[nodiscard]] static ProjectError Fine() { return {}; }
    [[nodiscard]] static ProjectError Fail(std::string m)
    {
        return {false, std::move(m)};
    }
};

/// Uma cena do projeto (entrada do manifesto).
struct SceneEntry
{
    std::string name;       // "Main"
    std::string relativePath; // "Scenes/Main.vscene"
};

/// Estado de um projeto aberto.
struct ProjectDesc
{
    std::string name;
    std::string rootDir;      // absoluto ou relativo ao CWD (nunca hardcoded)
    u32 version = kProjectFormatVersion;
    std::vector<SceneEntry> scenes;
    std::string activeScene;  // nome da cena ativa
};

/// Operações de projeto.
class ProjectManager
{
public:
    /// Cria um projeto novo em rootDir (diretório criado se não existir):
    /// project.vygo + Scenes/ + Scripts/ + Assets/{Models,Textures,Materials}
    /// + Settings/ + cena inicial Main.vscene.
    [[nodiscard]] static ProjectError Create(const std::string& rootDir,
                                             const std::string& name,
                                             ProjectDesc* outDesc = nullptr);

    /// Abre projeto existente (lê e valida project.vygo).
    [[nodiscard]] static ProjectError Open(const std::string& rootDir,
                                           ProjectDesc* outDesc);

    /// Grava o manifesto (cenas registadas, cena ativa).
    [[nodiscard]] static ProjectError Save(const ProjectDesc& desc);

    /// Registra uma cena no projeto (e grava o manifesto).
    [[nodiscard]] static ProjectError RegisterScene(ProjectDesc& desc,
                                                    const std::string& name,
                                                    const std::string& relPath);

    /// Caminho absoluto de um recurso relativo ao projeto.
    [[nodiscard]] static std::string ResolvePath(const ProjectDesc& desc,
                                                 const std::string& relPath);

    /// Lista de diretórios padrão criados num projeto novo.
    [[nodiscard]] static const std::vector<std::string>& StandardDirs();

    /// Valida estrutura mínima (project.vygo presente e legível).
    [[nodiscard]] static ProjectError Validate(const std::string& rootDir);
};

} // namespace vygo::ved
