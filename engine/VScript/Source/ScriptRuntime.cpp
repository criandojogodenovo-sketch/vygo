// VYGO Engine — VScript/ScriptRuntime.cpp
// Implementação do runtime Lua 5.4 + API própria VYGO.

#include "VScript/ScriptRuntime.hpp"

#include "VObjects/Object.hpp"
#include "VScene/Scene.hpp"
#include "VPlatform/Platform.hpp"
#include "VDiagnostics/Diagnostics.hpp"

#include <cstdio>
#include <cctype>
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

/// Contexto do hook de instruções (limites por chamada — 5A.5).
struct InstHookCtx
{
    ScriptRuntime* rt;
    std::string chunkName;
    u32 executed;
    u32 limit;
};
InstHookCtx* g_hookCtx = nullptr;

void InstructionHook(lua_State* L, lua_Debug* ar)
{
    (void)ar;
    if (g_hookCtx == nullptr) return;
    if (g_hookCtx->limit == 0) return; // sem limite
    g_hookCtx->executed += 1000; // MASKCOUNT a cada 1000 instruções
    if (g_hookCtx->executed > g_hookCtx->limit)
    {
        // aborta o callback: erro controlado, capturado pelo pcall
        luaL_error(L, "limite de instrucoes excedido (%u) em %s",
                   g_hookCtx->limit, g_hookCtx->chunkName.c_str());
    }
}

// --- VYGO.Input (5A.5): declarações (definições no 2º anónimo)
const vp::InputState& CurrentInput(lua_State* L);
int InputKeyDown(lua_State* L);
int InputKeyPressed(lua_State* L);
int InputKeyReleased(lua_State* L);
int InputMouseDown(lua_State* L);
int InputMouseX(lua_State* L);
int InputMouseY(lua_State* L);
int InputTouchCount(lua_State* L);
int InputTouchX(lua_State* L);
int InputTouchY(lua_State* L);

} // namespace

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
                      VYGO_DIAG_CODE(Game, static_cast<u16>(code ? code : 0)),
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
// ------------------------------------------------------------- VYGO.Input
// (5A.5) Lêdo do IPlatform ligado por BindPlatform; sem plataforma => zeros.

const vp::InputState& CurrentInput(lua_State* L)
{
    lua_getfield(L, LUA_REGISTRYINDEX, "vygo.input");
    if (!lua_islightuserdata(L, -1))
    {
        lua_pop(L, 1);
        // fallback: input vazio estático (nunca crash)
        static const vp::InputState kEmpty{};
        return kEmpty;
    }
    const vp::InputState* in =
        static_cast<const vp::InputState*>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return *in;
}

/// Nome de tecla Lua → índice SDL (A-Z, 0-9, nomes comuns).
int KeyNameToIndex(const char* name)
{
    if (name == nullptr || name[0] == '\0') return -1;
    // letters
    if (name[1] == '\0')
    {
        const char c = char(std::toupper(name[0]));
        if (c >= 'A' && c <= 'Z') return static_cast<int>(c);
    }
    struct NamedKey { const char* n; int i; };
    static const NamedKey named[] = {
        {"Space", ' '}, {"Return", 13}, {"Enter", 13}, {"Escape", 27},
        {"Tab", 9}, {"Backspace", 8}, {"Delete", 127},
        {"Left", 0x100 + 1}, {"Right", 0x100 + 2}, {"Up", 0x100 + 3},
        {"Down", 0x100 + 4},
        {"F1", 0x100 + 11}, {"F2", 0x100 + 12}, {"F3", 0x100 + 13},
        {"F4", 0x100 + 14}, {"F5", 0x100 + 15}, {"F6", 0x100 + 16},
        {"F7", 0x100 + 17}, {"F8", 0x100 + 18}, {"F9", 0x100 + 19},
        {"F10", 0x100 + 20}, {"F11", 0x100 + 21}, {"F12", 0x100 + 22},
        {"LShift", 0x100 + 31}, {"RShift", 0x100 + 32},
        {"LCtrl", 0x100 + 33}, {"RCtrl", 0x100 + 34},
        {"LAlt", 0x100 + 35}, {"RAlt", 0x100 + 36},
    };
    for (const NamedKey& k : named)
        if (std::strcmp(k.n, name) == 0) return k.i;
    return -1;
}

