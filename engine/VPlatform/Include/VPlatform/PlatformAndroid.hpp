// VYGO Engine — VPlatform/PlatformAndroid.hpp
// Camada Android (5B — PARCIAL): deteção de runtime Android + ciclo de
// pausa/retoma. O backend de janela continua a ser o SDL3 (que em
// Android envolve o ANativeActivity e cria a VkSurfaceKHR a partir do
// ANativeWindow). Integração Gradle/JNI/mobile-UI/SAF: PENDENTE (ver
// ROADMAP 5B e ADR-0014).

#pragma once

#include "VPlatform/Platform.hpp"

namespace vygo::vp
{

/// Estado do ciclo de vida Android reportado pela camada java (JNI).
struct AndroidLifecycle
{
    bool paused = false;    // onPause: parar de renderizar
    bool resumed = false;   // onResume: retomar (surface pode ter mudado)
    bool surfaceLost = false; // janela destruída: recriar swapchain
    u32 windowWidth = 0;    // dimensões após rotação (0 = desconhecido)
    u32 windowHeight = 0;
};

/// Helpers de ciclo de vida Android (chamados pela bridge java).
class AndroidBridge
{
public:
    /// Registo do último estado (para o main loop saltar renders em pausa).
    static void SetLifecycle(const AndroidLifecycle& l);
    [[nodiscard]] static const AndroidLifecycle& Get();

    /// True quando a compilação é para Android (__ANDROID__).
    [[nodiscard]] static bool OnAndroidBuild();
};

// ---- bridge JNI (implementação em runtime/android; no desktop,
//      devolvem valores vazios e não são chamadas)
[[nodiscard]] std::string AndroidFilesDir();      // getExternalFilesDir
[[nodiscard]] std::string AndroidSavedTree();     // árvore SAF (URI)

/// Abre o diálogo SAF (escolha da pasta de projetos). Desktop: no-op.
void AndroidPickProjectsFolder();

// ---- M7 FIX H: importação de modelos via SAF
/// Abre o seletor SAF de .gltf/.glb. Desktop: no-op (usa o campo de texto).
void AndroidPickModelFile();

/// Caminho relativo pendente de import (escrito pela bridge java após
/// copiar o ficheiro SAF para a pasta privada). Devolve e limpa.
/// Desktop: sempre "".
[[nodiscard]] std::string AndroidPendModelImport(const std::string& relPath);

/// Consome o import pendente ("" se nada). Chamado pelo editor a cada frame.
[[nodiscard]] std::string AndroidTakePendingModelImport();

/// Logcat (tag VYGO) — usado pelo editor para diagnóstico de arranque.
/// Desktop: no-op.
void AndroidLog(const char* msg);

// ---- SAF (5B FASE 4): escrever/ler na árvore escolhida pelo utilizador
/// Escreve content em relPath na árvore SAF (cria diretórios).
/// Desktop: sempre false (não existe árvore SAF).
[[nodiscard]] bool AndroidSafWrite(const std::string& relPath,
                                   const std::string& content);
/// Lê relPath da árvore SAF ("" se ausente). Desktop: "".
[[nodiscard]] std::string AndroidSafRead(const std::string& relPath);

} // namespace vygo::vp
