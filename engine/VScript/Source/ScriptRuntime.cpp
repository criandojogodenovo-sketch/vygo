// VYGO Engine — VScript/ScriptRuntime.cpp
// Implementação do runtime Lua 5.4 + API própria VYGO.

#include "VScript/ScriptRuntime.hpp"

#include "VObjects/Object.hpp"
#include "VScene/Scene.hpp"
#include "VDiagnostics/Diagnostics.hpp"

#include <cstdio>
#include <cstring>

extern "C"
{
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

namespace vygo::vscript
{

namespace
{

vd::DiagnosticsHub* g_hub = nullptr;

void ReportScriptError(const std::string& path, const std::string& msg)
{
    if (g_hub)
        g_hub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Script, 100),
                      "erro de script: " + msg, {}, path);
}

// =====================================================================
// API VYGO — instalada como tabela global "VYGO" com submódulos.
// Contrato documentado em docs/SCRIPTING_API.md.
// =====================================================================

// ------------------------------------------------------------- VDiagnostics

/// VYGO.Diagnostics.Info(msg) / Warning(msg) / Error(msg)
int DiagLog(lua_State* L)
{
    const char* msg = luaL_checkstring(L, 1);
    const u16 code = static_cast<u16>(luaL_optinteger(L, 2, 0));
    if (g_hub)
        g_hub->Report(static_cast<vd::Severity>(code & 0xFF) == vd::Severity::Error
                          ? vd::Severity::Error
                          : vd::Severity::Info,
                      VYGO_DIAG_CODE(Game, code ? static_cast<u16>(code) : 0),
                      msg);
    return 0;
}

int DiagInfo(lua_State* L)
{
    const char* msg = luaL_checkstring(L, 1);
    if (g_hub) g_hub->Report(vd::Severity::Info, VYGO_DIAG_CODE(Game, 1), msg);
    return 0;
}

int DiagWarning(lua_State* L)
{
    const char* msg = luaL_checkstring(L, 1);
    if (g_hub) g_hub->Report(vd::Severity::Warning, VYGO_DIAG_CODE(Game, 2), msg);
    return 0;
}

int DiagError(lua_State* L)
{
    const char* msg = luaL_checkstring(L, 1);
    if (g_hub) g_hub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Game, 3), msg);
    return 0;
}

// ---------------------------------------------------------------- VObjects

ScriptRuntime* GetRuntime(lua_State* L)
{
    // o runtime guarda-se a si próprio no registry sob chave leve
    lua_getfield(L, LUA_REGISTRYINDEX, "vygo.runtime");
    ScriptRuntime* rt = static_cast<ScriptRuntime*>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return rt;
}

/// VYGO.Objects.Create(name) -> objectId (u64) ou nil + mensagem de erro
int ObjectsCreate(lua_State* L)
{
    ScriptRuntime* rt = GetRuntime(L);
    if (rt == nullptr || rt->BoundScene() == nullptr)
    {
        lua_pushnil(L);
        lua_pushstring(L, "cena nao disponivel");
        return 2;
    }
    const char* name = luaL_optstring(L, 1, "VObject");
    const vc::ObjectId id = rt->BoundScene()->CreateObject(name);
    if (!id.IsValid())
    {
        lua_pushnil(L);
        lua_pushstring(L, "falha ao criar objeto");
        return 2;
    }
    lua_pushinteger(L, static_cast<lua_Integer>(id.Packed()));
    return 1;
}

/// VYGO.Objects.Find(name) -> objectId | nil
int ObjectsFind(lua_State* L)
{
    ScriptRuntime* rt = GetRuntime(L);
    const char* name = luaL_checkstring(L, 1);
    if (rt == nullptr || rt->BoundScene() == nullptr) { lua_pushnil(L); return 1; }
    vo::VObject* obj = rt->BoundScene()->FindByName(name);
    if (obj == nullptr) { lua_pushnil(L); return 1; }
    lua_pushinteger(L, static_cast<lua_Integer>(obj->Id().Packed()));
    return 1;
}