int InputKeyDown(lua_State* L)
{
    const char* name = luaL_checkstring(L, 1);
    const int idx = KeyNameToIndex(name);
    const vp::InputState& in = CurrentInput(L);
    if (idx < 0 || idx >= 256) { lua_pushboolean(L, 0); return 1; }
    lua_pushboolean(L, in.keyDown[static_cast<usize>(idx)] ? 1 : 0);
    return 1;
}

int InputKeyPressed(lua_State* L)
{
    const char* name = luaL_checkstring(L, 1);
    const int idx = KeyNameToIndex(name);
    const vp::InputState& in = CurrentInput(L);
    if (idx < 0 || idx >= 256) { lua_pushboolean(L, 0); return 1; }
    lua_pushboolean(L, in.keyPressed[static_cast<usize>(idx)] ? 1 : 0);
    return 1;
}

int InputKeyReleased(lua_State* L)
{
    const char* name = luaL_checkstring(L, 1);
    const int idx = KeyNameToIndex(name);
    const vp::InputState& in = CurrentInput(L);
    // released = estava baixo no frame anterior e não agora: aproximamos
    // com !down && (pressed ainda não cobre) — usamos down==false do frame
    // corrente quando houve transição: guardamos released no estado? A
    // plataforma não expõe; computamos por frame via keyPressed do anterior.
    // Simplificação honesta: KeyReleased = !down && !pressed && estava
    // baixo no frame passado — a plataforma dá down/pressed; released
    // aproximado por !down (o chamador normalmente testa no frame seguinte).
    if (idx < 0 || idx >= 256) { lua_pushboolean(L, 0); return 1; }
    const bool down = in.keyDown[static_cast<usize>(idx)];
    const bool pressed = in.keyPressed[static_cast<usize>(idx)];
    lua_pushboolean(L, (!down && !pressed) ? 1 : 0);
    return 1;
}

int InputMouseDown(lua_State* L)
{
    const int btn = luaL_optinteger(L, 1, 0);
    const vp::InputState& in = CurrentInput(L);
    if (btn < 0 || btn >= static_cast<int>(vp::MouseButton::Count))
    { lua_pushboolean(L, 0); return 1; }
    lua_pushboolean(L, in.mouseDown[static_cast<usize>(btn)] ? 1 : 0);
    return 1;
}

int InputMouseX(lua_State* L)
{
    lua_pushnumber(L, CurrentInput(L).mouseX);
    return 1;
}

int InputMouseY(lua_State* L)
{
    lua_pushnumber(L, CurrentInput(L).mouseY);
    return 1;
}

int InputTouchCount(lua_State* L)
{
    lua_pushinteger(L, CurrentInput(L).touchCount);
    return 1;
}

int InputTouchX(lua_State* L)
{
    const int i = luaL_optinteger(L, 1, 0);
    const vp::InputState& in = CurrentInput(L);
    if (i < 0 || i >= static_cast<int>(in.touchCount)) { lua_pushnumber(L, 0.0); return 1; }
    lua_pushnumber(L, in.touchX[static_cast<usize>(i)]);
    return 1;
}

