// VYGO Engine — runtime/android/vygo_android_editor_jni.hpp
// ETAPA 2: API da bridge JNI da UI nativa Android (usada pelo
// vygo-editor.cpp). Implementação em vygo_android_editor_jni.cpp;
// no desktop as funções são no-op (linkadas só no target Android).

#pragma once

namespace vygo::vrt { class Runtime; }
namespace vygo::ved { class EditorCommands; }

namespace vygo::vandroid
{

/// Liga a bridge ao runtime + comandos (chamado no arranque Android).
bool BindEditorUi(vrt::Runtime* rt, ved::EditorCommands* cmds);

/// Consome comandos Java + constrói snapshot (hook do frame, thread SDL).
void PumpAndroidUi();

/// Import SAF pendente ("" se nada).
std::string TakePendingImport();

/// P4: resultado do último import (o Java mostra no ecrã via
/// EditorJni.importResult). Chamado no thread SDL após ImportModel.
void ReportImportResult(bool ok, const std::string& message);

/// P2: regista o callback de rebind dos assets ao trocar de projecto
/// (o SwitchProject corre na bridge e não conhece o g_app do editor).
void SetAssetsRebind(void (*fn)(const std::string& rootDir));

/// B3: liga o AssetManager à bridge (import de imagem/audio no thread SDL).
void SetAssetsManager(vygo::va::AssetManager* am);

/// P3: rect LIVRE da viewport em px lógicos (chamado pela UI nativa
/// quando os painéis abrem/fecham; w/h <= 0 => janela inteira). O
/// editor usa-o no CursorRay/aspecto — toque alinhado com a área
/// visível mesmo com painéis abertos. Thread-safe (mutex interno).
void SetAndroidViewportRect(float x, float y, float w, float h);

/// P3: lê/limpa o rect pendente (consumido no hook do frame, thread
/// SDL). true se houve actualização.
bool TakeAndroidViewportRect(float* outX, float* outY,
                             float* outW, float* outH);

} // namespace vygo::vandroid