/// VYGO.Objects.Destroy(id) -> true | false, msg
int ObjectsDestroy(lua_State* L)
{
    ScriptRuntime* rt = GetRuntime(L);
    if (rt == nullptr || rt->BoundScene() == nullptr)
    {
        lua_pushboolean(L, 0);
        return 1;
    }
    const lua_Integer packed = luaL_checkinteger(L, 1);
    const vc::ObjectId id{static_cast<u32>(packed & 0xFFFFFFFFu),
                          static_cast<u32>(packed >> 32)};
    const vs::SceneResult r = rt->BoundScene()->DestroyObject(id);
    if (r != vs::SceneResult::Ok)
    {
        lua_pushboolean(L, 0);
        lua_pushstring(L, "objeto nao encontrado (id invalido ou reciclado)");
        return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

/// Helper: resolve objeto a partir do argumento 1 (id packed).
vo::VObject* ResolveObjectArg(lua_State* L, ScriptRuntime* rt)
{
    if (rt == nullptr || rt->BoundScene() == nullptr) return nullptr;
    const lua_Integer packed = luaL_checkinteger(L, 1);
    const vc::ObjectId id{static_cast<u32>(packed & 0xFFFFFFFFu),
                          static_cast<u32>(packed >> 32)};
    return rt->BoundScene()->Find(id);
}

/// VYGO.Objects.SetPosition(id, x, y, z)
int ObjectsSetPosition(lua_State* L)
{
    ScriptRuntime* rt = GetRuntime(L);
    vo::VObject* obj = ResolveObjectArg(L, rt);
    if (obj == nullptr) { luaL_error(L, "objeto invalido"); return 0; }
    vo::VTransform* t = obj->GetTransform();
    t->position = {static_cast<f32>(luaL_checknumber(L, 2)),
                   static_cast<f32>(luaL_checknumber(L, 3)),
                   static_cast<f32>(luaL_checknumber(L, 4))};
    return 0;
}

/// VYGO.Objects.GetPosition(id) -> x, y, z
int ObjectsGetPosition(lua_State* L)
{
    ScriptRuntime* rt = GetRuntime(L);
    vo::VObject* obj = ResolveObjectArg(L, rt);
    if (obj == nullptr) { luaL_error(L, "objeto invalido"); return 0; }
    const auto& p = obj->GetTransform()->position;
    lua_pushnumber(L, p.x);
    lua_pushnumber(L, p.y);
    lua_pushnumber(L, p.z);
    return 3;
}

/// VYGO.Objects.Translate(id, dx, dy, dz)
int ObjectsTranslate(lua_State* L)
{
    ScriptRuntime* rt = GetRuntime(L);
    vo::VObject* obj = ResolveObjectArg(L, rt);
    if (obj == nullptr) { luaL_error(L, "objeto invalido"); return 0; }
    auto& p = obj->GetTransform()->position;
    p.x += static_cast<f32>(luaL_checknumber(L, 2));
    p.y += static_cast<f32>(luaL_checknumber(L, 3));
    p.z += static_cast<f32>(luaL_checknumber(L, 4));
    return 0;
}

/// VYGO.Objects.Rotate(id, eulerX, eulerY, eulerZ) — graus
int ObjectsRotate(lua_State* L)
{
    ScriptRuntime* rt = GetRuntime(L);
    vo::VObject* obj = ResolveObjectArg(L, rt);
    if (obj == nullptr) { luaL_error(L, "objeto invalido"); return 0; }
    const vc::math::Vec3 euler{static_cast<f32>(luaL_checknumber(L, 2)),
                               static_cast<f32>(luaL_checknumber(L, 3)),
                               static_cast<f32>(luaL_checknumber(L, 4))};
    vo::VTransform* t = obj->GetTransform();
    t->rotation = vc::math::Quat::FromEulerDegrees(euler) * t->rotation;
    return 0;
}

/// VYGO.Objects.SetScale(id, s) ou (id, x, y, z)
int ObjectsSetScale(lua_State* L)
{
    ScriptRuntime* rt = GetRuntime(L);
    vo::VObject* obj = ResolveObjectArg(L, rt);
    if (obj == nullptr) { luaL_error(L, "objeto invalido"); return 0; }
    vo::VTransform* t = obj->GetTransform();
    if (lua_gettop(L) >= 4)
        t->scale = {static_cast<f32>(luaL_checknumber(L, 2)),
                    static_cast<f32>(luaL_checknumber(L, 3)),
                    static_cast<f32>(luaL_checknumber(L, 4))};
    else
        t->scale = vc::math::Vec3(static_cast<f32>(luaL_checknumber(L, 2)));
    return 0;
}

/// VYGO.Objects.SetName(id, name)
int ObjectsSetName(lua_State* L)
{
    ScriptRuntime* rt = GetRuntime(L);
    vo::VObject* obj = ResolveObjectArg(L, rt);
    if (obj == nullptr) { luaL_error(L, "objeto invalido"); return 0; }
    obj->SetName(luaL_checkstring(L, 2));
    return 0;
}

// ------------------------------------------------------------------ VScene

/// VYGO.Scene.SetMainCamera(name) -> true | false, msg
int SceneSetMainCamera(lua_State* L)
{
    ScriptRuntime* rt = GetRuntime(L);
    if (rt == nullptr || rt->BoundScene() == nullptr)
    {
        lua_pushboolean(L, 0);
        lua_pushstring(L, "cena nao disponivel");
        return 2;
    }
    const char* name = luaL_checkstring(L, 1);
    vo::VObject* obj = rt->BoundScene()->FindByName(name);
    if (obj == nullptr || obj->FindComponent<vo::VCamera>() == nullptr)
    {
        lua_pushboolean(L, 0);
        lua_pushstring(L, "objeto sem VCamera ou inexistente");
        return 2;
    }
    rt->BoundScene()->SetActiveCamera(obj->Id());
    lua_pushboolean(L, 1);
    return 1;
}

/// VYGO.Scene.ObjectCount() -> n
int SceneObjectCount(lua_State* L)
{
    ScriptRuntime* rt = GetRuntime(L);
    if (rt == nullptr || rt->BoundScene() == nullptr) { lua_pushinteger(L, 0); return 1; }
    lua_pushinteger(L, static_cast<lua_Integer>(rt->BoundScene()->ObjectCount()));
    return 1;
}

/// VYGO.Scene.Name() -> string
int SceneName(lua_State* L)
{
    ScriptRuntime* rt = GetRuntime(L);
    if (rt == nullptr || rt->BoundScene() == nullptr) { lua_pushstring(L, ""); return 1; }
    lua_pushstring(L, rt->BoundScene()->Name().c_str());
    return 1;
}

/// VYGO.Scene.Loaded() -> bool
int SceneLoaded(lua_State* L)
{
    ScriptRuntime* rt = GetRuntime(L);
    lua_pushboolean(L, rt != nullptr && rt->BoundScene() != nullptr);
    return 1;
}

// -------------------------------------------------------------- VDiagnostics

/// VYGO.Time.Delta() -> dt do último frame (segundos)
int TimeDelta(lua_State* L)
{
    ScriptRuntime* rt = GetRuntime(L);
    // delta guardado pelo runtime a cada UpdateAll
    lua_getfield(L, LUA_REGISTRYINDEX, "vygo.delta");
    if (lua_isnumber(L, -1)) return 1;
    lua_pushnumber(L, 0.0);
    return 1;
}

/// VYGO.Time.Elapsed() -> segundos desde o arranque
int TimeElapsed(lua_State* L)
{
    ScriptRuntime* rt = GetRuntime(L);
    lua_getfield(L, LUA_REGISTRYINDEX, "vygo.elapsed");
    if (lua_isnumber(L, -1)) return 1;
    lua_pushnumber(L, 0.0);
    return 1;
}

// ------------------------------------------------------------ instalação API

void PushClosureWithUpvalue(lua_State* L, lua_CFunction fn)
{
    lua_pushcfunction(L, fn);
}

} // namespace

// ==================================================================== runtime

bool ScriptRuntime::Initialize(const ScriptRuntimeDesc& desc)
{
    Shutdown();
    m_desc = desc;

    m_lua = luaL_newstate();
    if (m_lua == nullptr) return false;

    luaL_openlibs(m_lua);

    // guardar ponteiro do runtime para os callbacks C
    lua_pushlightuserdata(m_lua, this);
    lua_setfield(m_lua, LUA_REGISTRYINDEX, "vygo.runtime");

    InstallVygoApi();
    m_stats = ScriptStats{};
    return true;
}

void ScriptRuntime::InstallVygoApi()
{
    lua_State* L = m_lua;

    lua_newtable(L); // VYGO

    // --- VYGO.Diagnostics ---
    lua_newtable(L);
    lua_pushcfunction(L, DiagInfo);    lua_setfield(L, -2, "Info");
    lua_pushcfunction(L, DiagWarning); lua_setfield(L, -2, "Warning");
    lua_pushcfunction(L, DiagError);   lua_setfield(L, -2, "Error");
    lua_setfield(L, -2, "Diagnostics");

    // --- VYGO.Objects ---
    lua_newtable(L);
    lua_pushcfunction(L, ObjectsCreate);     lua_setfield(L, -2, "Create");
    lua_pushcfunction(L, ObjectsFind);       lua_setfield(L, -2, "Find");
    lua_pushcfunction(L, ObjectsDestroy);    lua_setfield(L, -2, "Destroy");
    lua_pushcfunction(L, ObjectsSetPosition);lua_setfield(L, -2, "SetPosition");
    lua_pushcfunction(L, ObjectsGetPosition);lua_setfield(L, -2, "GetPosition");
    lua_pushcfunction(L, ObjectsTranslate);  lua_setfield(L, -2, "Translate");
    lua_pushcfunction(L, ObjectsRotate);     lua_setfield(L, -2, "Rotate");
    lua_pushcfunction(L, ObjectsSetScale);   lua_setfield(L, -2, "SetScale");
    lua_pushcfunction(L, ObjectsSetName);    lua_setfield(L, -2, "SetName");
    lua_setfield(L, -2, "Objects");

    // --- VYGO.Scene ---
    lua_newtable(L);
    lua_pushcfunction(L, SceneSetMainCamera); lua_setfield(L, -2, "SetMainCamera");
    lua_pushcfunction(L, SceneObjectCount);   lua_setfield(L, -2, "ObjectCount");
    lua_pushcfunction(L, SceneName);          lua_setfield(L, -2, "Name");
    lua_pushcfunction(L, SceneLoaded);        lua_setfield(L, -2, "Loaded");
    lua_setfield(L, -2, "Scene");

    // --- VYGO.Time ---
    lua_newtable(L);
    lua_pushcfunction(L, TimeDelta);   lua_setfield(L, -2, "Delta");
    lua_pushcfunction(L, TimeElapsed); lua_setfield(L, -2, "Elapsed");
    lua_setfield(L, -2, "Time");

    lua_setglobal(L, "VYGO");
}

void ScriptRuntime::Shutdown()
{
    if (m_lua == nullptr) return;

    // VYGO_OnDestroy em scripts ainda vivos
    for (usize i = 0; i < m_scripts.size(); ++i)
    {
        if (m_scripts[i].state == ScriptState::Started)
            CallScriptFunction(static_cast<int>(i), "VYGO_OnDestroy", 0.0f);
        if (m_scripts[i].refRegistry != -1)
        {
            luaL_unref(m_lua, LUA_REGISTRYINDEX, m_scripts[i].refRegistry);
            m_scripts[i].refRegistry = -1;
        }
    }
    m_scripts.clear();
    lua_close(m_lua);
    m_lua = nullptr;
}

int ScriptRuntime::LoadScriptFromSource(const std::string& source, const std::string& name,
                                        vc::ObjectId owner, std::string* outError)
{
    if (m_lua == nullptr)
    {
        if (outError) *outError = "runtime nao inicializado";
        return -1;
    }
    if (m_scripts.size() >= m_desc.maxScripts)
    {
        if (outError) *outError = "limite de scripts atingido";
        return -1;
    }

    // compilar chunk
    const int status = luaL_loadbuffer(m_lua, source.c_str(), source.size(), name.c_str());
    if (status != LUA_OK)
    {
        if (outError) *outError = lua_tostring(m_lua, -1) ? lua_tostring(m_lua, -1) : "erro de sintaxe";
        lua_pop(m_lua, 1);
        ReportScriptError(name, outError ? *outError : "erro de sintaxe");
        return -1;
    }

    // executar o chunk (define as funções globais VYGO_*)
    if (lua_pcall(m_lua, 0, 0, 0) != LUA_OK)
    {
        if (outError) *outError = lua_tostring(m_lua, -1) ? lua_tostring(m_lua, -1) : "erro de execucao";
        lua_pop(m_lua, 1);
        ReportScriptError(name, outError ? *outError : "erro de execucao");
        return -1;
    }

    ScriptInstance inst;
    inst.objectId   = owner;
    inst.sourcePath = name;
    inst.state      = ScriptState::Loaded;
    // ambiente próprio: guardamos uma referência à tabela global (simplificação
    // do marco 1; ambientes por script chegam com sandboxing no marco 3)
    lua_pushvalue(m_lua, LUA_REGISTRYINDEX);
    inst.refRegistry = -1;

    m_scripts.push_back(std::move(inst));
    m_stats.loadedScripts++;
    return static_cast<int>(m_scripts.size() - 1);
}

int ScriptRuntime::LoadScript(const std::string& path, vc::ObjectId owner, std::string* outError)
{
    FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr)
    {
        if (outError) *outError = "ficheiro nao encontrado: " + path;
        ReportScriptError(path, *outError);
        return -1;
    }
    std::string source;
    char buf[4096];
    usize n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) source.append(buf, n);
    std::fclose(f);
    return LoadScriptFromSource(source, path, owner, outError);
}