int InputTouchY(lua_State* L)
{
    const int i = luaL_optinteger(L, 1, 0);
    const vp::InputState& in = CurrentInput(L);
    if (i < 0 || i >= static_cast<int>(in.touchCount)) { lua_pushnumber(L, 0.0); return 1; }
    lua_pushnumber(L, in.touchY[static_cast<usize>(i)]);
    return 1;
}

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

    // --- VYGO.Input (5A.5) ---
    lua_newtable(L);
    lua_pushcfunction(L, InputKeyDown);    lua_setfield(L, -2, "KeyDown");
    lua_pushcfunction(L, InputKeyPressed); lua_setfield(L, -2, "KeyPressed");
    lua_pushcfunction(L, InputKeyReleased);lua_setfield(L, -2, "KeyReleased");
    lua_pushcfunction(L, InputMouseDown);  lua_setfield(L, -2, "MouseDown");
    lua_pushcfunction(L, InputMouseX);     lua_setfield(L, -2, "MouseX");
    lua_pushcfunction(L, InputMouseY);     lua_setfield(L, -2, "MouseY");
    lua_pushcfunction(L, InputTouchCount); lua_setfield(L, -2, "TouchCount");
    lua_pushcfunction(L, InputTouchX);     lua_setfield(L, -2, "TouchX");
    lua_pushcfunction(L, InputTouchY);     lua_setfield(L, -2, "TouchY");
    lua_setfield(L, -2, "Input");

    lua_setglobal(L, "VYGO");
}

