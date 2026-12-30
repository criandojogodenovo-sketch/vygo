// VYGO Engine — VAssets/AssetManager.hpp
// Gestão do ciclo de vida de assets do projeto: import (GLTF/GLB→V3D),
// load (V3D→RAM), cache por caminho relativo, reimport se o fonte muda,
// libertação. Handles estáveis (AssetHandle) — nunca ponteiros crus.

#pragma once

#include "VAssets/MeshData.hpp"
#include "VCore/Fundamental.hpp"
#include "VCore/Macros.hpp"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace vygo::vd { class DiagnosticsHub; }

namespace vygo::va
{

/// Handle estável para um asset em cache (índice + geração; como ObjectId).
struct AssetHandle
{
    u32 index = 0;
    u32 generation = 0;

    [[nodiscard]] constexpr bool IsValid() const { return generation != 0; }
    constexpr auto operator<=>(const AssetHandle&) const = default;
};
inline constexpr AssetHandle kInvalidAsset{0, 0};

/// Estado de um asset no cache.
enum class AssetState : u8
{
    Loading,    // reservado, dados não disponíveis (futuro assíncrono)
    Ready,      // dados em RAM
    Failed      // import/load falhou (erro reportado)
};

/// Tipo de asset (extensível).
enum class AssetKind : u8 { Model, Texture, Material, Audio, Count };

/// Informação de um asset DO PROJECTO (varrimento de Assets/ + cache) —
/// alimenta as UIs (Android/ImGui) e o teste de reabertura (bloco 6).
struct AssetInfo
{
    AssetKind   kind = AssetKind::Model;
    std::string path;    // relativo à raiz ("Assets/Textures/x.png")
    std::string meta;    // "512x512" | "44100 Hz · 2ch · 3.2 s" | ""
    bool        cached = false; // presente no cache RAM desta sessão
};

/// Entrada do cache.
struct AssetEntry
{
    AssetKind kind = AssetKind::Model;
    AssetState state = AssetState::Failed;
    std::string path;          // relativo ao projeto ("Assets/...")
    std::string sourcePath;    // ficheiro fonte que gerou ("Assets/Imported/x.glb")
    std::string v3dPath;       // .v3d persistente ("" se load direto)
    u64 sourceMtime = 0;       // mtime do fonte no import (reimport)
    std::shared_ptr<ImportedModel> model;  // kind==Model
    std::string error;         // state==Failed
    std::string meta;           // bloco 3: dimensões (Texture) / duração (Audio)
    u32 useCount = 0;           // referências de VObjects (libertação)
};

/// Resultado de operações (mensagem humana em pt).
struct AssetResult
{
    bool ok = true;
    std::string message;
    AssetHandle handle{kInvalidAsset};
    [[nodiscard]] static AssetResult Fine(AssetHandle h = kInvalidAsset)
    {
        return {true, "", h};
    }
    [[nodiscard]] static AssetResult Fail(std::string m)
    {
        return {false, std::move(m), kInvalidAsset};
    }
};

/// Gestor de assets do projeto.
class AssetManager
{
public:
    AssetManager() = default;
    ~AssetManager();

    VYGO_NON_COPYABLE(AssetManager);

    /// Liga o gestor a um diretório de projeto (ex.: "MeuJogo").
    /// Todas as operações passam a ser relativas a essa raiz.
    void BindProject(const std::string& projectRoot, vd::DiagnosticsHub* diag);

    // ---------------------------------------------------------- import

    /// Importa um GLTF/GLB (sourcePath relativo ao projeto):
    /// 1. extrai imagens incorporadas (embedded) para Assets/Textures/
    ///    (dedupe por hash do conteúdo; nomes estáveis <stem>_<n>.png);
    /// 2. converte para V3D persistente em Assets/Models/Imported/
    ///    (<stem>.v3d + .v3db, escrita atómica por ficheiro);
    /// 3. carrega o V3D gravado (fonte da verdade em disco).
    /// Reimport se o mtime do fonte mudou. Serve do cache se intacto.
    [[nodiscard]] AssetResult ImportModel(const std::string& sourcePath);

    // ------------------------------------------------------------ load

    /// Carrega um .v3d do projeto diretamente (sem fonte GLTF).
    /// Valida magic/versão/contagens/tamanho; recuperação segura se
    /// ficheiros incompletos (rejeita com erro específico).
    [[nodiscard]] AssetResult LoadModel(const std::string& v3dPath);

    /// Texturas extraídas na última importação (caminho relativo→arquivo
    /// em disco). Preenchido por ImportModel; o editor usa para mostrar.
    [[nodiscard]] const std::vector<std::string>& ExtractedTextures() const
    {
        return m_extractedTextures;
    }