bool ScriptRuntime::CallScriptFunction(int scriptIndex, const char* functionName, f32 arg)
{
    if (m_lua == nullptr || scriptIndex < 0 ||
        static_cast<usize>(scriptIndex) >= m_scripts.size())
        return false;

    ScriptInstance& inst = m_scripts[static_cast<usize>(scriptIndex)];

    // circuit breaker: script com erros demais não volta a ser chamado
    if (inst.state == ScriptState::Errored) return false;

    // função global (convenção VYGO_<Nome>)
    lua_getglobal(m_lua, functionName);
    if (!lua_isfunction(m_lua, -1))
    {
        lua_pop(m_lua, 1);
        return false; // função opcional não definida: não é erro
    }

    m_stats.totalCalls++;
    if (arg != 0.0f) lua_pushnumber(m_lua, arg);

    const int nargs = (arg != 0.0f) ? 1 : 0;
    if (lua_pcall(m_lua, nargs, 0, 0) != LUA_OK)
    {
        const char* err = lua_tostring(m_lua, -1) ? lua_tostring(m_lua, -1) : "erro desconhecido";
        std::string msg = std::string(functionName) + ": " + err;
        ReportScriptError(inst.sourcePath, msg);
        lua_pop(m_lua, 1);
        inst.errorCount++;
        m_stats.totalErrors++;
        if (inst.errorCount >= m_desc.maxErrorsBeforeDisable)
        {
            inst.state = ScriptState::Errored;
            m_stats.disabledScripts++;
        }
        return false;
    }
    return true;
}

