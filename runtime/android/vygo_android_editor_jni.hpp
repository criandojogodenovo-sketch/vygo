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

} // namespace vygo::vandroid
