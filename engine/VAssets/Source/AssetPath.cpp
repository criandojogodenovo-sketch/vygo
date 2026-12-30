// VYGO Engine — VAssets/Source/AssetPath.cpp

#include "VAssets/AssetPath.hpp"

#include <algorithm>

namespace vygo::va
{

namespace
{

bool Starts(std::string_view s, std::string_view p)
{
    return s.size() >= p.size() && s.substr(0, p.size()) == p;
}

} // namespace

bool AssetPath::IsAbsolute(std::string_view path)
{
    // P2: POSIX '/' inicial, Windows "X:/" e UNC "//srv". O Android usa
    // POSIX (raiz da app "/data/user/0/<pkg>/files"). Aceita-se '\\' na
    // frente (input Windows em qualquer plataforma).
    const auto sep = [](char c) { return c == '/' || c == '\\'; };
    if (!path.empty() && sep(path.front())) return true; // POSIX/UNC
    if (path.size() >= 3 && path[1] == ':' && sep(path[2]) &&
        ((path[0] >= 'A' && path[0] <= 'Z') ||
         (path[0] >= 'a' && path[0] <= 'z')))
        return true; // "C:/x"
    return false;
}

std::string AssetPath::Normalize(std::string_view path)
{
    std::string out;
    out.reserve(path.size());
    // P2: detetar prefixo ABSOLUTO antes de colapsar barras — a lógica
    // antiga partia de lastSlash=true e ENGOLIA a '/' inicial
    // ("/data/user/0/..." virava "data/user/0/...").
    //   POSIX:  '/' (ou '\\') no início;
    //   Windows: "C:/" (drive) e "//server/share" (UNC, duplo inicial);
    //   Android: POSIX + a raiz da app é absoluta POSIX.
    const auto sep = [](char c) { return c == '/' || c == '\\'; };
    // POSIX: qualquer separador inicial (as duplicadas colapsam no loop
    // abaixo: "//home" -> "/home"). UNC do Windows: PAR de '\\' iniciais
    // ("\\\\srv\\share") — preserva-se "//" (barras '/' duplicadas são
    // colapsadas como POSIX; UNC escreve-se com '\\').
    const bool posixAbs = !path.empty() && sep(path.front());
    usize begin = 0;
    bool uncAbs = path.size() >= 2 && path[0] == '\\' && path[1] == '\\';
    if (path.size() >= 3 && path[1] == ':' && sep(path[2]) && // "C:/x"
        ((path[0] >= 'A' && path[0] <= 'Z') ||
         (path[0] >= 'a' && path[0] <= 'z')))
    {
        begin = 3; // mantém "X:" + separador único
    }
    else if (uncAbs)
    {
        begin = 2;
    }

    if (posixAbs || uncAbs)
    {
        out += '/'; // raiz preservada (UNC: "//" -> "//")
        if (uncAbs) out += '/';
    }
    else if (begin == 3)
    {
        out += path[0];
        out += ':';
        out += '/';
    }

    // separadores '\'→'/' e colapsa '//'/'./'
    bool lastSlash = true; // a raiz já foi emitida: consumir a 1.ª '/'
    for (usize i = begin; i < path.size(); ++i)
    {
        char ch = path[i];
        if (ch == '\\') ch = '/';
        if (ch == '/')
        {
            if (lastSlash) continue;
            out += '/';
            lastSlash = true;
            continue;
        }
        if (ch == '.' && lastSlash && out.empty())
        {
            continue; // "./x" -> "x" (só no início de caminho RELATIVO)
        }
        out += ch;
        lastSlash = false;
    }
    // NOTA: o '.' acima só é consumido como prefixo "./" quando out está
    // vazio; para simplificar, remover "./" em qualquer posição:
    std::string res;
    res.reserve(out.size());
    for (usize i = 0; i < out.size(); ++i)
    {
        if (out[i] == '.' && i + 1 < out.size() && out[i + 1] == '/' &&
            (i == 0 || out[i - 1] == '/'))
        {
            ++i; // salta "./"
            continue;
        }
        res += out[i];
    }
    // barra final removida (exceto raiz "/")
    while (res.size() > 1 && res.back() == '/') res.pop_back();
    return res;
}

std::string AssetPath::Join(std::string_view a, std::string_view b)
{
    if (a.empty()) return Normalize(b);
    if (b.empty()) return Normalize(a);
    // P2: b ABSOLUTO ganha a junção (não se prefixa a raiz do projecto a
    // um caminho que já é absoluto — era o "procurar na raiz errada" ao
    // importar depois de trocar de projecto).
    if (IsAbsolute(b)) return Normalize(b);
    std::string j{a};
    if (j.back() != '/' && j.back() != '\\') j += '/';
    j.append(b);
    return Normalize(j);
}

std::string AssetPath::Parent(std::string_view path)
{
    const std::string n = Normalize(path);
    const usize pos = n.rfind('/');
    if (pos == std::string::npos) return ".";
    if (pos == 0) return "/";
    return n.substr(0, pos);
}

std::string AssetPath::FileName(std::string_view path)
{
    const std::string n = Normalize(path);
    const usize pos = n.rfind('/');
    return (pos == std::string::npos) ? n : n.substr(pos + 1);
}

std::string AssetPath::Stem(std::string_view path)
{
    std::string f = FileName(path);
    const usize pos = f.rfind('.');
    return (pos == std::string::npos) ? f : f.substr(0, pos);
}

std::string AssetPath::Extension(std::string_view path)
{
    const std::string f = FileName(path);
    const usize pos = f.rfind('.');
    if (pos == std::string::npos) return "";
    std::string ext = f.substr(pos);
    for (char& c : ext) c = static_cast<char>(std::tolower(c));
    return ext;
}

std::string AssetPath::WithExtension(std::string_view path,
                                     std::string_view ext)
{
    std::string p{path};
    const std::string e{ext};
    if (!p.empty() && p.back() == '/') return p; // diretório
    usize cut = p.size();
    const usize slash = p.rfind('/');
    const usize dot = p.rfind('.');
    if (dot != std::string::npos &&
        (slash == std::string::npos || dot > slash))
    {
        cut = dot;
    }
    p.resize(cut);
    if (!e.empty() && e.front() != '.') p += '.';
    p += e;
    return Normalize(p);
}

bool AssetPath::IsUnder(std::string_view path, std::string_view dir)
{
    const std::string p = Normalize(path);
    const std::string d = Normalize(dir);
    if (d == "." || d.empty()) return true;
    return Starts(p, d) && (p.size() == d.size() ||
                            p[d.size()] == '/');
}

} // namespace vygo::va