void ScriptRuntime::StartAll()
{
    for (usize i = 0; i < m_scripts.size(); ++i)
    {
        if (m_scripts[i].state == ScriptState::Loaded)
        {
            if (CallScriptFunction(static_cast<int>(i), "VYGO_Start", 0.0f))
                m_scripts[i].state = ScriptState::Started;
            else
            {
                // erro no start desativa o script imediatamente
                if (m_scripts[i].state != ScriptState::Errored)
                {
                    // VYGO_Start ausente não é erro (função opcional)
                    m_scripts[i].state = ScriptState::Started;
                }
            }
        }
    }
    m_stats.activeScripts = 0;
    for (const auto& s : m_scripts)
        if (s.state == ScriptState::Started) m_stats.activeScripts++;
}

void ScriptRuntime::UpdateAll(f32 deltaSeconds)
{
    // atualizar tempo exposto à API
    lua_pushnumber(m_lua, static_cast<lua_Number>(deltaSeconds));
    lua_setfield(m_lua, LUA_REGISTRYINDEX, "vygo.delta");

    static f64 s_elapsed = 0.0; // tempo acumulado do runtime (aproximação marco 1)
    s_elapsed += deltaSeconds;
    lua_pushnumber(m_lua, s_elapsed);
    lua_setfield(m_lua, LUA_REGISTRYINDEX, "vygo.elapsed");

    for (usize i = 0; i < m_scripts.size(); ++i)
    {
        if (m_scripts[i].state == ScriptState::Started)
            CallScriptFunction(static_cast<int>(i), "VYGO_Update", deltaSeconds);
    }
}