    /// Extrai imagens incorporadas de um GLTF/GLB para dir (relativo).
    /// Devolve as entradas extraídas (dedupe incluído). Púbico para
    /// testes.
    [[nodiscard]] std::vector<std::string> ExtractEmbeddedImages(
        const std::string& sourcePath, const std::string& targetDir);

    // ------------------------------------------------ bloco 3: imagem/áudio

    /// Importa uma IMAGEM (PNG/JPG/JPEG) ou ÁUDIO (OGG/WAV) para os
    /// assets do projecto: valida que descodifica, copia para
    /// Assets/Textures ou Assets/Audio quando o fonte está fora, e
    /// regista com metadata (dimensões / canais·taxa·duração). Camada
    /// PARTILHADA: Android (SAF) e desktop usam a mesma via.
    [[nodiscard]] AssetResult ImportAsset(const std::string& sourcePath);

    /// Assets do PROJECTO em disco (varrimento recursivo de Assets/):
    /// modelos (.glb/.gltf/.v3d), imagens (.png/.jpg/.jpeg), áudio
    /// (.ogg/.wav) — cache + o que estiver no disco (sobrevive a
    /// reabrir o projecto). Ordem estável: Model, Texture, Audio.
    [[nodiscard]] std::vector<AssetInfo> ProjectAssets() const;

    /// Metadata de imagem (PNG/JPG) sem descodificar por inteiro
    /// (stbi_info). Devolve false + motivo quando ilegível.
    [[nodiscard]] static bool ImageInfo(const u8* data, usize size,
                                         u32* w, u32* h,
                                         std::string* outError);

    /// Metadata de áudio (WAV PCM/float ou OGG Vorbis): taxa, canais e
    /// duração em segundos (WAV: chunks fmt/data; OGG: granulepos da
    /// última página / taxa do cabeçalho vorbis). PARSER puro — não
    /// descodifica PCM (a descodificação vive no AudioPreview).
    [[nodiscard]] static bool AudioInfo(const u8* data, usize size,
                                        u32* rate, u32* channels,
                                        f64* seconds, std::string* outError);

    // ------------------------------------------------------------ query

    /// Resolve handle → modelo (nullptr se inválido/ainda a carregar).
    [[nodiscard]] std::shared_ptr<ImportedModel> Get(AssetHandle h) const;

    /// Procura handle por caminho relativo (kInvalidAsset se ausente).
    [[nodiscard]] AssetHandle Find(const std::string& path) const;

    /// Caminho .v3d persistente de um asset importado ("" se load direto).
    [[nodiscard]] std::string V3dPathFor(const std::string& assetPath) const;

    /// Entradas do cache (browser do editor, relatórios).
    [[nodiscard]] const std::vector<AssetEntry>& Entries() const
    {
        return m_entries;
    }

    // --------------------------------------------------------- release

    /// Remove do cache os assets prontos com useCount==0 (libertação
    /// explícita; o gestor é o dono). Devolve quantos libertou.
    /// Nunca liberta Loading/Failed (registo de erro mantém).
    u32 ReleaseUnused();

    /// Força libertação total (shutdown).
    void ReleaseAll();

    /// Total de RAM aproximado em uso pelos modelos (bytes; diagnóstico).
    [[nodiscard]] usize ApproxMemoryBytes() const;

    /// Raiz do projeto ligado ("" se nenhum).
    [[nodiscard]] const std::string& ProjectRoot() const { return m_root; }

    /// Caminho absoluto resolvido de um caminho relativo ao projeto.
    [[nodiscard]] std::string Resolve(const std::string& relPath) const;

    // ----------------------------------------------------- import direto

    /// Importa em memória (sem escrever .v3d) — usado por testes e
    /// pelo importador de texturas do editor.
    [[nodiscard]] static std::shared_ptr<ImportedModel> ImportModelFromBuffer(
        const char* data, usize size, const std::string& debugName,
        std::string* outError);

    /// Descodifica uma textura para RGBA8 (stb_image). Falha → nullptr.
    [[nodiscard]] static std::vector<u8> DecodeTexture(const u8* data,
                                                       usize size,
                                                       u32* w, u32* h,
                                                       std::string* outError);

private:
    std::string m_root;             // raiz do projeto
    vd::DiagnosticsHub* m_diag = nullptr;

    std::vector<AssetEntry> m_entries;
    std::unordered_map<std::string, u32> m_byPath; // path -> index+1
    std::vector<std::string> m_extractedTextures; // última importação
    /// mapa uri embedded → ficheiro extraído (dedupe entre importações)
    std::unordered_map<std::string, std::string> m_embeddedMap;

    u32 AllocEntry(const std::string& path);
    [[nodiscard]] bool NeedsReimport(const AssetEntry& e) const;
    /// reescreve TextureRefs embedded:// do modelo para ficheiros extraídos
    void RemapEmbeddedRefs(ImportedModel& model,
                           const std::string& assetDir) const;
};

} // namespace vygo::va
