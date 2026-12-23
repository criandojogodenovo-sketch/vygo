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

std::string AssetPath::Normalize(std::string_view path)
{
    std::string out;
    out.reserve(path.size());
    // separadores '\'→'/' e colapsa '//'/'./'
    bool lastSlash = true; // remove slashes iniciais duplicados
    for (char ch : path)
    {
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
            continue; // "./x" -> "x" (só no início do segmento com out vazio)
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
        if (out[i] == '.' && out[i + 1] == '/' &&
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