bool ScriptRuntime::UnloadScript(int scriptIndex)
{
    if (scriptIndex < 0 || static_cast<usize>(scriptIndex) >= m_scripts.size())
        return false;
    CallScriptFunction(scriptIndex, "VYGO_OnDestroy", 0.0f);
    if (m_scripts[static_cast<usize>(scriptIndex)].refRegistry != -1)
        luaL_unref(m_lua, LUA_REGISTRYINDEX, m_scripts[static_cast<usize>(scriptIndex)].refRegistry);
    m_scripts.erase(m_scripts.begin() + scriptIndex);
    return true;
}

bool ScriptRuntime::ResetScript(int scriptIndex)
{
    if (scriptIndex < 0 || static_cast<usize>(scriptIndex) >= m_scripts.size())
        return false;
    ScriptInstance& inst = m_scripts[static_cast<usize>(scriptIndex)];
    inst.state = ScriptState::Loaded;
    inst.errorCount = 0;
    if (inst.state == ScriptState::Errored && m_stats.disabledScripts > 0)
        m_stats.disabledScripts--;
    return true;
}

bool ScriptRuntime::ExecuteString(const std::string& source, std::string* outError)
{
    if (m_lua == nullptr)
    {
        if (outError) *outError = "runtime nao inicializado";
        return false;
    }
    if (luaL_dostring(m_lua, source.c_str()) != LUA_OK)
    {
        if (outError) *outError = lua_tostring(m_lua, -1) ? lua_tostring(m_lua, -1) : "erro";
        lua_pop(m_lua, 1);
        ReportScriptError("<string>", outError ? *outError : "erro");
        return false;
    }
    return true;
}

// ------------------------------------------------- injeção de diagnóstico

void SetDiagnostics(vd::DiagnosticsHub* hub)
{
    g_hub = hub;
}

} // namespace vygo::vscript
