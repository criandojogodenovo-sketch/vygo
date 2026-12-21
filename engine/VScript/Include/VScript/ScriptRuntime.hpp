// VYGO Engine — VScript/ScriptRuntime.hpp
// Runtime de scripting Lua 5.4 da VYGO.
// API própria (namespace VYGO.* com módulos VScene/VObjects/VDiagnostics),
// ciclo de vida completo e tratamento de erros robusto.
// Integração via Lua C API direta (ver ADR-0003).

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Macros.hpp"
#include "VDiagnostics/Diagnostics.hpp"

#include <string>
#include <vector>

struct lua_State;

namespace vygo::vs { class SceneManager; } // forward (definido em VScene/Scene.hpp)
namespace vygo::vp { class IPlatform; }

namespace vygo::vscript
{

namespace vs = ::vygo::vs; // alias de conveniência interna

/// Ciclo de vida de um script VYGO:
///   VYGO_Start()   -> chamado uma vez quando o script arranca
///   VYGO_Update(dt)-> chamado por frame
///   VYGO_OnDestroy()-> chamado quando o objeto/script é removido
/// (funções opcionais; scripts podem definir apenas as que precisam)

/// Resultado de operações de script.
enum class ScriptResult : u8
{
    Ok,
    FileNotFound,
    SyntaxError,     // erro de compilação do chunk
    RuntimeError,    // erro durante execução
    NotInitialized,  // runtime não inicializado
    InvalidState
};

/// Estado de um script carregado.
enum class ScriptState : u8
{
    Unloaded = 0,
    Loaded,      // chunk compilado com sucesso
    Started,     // VYGO_Start executado
    Errored      // última execução falhou (não volta a ser chamado até reset)
};

/// Um script associado a um objeto (ou à cena, quando objectId é inválido).
struct ScriptInstance
{
    vc::ObjectId objectId{vc::kInvalidObjectId}; // dono (ou cena)
    std::string  sourcePath;    // para diagnóstico
    ScriptState  state = ScriptState::Unloaded;
    int          refRegistry = -1; // ref da tabela de ambiente (LUA_REGISTRYINDEX)
    u64          errorCount = 0;   // erros acumulados (circuit breaker)
};

/// Configuração do runtime.
struct ScriptRuntimeDesc
{
    usize maxScripts = 256;
    u64   maxErrorsBeforeDisable = 3; // circuit breaker por script
    /// Limite de instruções Lua por callback (0 = sem limite).
    /// Exceder aborta o callback e desativa o script (5A.5).
    u32   maxInstructionsPerCall = 40'000'000;
    /// Tamanho máximo aceitável do código-fonte (bytes).
    usize maxSourceBytes = 4 * 1024 * 1024;
};

/// Estatísticas do runtime (diagnóstico).
struct ScriptStats
{
    usize loadedScripts = 0;
    usize activeScripts = 0;   // Started e sem erro
    usize disabledScripts = 0; // circuit breaker aberto
    u64   totalErrors = 0;
    u64   totalCalls = 0;
};

/// Runtime Lua da VYGO. Um lua_State por runtime (game thread).
class ScriptRuntime
{
public:
    ScriptRuntime() = default;
    ~ScriptRuntime() { Shutdown(); }

    VYGO_NON_COPYABLE(ScriptRuntime);
    VYGO_MOVABLE(ScriptRuntime);

    /// Inicializa o lua_State e instala a API VYGO.
    bool Initialize(const ScriptRuntimeDesc& desc = {});

    /// Encerra o runtime (destrói scripts e lua_State).
    void Shutdown();

    [[nodiscard]] bool IsInitialized() const { return m_lua != nullptr; }

    /// Compila e carrega um script a partir de ficheiro.
    /// Devolve índice >= 0 do ScriptInstance, ou -1 com erro em outError.
    int LoadScript(const std::string& path, vc::ObjectId owner,
                   std::string* outError = nullptr);

    /// Compila e carrega a partir de string (testes / editor).
    int LoadScriptFromSource(const std::string& source, const std::string& name,
                             vc::ObjectId owner, std::string* outError = nullptr);

    /// Executa VYGO_Start() em todos os scripts Loaded.
    void StartAll();

    /// Executa VYGO_Update(dt) em todos os scripts Started.
    void UpdateAll(f32 deltaSeconds);

    /// Executa VYGO_OnDestroy() e remove o script.
    bool UnloadScript(int scriptIndex);

    /// Reinicia um script com erro (circuit breaker fechado de novo).
    bool ResetScript(int scriptIndex);

    /// Executa VYGO_OnCollision(otherName) nos scripts de um objeto (eventos futuros).
    void NotifyCollision(vc::ObjectId /*owner*/, const std::string& /*otherName*/)
    {
        // física chega no marco de física; interface já reservada
    }

    /// Acesso ao estado (testes).
    [[nodiscard]] const ScriptStats& Stats() const { return m_stats; }
    [[nodiscard]] usize ScriptCount() const { return m_scripts.size(); }
    [[nodiscard]] const ScriptInstance* ScriptAt(usize i) const
    {
        return (i < m_scripts.size()) ? &m_scripts[i] : nullptr;
    }

    /// Executa uma string arbitrária no contexto global (ferramentas/editor).
    /// Devolve falso em erro de sintaxe/execução.
    bool ExecuteString(const std::string& source, std::string* outError = nullptr);

    // ligações internas (usadas pelas funções da API C)
    [[nodiscard]] lua_State* LuaState() { return m_lua; }

    /// Regista o gestor de cena usado pela API VScene/VObjects.
    void BindScene(vs::SceneManager* scene) { m_scene = scene; }
    [[nodiscard]] vs::SceneManager* BoundScene() const { return m_scene; }

    /// Liga a plataforma para VYGO.Input (5A.5); nullptr = input vazio.
    void BindPlatform(vp::IPlatform* platform);
    [[nodiscard]] vp::IPlatform* BoundPlatform() const { return m_platform; }

private:
    bool CallScriptFunction(int scriptIndex, const char* functionName, f32 arg);
    void InstallVygoApi();

    lua_State* m_lua = nullptr;
    ScriptRuntimeDesc m_desc{};
    std::vector<ScriptInstance> m_scripts;
    ScriptStats  m_stats{};
    vs::SceneManager* m_scene = nullptr;
    vp::IPlatform* m_platform = nullptr;
};

/// Injeta o hub de diagnóstico usado pelo runtime (chamar antes de Initialize).
void SetDiagnostics(vd::DiagnosticsHub* hub);

} // namespace vygo::vscript
