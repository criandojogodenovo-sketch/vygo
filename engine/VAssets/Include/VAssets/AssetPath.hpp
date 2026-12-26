// VYGO Engine — VAssets/AssetPath.hpp
// Resolução de caminhos relativa ao projeto (nunca absolutos da máquina
// de desenvolvimento). Convenções multiplataforma ('/').

#pragma once

#include "VCore/Fundamental.hpp"

#include <string>
#include <string_view>

namespace vygo::va
{

/// Operações de caminhos para assets dentro do projeto.
/// Toda a API aceita/devolve caminhos com '/' e relativos à raiz.
namespace AssetPath
{

/// Normaliza separadores ('\'=>'/'), remove './' e duplicações.
/// P2: caminhos ABSOLUTOS são preservados (POSIX '/x', Windows 'C:/x'
/// e UNC '//srv/x') — a '/' inicial deixou de ser removida.
[[nodiscard]] std::string Normalize(std::string_view path);

/// True se o caminho é absolto (POSIX '/', Windows 'X:/' ou UNC '//').
[[nodiscard]] bool IsAbsolute(std::string_view path);

/// Junção com separador correto; normaliza o resultado. P2: se b for
/// absoluto, devolve b normalizado (sem prefixar a raiz).
[[nodiscard]] std::string Join(std::string_view a, std::string_view b);

/// Diretório pai ("a/b/c.v3d" => "a/b"; sem barra => ".").
[[nodiscard]] std::string Parent(std::string_view path);

/// Nome do ficheiro sem diretório ("a/b/c.v3d" => "c.v3d").
[[nodiscard]] std::string FileName(std::string_view path);

/// Nome sem extensão ("c.v3d" => "c").
[[nodiscard]] std::string Stem(std::string_view path);

/// Extensão minúscula com ponto ("c.V3D" => ".v3d"; sem ext => "").
[[nodiscard]] std::string Extension(std::string_view path);

/// Substitui/adiciona extensão.
[[nodiscard]] std::string WithExtension(std::string_view path,
                                        std::string_view ext);

/// true se path estiver dentro de dir (ambos normalizados).
[[nodiscard]] bool IsUnder(std::string_view path, std::string_view dir);

} // namespace AssetPath

} // namespace vygo::va
