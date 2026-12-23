// VYGO Engine — VAssets/Source/AsyncLoader.cpp
// 5A.7: thread de CPU para parse; entrega limitada por frame na main.
// Invariantes: nenhum vk* aqui; shared_ptr produzido na worker é
// consumido na main (Pump) — ownership explícito no deque de results.

#include "VAssets/AsyncLoader.hpp"
#include "VAssets/GltfImporter.hpp"
#include "VAssets/V3dFormat.hpp"

#include <chrono>
#include <fstream>
#include <sstream>

namespace vygo::va
{

bool AsyncLoader::Initialize(va::AssetManager* owner)
{
    if (m_thread.joinable()) return false; // já corre
    if (owner == nullptr) return false;
    m_owner = owner;
    m_exit.store(false);
    try
    {
        m_thread = std::thread(&AsyncLoader::Loop, this);
    }
    catch (...)
    {
        return false;
    }
    return true;
}

void AsyncLoader::Shutdown()
{
    if (!m_thread.joinable()) return;
    m_exit.store(true);
    {
        std::lock_guard<std::mutex> lk(m_mu);
        m_cv.notify_all();
    }
    m_thread.join();
    std::lock_guard<std::mutex> lk(m_mu);
    m_queue.clear();
    m_results.clear();
    m_cancelled.clear();
    m_currentId = 0;
}

bool AsyncLoader::Enqueue(const std::string& path, bool isV3d, u32* outId)
{
    std::lock_guard<std::mutex> lk(m_mu);
    if (!m_thread.joinable() && !m_exit.load())
        return false; // sem Initialize
    AsyncJob job;
    job.path = path;
    job.isV3d = isV3d;
    job.id = m_nextId++;
    job.state = AsyncJob::State::Queued;
    m_queue.push_back(std::move(job));
    if (outId != nullptr) *outId = job.id;
    m_cv.notify_one();
    return true;
}

u32 AsyncLoader::RequestV3d(const std::string& v3dPath)
{
    u32 id = 0;
    if (!Enqueue(v3dPath, true, &id)) return 0;
    return id;
}

u32 AsyncLoader::RequestImport(const std::string& sourcePath)
{
    u32 id = 0;
    if (!Enqueue(sourcePath, false, &id)) return 0;
    return id;
}

bool AsyncLoader::Cancel(u32 jobId)
{
    std::lock_guard<std::mutex> lk(m_mu);
    // em fila?
    for (auto it = m_queue.begin(); it != m_queue.end(); ++it)
    {
        if (it->id == jobId && it->state == AsyncJob::State::Queued)
        {
            m_queue.erase(it);
            m_cancelled.push_back(jobId);
            return true;
        }
    }
    // já pronto? descartar na entrega
    for (auto it = m_results.begin(); it != m_results.end(); ++it)
    {
        if (it->id == jobId && it->state == AsyncJob::State::Done)
        {
            it->state = AsyncJob::State::Cancelled;
            it->model.reset();
            return true;
        }
    }
    return false; // em execução ou desconhecido (termina; caller verifica)
}

AsyncJob::State AsyncLoader::StateOf(u32 jobId) const
{
    std::lock_guard<std::mutex> lk(m_mu);
    for (const AsyncJob& j : m_queue)
        if (j.id == jobId) return j.state;
    for (const AsyncJob& j : m_results)
        if (j.id == jobId) return j.state;
    for (u32 id : m_cancelled)
        if (id == jobId) return AsyncJob::State::Cancelled;
    return AsyncJob::State::Cancelled; // desconhecido = tratado como concluído
}

usize AsyncLoader::PendingCount() const
{
    std::lock_guard<std::mutex> lk(m_mu);
    usize n = m_queue.size();
    if (m_currentId != 0) ++n;
    return n;
}

u32 AsyncLoader::Pump(std::function<void(AsyncJob&)> onDone, u32 maxPerFrame)
{
    if (maxPerFrame == 0) maxPerFrame = 1;
    u32 delivered = 0;
    std::deque<AsyncJob> take;
    {
        std::lock_guard<std::mutex> lk(m_mu);
        // M7 FIX I: NUNCA entregar Running. Antes, o front podia ser o
        // job em execução (worker escreveria depois de ser movido =>
        // heap-use-after-free). Só Done/Failed/Cancelled saem.
        while (take.size() < maxPerFrame && !m_results.empty())
        {
            AsyncJob& front = m_results.front();
            if (front.state == AsyncJob::State::Running)
                break; // está a ser escrito pela worker: esperar
            take.push_back(std::move(m_results.front()));
            m_results.pop_front();
        }
    }
    for (AsyncJob& j : take)
    {
        if (j.state == AsyncJob::State::Cancelled)
        {
            j.model.reset(); // descartar sem entrega
            continue;
        }
        if (onDone) onDone(j);
        j.model.reset(); // o callback guardou o que queria
        ++delivered;
    }
    return delivered;
}

void AsyncLoader::Loop()
{
    while (true)
    {
        AsyncJob job;
        u32 myId = 0;
        {
            std::unique_lock<std::mutex> lk(m_mu);
            m_cv.wait(lk, [&]
            {
                return m_exit.load() || !m_queue.empty();
            });
            if (m_exit.load() && m_queue.empty()) return;
            if (m_queue.empty()) continue;
            job = std::move(m_queue.front());
            m_queue.pop_front();
            job.state = AsyncJob::State::Running;
            // M7 FIX I: o job vai para results AGORA (Running) e a
            // worker publica o resultado PROCURANDO POR ID no fim —
            // Pump nunca entrega Running (ver acima). Sem ponteiro
            // cruzado entre threads.
            m_results.push_back(std::move(job));
            m_currentId = m_results.back().id;
            myId = m_currentId;
        }

        // ---- trabalho de CPU (sem Vulkan; sem locks do projeto)
        std::shared_ptr<ImportedModel> model;
        std::string error;

        // recolher path do job atual de forma segura
        std::string path;
        {
            std::lock_guard<std::mutex> lk(m_mu);
            for (const AsyncJob& j : m_results)
                if (j.id == myId) { path = j.path; break; }
        }
        if (m_owner != nullptr)
        {
            const std::string abs = m_owner->Resolve(path);
            // isV3d decidido no arranque do job (imutável pelo tipo)
            bool isV3d = false;
            {
                std::lock_guard<std::mutex> lk(m_mu);
                for (const AsyncJob& j : m_results)
                    if (j.id == myId) { isV3d = j.isV3d; break; }
            }
            if (isV3d)
            {
                auto m2 = std::make_shared<ImportedModel>();
                V3dError ve = v3d::Load(abs, m2.get());
                if (ve.ok) model = std::move(m2);
                else error = ve.message;
            }
            else
            {
                // import em memória (não grava em disco; a main decide)
                std::string src;
                std::ifstream f(abs, std::ios::binary);
                if (f.is_open())
                {
                    std::ostringstream ss;
                    ss << f.rdbuf();
                    src = ss.str();
                }
                if (!src.empty())
                    model = ImportGltf(src.data(), src.size(), abs, &error);
                else if (error.empty())
                    error = "ficheiro ilegível: " + path;
            }
        }
        else
        {
            error = "loader sem gestor";
        }

        // ---- publicar resultado (por id; sem ponteiros cruzados)
        {
            std::lock_guard<std::mutex> lk(m_mu);
            for (AsyncJob& j : m_results)
            {
                if (j.id != myId) continue;
                if (j.state != AsyncJob::State::Running) continue; // Cancel marcou
                j.model = std::move(model);
                j.error = std::move(error);
                j.state = j.model ? AsyncJob::State::Done
                                  : AsyncJob::State::Failed;
                break;
            }
            m_currentId = 0;
        }
    }
}

} // namespace vygo::va
