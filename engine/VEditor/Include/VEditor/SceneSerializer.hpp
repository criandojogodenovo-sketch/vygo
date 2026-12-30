// VYGO Engine — VEditor/SceneSerializer.hpp
// Serialização de cenas .vscene: JSON legível, versionado, com validação
// e mensagens de erro úteis. Escrita atómica (tmp + rename).

#pragma once

#include "VCore/Fundamental.hpp"

#include <string>
#include <vector>

namespace vygo::vs { class SceneManager; }

namespace vygo::ved
{

/// Versão do formato .vscene suportada por esta build.
inline constexpr u32 kVSceneFormatVersion = 1;

/// Erros de serialização com detalhe para o utilizador.
struct SerializeError
{
    bool ok = true;
    std::string message; // mensagem humana (pt)
    int  line = -1;      // linha do problema (quando conhecido)

    [[nodiscard]] operator bool() const { return ok; } // if (err) / if (!err)

    [[nodiscard]] static SerializeError Fine() { return {}; }
    [[nodiscard]] static SerializeError Fail(std::string msg, int line = -1)
    {
        return {false, std::move(msg), line};
    }
};

/// Estatísticas de uma operação de gravação/leitura.
struct SerializeStats
{
    u32 objectCount = 0;
    u32 componentCount = 0;
};

/// API do serializador de cenas.
class SceneSerializer
{
public:
    /// Grava a cena em path (formato .vscene JSON). Escrita atómica:
    /// escreve path.tmp e renomeia por cima (POSIX rename é atómico).
    [[nodiscard]] static SerializeError Save(const vs::SceneManager& scene,
                                             const std::string& path,
                                             SerializeStats* stats = nullptr);

    /// FASE5/P5: grava conteúdo .vscene JÁ SERIALIZADO (ex.: o snapshot
    /// pré-play do PlayMode) em path, com a MESMA escrita atómica de
    /// Save. Não lê nem mexe na cena — o conteúdo é do caller. Recusa
    /// conteúdo vazio (nunca regravar uma cena com "" acidental).
    [[nodiscard]] static SerializeError SaveRaw(const std::string& content,
                                                 const std::string& path);

    /// Carrega uma cena de path para DENTRO de scene (substitui conteúdo).
    /// Valida versão, estrutura, IDs e referências pai/filho.
    [[nodiscard]] static SerializeError Load(vs::SceneManager& scene,
                                             const std::string& path,
                                             SerializeStats* stats = nullptr);

    /// Valida um ficheiro sem carregar (pré-validação de projetos).
    [[nodiscard]] static SerializeError Validate(const std::string& path);

    /// Converte conteúdo textual em cena (testes; mesma validação de Load).
    [[nodiscard]] static SerializeError LoadFromString(vs::SceneManager& scene,
                                                       const std::string& content);

    /// Serializa para string (testes/preview).
    [[nodiscard]] static SerializeError SaveToString(const vs::SceneManager& scene,
                                                     std::string* out,
                                                     SerializeStats* stats = nullptr);
};

} // namespace vygo::ved
