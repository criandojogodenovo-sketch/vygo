// VYGO Engine — VAssets/AsyncLoader.hpp
// Carregamento assíncrono (5A.7): uma thread dedicada para trabalho de
// CPU (leitura + parse de V3D/GLTF); entrega de resultados na main
// thread com limite por frame; uploads Vulkan continuam na main.
// Nunca chamar Vulkan da thread worker.

#pragma once

#include "VAssets/AssetManager.hpp"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace vygo::va
{

/// Pedido/resultado de carregamento assíncrono.
struct AsyncJob
{
    std::string path;             // relativo ao projeto
    u32 id = 0;                   // id do pedido (para cancelar/consultar)
    enum class State : u8
    {
        Queued, Running, Done, Failed, Cancelled
    } state = State::Queued;
    std::shared_ptr<ImportedModel> model; // resultado (Done)
    std::string error;                     // motivo (Failed)
    bool isV3d = false;                    // fonte: .v3d (load) ou .gltf/.glb
};

/// Loader assíncrono do projeto (1 thread; fila FIFO; cancelamento).
class AsyncLoader
{
public:
    AsyncLoader() = default;
    ~AsyncLoader() { Shutdown(); }

    VYGO_NON_COPYABLE(AsyncLoader);

    /// Arranca a thread. Fail => Request devolve 0.
    bool Initialize(va::AssetManager* owner);

    void Shutdown(); // sinaliza, espera thread, descarta pendentes

    /// Enfileira um load .v3d (parse na thread). Devolve id do job (>0).
    u32 RequestV3d(const std::string& v3dPath);
    /// Enfileira um import .gltf/.glb (leitura+parse; SEM gravar em disco).
    u32 RequestImport(const std::string& sourcePath);

    /// Processa resultados prontos (main thread): chama `onDone` por job
    /// concluído. Máximo `maxPerFrame` entregas por chamada. Devolve nº
    /// entregue. Jobs Failed também são entregues (onDone com model==null).
    u32 Pump(std::function<void(AsyncJob&)> onDone, u32 maxPerFrame = 2);

    /// Cancela um pedido (se ainda em fila; em execução termina mas é
    /// descartado na entrega). Devolve true se cancelado.
    bool Cancel(u32 jobId);

    /// Estado de um job (por id). State::Cancelled se desconhecido.
    [[nodiscard]] AsyncJob::State StateOf(u32 jobId) const;

    /// Jobs em fila + em execução (diagnóstico).
    [[nodiscard]] usize PendingCount() const;

    /// A thread está viva?
    [[nodiscard]] bool Running() const { return m_thread.joinable(); }

private:
    void Loop();
    bool Enqueue(const std::string& path, bool isV3d, u32* outId);

    AssetManager* m_owner = nullptr;
    std::thread m_thread;
    std::atomic<bool> m_exit{false};
    u32 m_nextId = 1; // ids por ordem de pedido

    mutable std::mutex m_mu;
    std::condition_variable m_cv;
    std::deque<AsyncJob> m_queue;    // a processar (worker)
    std::deque<AsyncJob> m_results;  // prontos (main consome no Pump)
    std::vector<u32> m_cancelled;    // ids cancelados
    // M7 FIX I: id (não ponteiro cru) do job em execução. O ponteiro
    // cruzava threads: Pump podia mover/destruir o Running (front) e o
    // write da worker era heap-use-after-free (ASan CI, M6).
    u32 m_currentId = 0;             // 0 = nenhum em execução
};

} // namespace vygo::va