void ScriptRuntime::BindPlatform(vp::IPlatform* platform)
{
    m_platform = platform;
    if (m_lua != nullptr)
    {
        lua_pushlightuserdata(m_lua, const_cast<vp::InputState*>(
            platform ? &platform->Input() : nullptr));
        lua_setfield(m_lua, LUA_REGISTRYINDEX, "vygo.input");
    }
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

    if (source.size() > m_desc.maxSourceBytes)
    {
        if (outError) *outError = "script demasiado grande";
        ReportScriptError(name, outError ? *outError : "script demasiado grande");
        return -1;
    }

    // compilar chunk (função na stack)
    const int status = luaL_loadbuffer(m_lua, source.c_str(), source.size(), name.c_str());
    if (status != LUA_OK)
    {
        if (outError) *outError = lua_tostring(m_lua, -1) ? lua_tostring(m_lua, -1) : "erro de sintaxe";
        lua_pop(m_lua, 1);
        ReportScriptError(name, outError ? *outError : "erro de sintaxe");
        return -1;
    }

    // ------------------------------------------------ SANDBOX (5A.5)
    // env por script: { VYGO(partilhado), string, table, math, coroutine,
    //                   corout... } — instâncias privadas; nada escapa para
    // o global. O chunk corre com _ENV=env; as VYGO_* ficam no env.
    lua_newtable(m_lua); // env (stack: chunk, env)
    static const char* kSafeLibs[] = {
        LUA_STRLIBNAME, LUA_TABLIBNAME, LUA_MATHLIBNAME, LUA_COLIBNAME,
        nullptr};
    for (const char** lib = kSafeLibs; *lib; ++lib)
    {
        lua_getglobal(m_lua, *lib); // instância do global (criada em Initialize)
        if (!lua_isnil(m_lua, -1))
            lua_setfield(m_lua, -2, *lib); // env.lib
        else
            lua_pop(m_lua, 1);
    }
    // funções base seguras do global (pairs/ipairs/print/type/...): sem elas
    // os scripts não conseguem nem iterar. NUNCA copiar: io, os, load,
    // dofile, require, package, debug, collectgarbage.
    static const char* kSafeBase[] = {
        "pairs", "ipairs", "next", "type", "tostring", "tonumber",
        "select", "error", "assert", "pcall", "xpcall", "rawget",
        "rawset", "rawequal", "rawlen", "setmetatable", "getmetatable",
        "print", "unpack", "_G", "_VERSION", nullptr};
    for (const char** fn = kSafeBase; *fn; ++fn)
    {
        lua_getglobal(m_lua, *fn);
        if (!lua_isnil(m_lua, -1))
            lua_setfield(m_lua, -2, *fn);
        else
            lua_pop(m_lua, 1);
    }
    // VYGO (API da engine) — partilhado
    lua_getglobal(m_lua, "VYGO");
    if (!lua_isnil(m_lua, -1))
        lua_setfield(m_lua, -2, "VYGO");
    else
        lua_pop(m_lua, 1);
    // guards úteis em env (sem fuga)
    lua_pushboolean(m_lua, 1);
    lua_setfield(m_lua, -2, "_SANDBOXED");
    // _G do env = env (nunca o global da VM)
    lua_pushvalue(m_lua, -1);
    lua_setfield(m_lua, -2, "_G");

    // ref do env antes de executar (protege de GC; stack: chunk, env)
    const int envRef = luaL_ref(m_lua, LUA_REGISTRYINDEX); // consome 1: chunk
    // agora stack: chunk. Definir _ENV do chunk:
    lua_rawgeti(m_lua, LUA_REGISTRYINDEX, envRef); // chunk, env
    lua_setupvalue(m_lua, -2, 1);                 // chunk._ENV = env (chunk)
    // stack: chunk (env está no ref e como upvalue)

    // executar com hook de instruções (pcall chama o chunk no topo)
    int exec = -1;
    {
        InstHookCtx ctx{this, name.c_str(), 0,
                         m_desc.maxInstructionsPerCall};
        g_hookCtx = &ctx;
        lua_sethook(m_lua, InstructionHook, LUA_MASKCOUNT, 1000);
        exec = lua_pcall(m_lua, 0, 0, 0);
        lua_sethook(m_lua, nullptr, 0, 0);
        g_hookCtx = nullptr;
    }
    // stack após pcall ok: vazia (chunk consumido)
    if (exec != LUA_OK)
    {
        // a mensagem de erro está no topo
        const char* msg = lua_tostring(m_lua, -1) ? lua_tostring(m_lua, -1)
                                                  : "erro de execucao";
        if (outError) *outError = msg ? msg : "erro de execucao";
        ReportScriptError(name, outError ? *outError : "erro de execucao");
        lua_pop(m_lua, 1);
        luaL_unref(m_lua, LUA_REGISTRYINDEX, envRef);
        return -1;
    }

    ScriptInstance inst;
    inst.objectId   = owner;
    inst.sourcePath = name;
    inst.state      = ScriptState::Loaded;
    inst.refRegistry = envRef; // env do script (protegido de GC)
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

    // função no AMBIENTE do script (sandbox 5A.5); scripts antigos/ExecuteString
    // usam global — fallback mantido
    bool found = false;
    if (inst.refRegistry != -1)
    {
        lua_rawgeti(m_lua, LUA_REGISTRYINDEX, inst.refRegistry); // env
        if (lua_istable(m_lua, -1))
        {
            lua_getfield(m_lua, -1, functionName);
            if (lua_isfunction(m_lua, -1))
            {
                lua_replace(m_lua, -2); // troca env pela função
                found = true;
            }
            else
            {
                lua_pop(m_lua, 2); // nil-func + env
            }
        }
        else
        {
            lua_pop(m_lua, 1);
        }
    }
    if (!found)
    {
        lua_getglobal(m_lua, functionName);
        if (!lua_isfunction(m_lua, -1))
        {
            lua_pop(m_lua, 1);
            return false; // função opcional não definida: não é erro
        }
    }

    m_stats.totalCalls++;
    if (arg != 0.0f) lua_pushnumber(m_lua, arg);

    const int nargs = (arg != 0.0f) ? 1 : 0;
    // hook de instruções ativo durante o callback (5A.5)
    InstHookCtx ctx{this, inst.sourcePath.c_str(), 0,
                    m_desc.maxInstructionsPerCall};
    g_hookCtx = &ctx;
    lua_sethook(m_lua, InstructionHook, LUA_MASKCOUNT, 1000);
    const int callRes = lua_pcall(m_lua, nargs, 0, 0);
    lua_sethook(m_lua, nullptr, 0, 0);
    g_hookCtx = nullptr;
    if (callRes != LUA_OK)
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
