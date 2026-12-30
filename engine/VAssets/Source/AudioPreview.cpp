// VYGO Engine — VAssets/Source/AudioPreview.cpp
// Bloco 3: implementação da pré-audição (ver header). Concorrência:
// o callback da SDL alimenta-se SOB m_mu; Stop (1) marca m_playing=false
// sob o lock, (2) liberta, (3) SÓ DEPOIS destrói o stream (esperar o
// callback em voo dentro do lock seria deadlock) e (4) limpa o PCM.
// Sem plataforma SDL3 o Play falha controlado (builds headless/testes);
// a descodificação (WAV/OGG) permanece disponível e testável.

#include "VAssets/AudioPreview.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <mutex>

// stb_vorbis num TU próprio (como o stb_image no AssetManager):
// declarações primeiro, implementação logo abaixo.
#define STB_VORBIS_HEADER_ONLY
#include <stb/stb_vorbis.c>
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#endif
#undef STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_IMPLEMENTATION
#include <stb/stb_vorbis.c>
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

#if defined(VYGO_PLATFORM_SDL3)
#include <SDL3/SDL.h>
#endif

namespace vygo::va
{

namespace
{
u32 RdU32(const u8* p)
{
    return static_cast<u32>(p[0]) | (static_cast<u32>(p[1]) << 8) |
           (static_cast<u32>(p[2]) << 16) | (static_cast<u32>(p[3]) << 24);
}
u64 RdU64(const u8* p)
{
    return static_cast<u64>(RdU32(p)) | (static_cast<u64>(RdU32(p + 4)) << 32);
}
} // namespace

// ------------------------------------------------------------- descodificação

bool AudioPreview::DecodeWav(const u8* d, usize n, Pcm* out,
                             std::string* outError)
{
    if (n < 12 || std::memcmp(d, "RIFF", 4) != 0 ||
        std::memcmp(d + 8, "WAVE", 4) != 0)
    {
        if (outError) *outError = "WAV inválido (sem RIFF/WAVE)";
        return false;
    }
    u32 fmtTag = 0, channels = 0, rate = 0, bits = 0;
    const u8* data = nullptr;
    usize dataLen = 0;
    usize off = 12;
    while (off + 8 <= n)
    {
        const u32 csize = RdU32(d + off + 4);
        const usize body = off + 8;
        const usize avail = (body + csize <= n) ? csize : (n - body);
        if (std::memcmp(d + off, "fmt ", 4) == 0 && avail >= 16)
        {
            fmtTag = static_cast<u32>(d[body]) |
                     (static_cast<u32>(d[body + 1]) << 8);
            channels = static_cast<u32>(d[body + 2]) |
                       (static_cast<u32>(d[body + 3]) << 8);
            rate = RdU32(d + body + 4);
            bits = static_cast<u32>(d[body + 14]) |
                   (static_cast<u32>(d[body + 15]) << 8);
        }
        else if (std::memcmp(d + off, "data", 4) == 0)
        {
            data = d + body;
            dataLen = avail;
        }
        if (csize == 0 || csize > n) break;
        off = body + csize + (csize & 1);
    }
    if ((fmtTag != 1 && fmtTag != 3) || data == nullptr || channels == 0 ||
        rate == 0 || bits == 0)
    {
        if (outError)
            *outError = "WAV sem chunks fmt/data PCM válidos (formato " +
                        std::to_string(fmtTag) + ", " + std::to_string(bits) +
                        " bits)";
        return false;
    }

    const usize bytesPerSample = bits / 8;
    const usize frames = dataLen / (bytesPerSample * channels);
    out->rate = rate;
    out->channels = channels;
    out->samples.assign(frames * channels, 0.0f);
    for (usize i = 0; i < out->samples.size(); ++i)
    {
        const u8* p = data + i * bytesPerSample;
        f32 v = 0.0f;
        if (fmtTag == 1) // PCM int
        {
            if (bits == 8) v = (static_cast<int>(p[0]) - 128) / 128.0f;
            else if (bits == 16)
                v = static_cast<f32>(
                        static_cast<i16>(static_cast<u16>(p[0]) |
                                         (static_cast<u16>(p[1]) << 8))) /
                    32768.0f;
            else if (bits == 24)
            {
                const i32 raw = static_cast<i32>(p[0]) |
                                (static_cast<i32>(p[1]) << 8) |
                                (static_cast<i32>(p[2] & 0x7F) << 16) |
                                (p[2] & 0x80 ? 0xFF000000 : 0);
                v = static_cast<f32>(raw) / 8388608.0f;
            }
            else if (bits == 32)
                v = static_cast<f32>(static_cast<i32>(RdU32(p))) /
                    2147483648.0f;
        }
        else // IEEE float
        {
            if (bits == 32)
            {
                const u32 u = RdU32(p);
                std::memcpy(&v, &u, 4);
            }
            else if (bits == 64)
            {
                const u64 u = RdU64(p);
                f64 v64 = 0.0;
                std::memcpy(&v64, &u, 8);
                v = static_cast<f32>(v64);
            }
        }
        out->samples[i] = v;
    }
    return true;
}

bool AudioPreview::DecodeOgg(const u8* d, usize n, Pcm* out,
                             std::string* outError)
{
    int err = 0;
    stb_vorbis* v = stb_vorbis_open_memory(d, static_cast<int>(n), &err,
                                           nullptr);
    if (v == nullptr)
    {
        if (outError)
            *outError = "OGG Vorbis ilegível (stb_vorbis erro " +
                        std::to_string(err) + ")";
        return false;
    }
    const stb_vorbis_info info = stb_vorbis_get_info(v);
    out->rate = static_cast<u32>(info.sample_rate);
    out->channels = static_cast<u32>(info.channels);
    out->samples.clear();
    constexpr int kBlock = 4096;
    std::vector<f32> block(static_cast<usize>(kBlock) * info.channels);
    for (;;)
    {
        const int got = stb_vorbis_get_samples_float_interleaved(
            v, kBlock, block.data(), info.channels);
        if (got <= 0) break;
        out->samples.insert(out->samples.end(), block.begin(),
                            block.begin() +
                                static_cast<isize>(got) * info.channels);
        if (got < kBlock) break; // fim do stream
    }
    stb_vorbis_close(v);
    if (out->samples.empty())
    {
        if (outError) *outError = "OGG Vorbis sem amostras";
        return false;
    }
    return true;
}

// ------------------------------------------------------------- dispositivo

#if defined(VYGO_PLATFORM_SDL3)

namespace
{
/// Estado partilhado com o callback da SDL (userdata) — struct simples
/// fora da classe: o callback (função livre) acede sem friends.
struct PreviewState
{
    std::vector<f32>* pcm = nullptr;
    std::atomic<usize>* cursor = nullptr;
    std::atomic<bool>* playing = nullptr;
    std::mutex* mu = nullptr;
    u32 channels = 1;
};

/// Callback da SDL AudioStream: alimenta com o PCM restante sob o
/// mutex; esgotado, marca fim (o stream segue com silêncio até ao
/// próximo Play/Stop — destruir aqui dentro seria ilegal).
void SDLCALL PreviewCallback(void* user, SDL_AudioStream* stream,
                             int additional, int /*total*/)
{
    auto* st = static_cast<PreviewState*>(user);
    if (st == nullptr || !st->playing->load()) return;
    std::lock_guard<std::mutex> lk(*st->mu);
    if (!st->playing->load()) return; // Stop ganhou a corrida

    int fed = 0;
    const u32 ch = st->channels > 0 ? st->channels : 1;
    while (fed < additional)
    {
        const usize total = st->pcm->size() / ch;
        const usize cursor = st->cursor->load();
        if (cursor >= total)
        {
            st->playing->store(false); // fim do ficheiro
            break;
        }
        const usize framesLeft = total - cursor;
        const isize wantFrames = (additional - fed) /
                                 static_cast<isize>(sizeof(f32) * ch);
        const usize n = std::min<usize>(
            framesLeft, wantFrames > 0 ? static_cast<usize>(wantFrames) : 1);
        const int bytes = SDL_PutAudioStreamData(
            stream, st->pcm->data() + cursor * ch,
            static_cast<int>(n * ch * sizeof(f32)));
        if (bytes <= 0) break;
        fed += bytes;
        st->cursor->store(cursor + n);
    }
}
} // namespace

struct AudioPreview::Impl
{
    SDL_AudioStream* stream = nullptr;
    PreviewState state;
};

AudioPreview& AudioPreview::Instance()
{
    static AudioPreview s;
    return s;
}

AudioPreview::~AudioPreview()
{
    Stop();
    delete m_impl;
}

void AudioPreview::Stop()
{
    // 1) sob o lock: sinalizar fim (callback em voo sai do lock-check)
    {
        std::lock_guard<std::mutex> lk(m_mu);
        m_playing = false;
    }
    // 2) FORA do lock: destruir o stream (espera o callback terminar —
    // segurá-lo aqui seria deadlock)
    if (m_impl != nullptr && m_impl->stream != nullptr)
    {
        SDL_DestroyAudioStream(m_impl->stream);
        m_impl->stream = nullptr;
    }
    // 3) limpar estado sem concorrência
    std::lock_guard<std::mutex> lk(m_mu);
    m_name.clear();
    m_cursorFrames = 0;
    m_pcm.clear();
    m_pcm.shrink_to_fit();
}

bool AudioPreview::Play(const std::string& absPath)
{
    Stop(); // uma reprodução de cada vez
    std::lock_guard<std::mutex> lk(m_mu);

    std::FILE* f = std::fopen(absPath.c_str(), "rb");
    if (f == nullptr)
    {
        m_lastError = "ficheiro não existe: " + absPath;
        return false;
    }
    std::vector<u8> bytes;
    {
        u8 buf[8192];
        usize got = 0;
        while ((got = static_cast<usize>(std::fread(buf, 1, sizeof(buf), f))) > 0)
            bytes.insert(bytes.end(), buf, buf + got);
        std::fclose(f);
    }
    Pcm pcm;
    std::string err;
    const bool isWav = bytes.size() >= 4 &&
                       std::memcmp(bytes.data(), "RIFF", 4) == 0;
    const bool ok = isWav ? DecodeWav(bytes.data(), bytes.size(), &pcm, &err)
                          : DecodeOgg(bytes.data(), bytes.size(), &pcm, &err);
    if (!ok)
    {
        m_lastError = err + " — " + absPath;
        return false;
    }
    m_rate = pcm.rate;
    m_channels = pcm.channels;
    m_pcm = std::move(pcm.samples);
    m_cursorFrames = 0;
    m_name = absPath;

    if (!SDL_WasInit(SDL_INIT_AUDIO))
        SDL_Init(SDL_INIT_AUDIO);

    if (m_impl == nullptr) m_impl = new Impl();
    // estado partilhado com o callback (userdata = Impl->state)
    m_impl->state.pcm = &m_pcm;
    m_impl->state.cursor = &m_cursorFrames;
    m_impl->state.playing = &m_playing;
    m_impl->state.mu = &m_mu;
    m_impl->state.channels = m_channels;

    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_F32;
    spec.channels = m_channels;
    spec.freq = static_cast<int>(m_rate);
    m_impl->stream = SDL_OpenAudioDeviceStream(
        SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, PreviewCallback,
        &m_impl->state);
    if (m_impl->stream == nullptr)
    {
        m_lastError = std::string("sem dispositivo de áudio (") +
                      (SDL_GetError() ? SDL_GetError() : "?") + ")";
        m_name.clear();
        m_pcm.clear();
        m_pcm.shrink_to_fit();
        std::fprintf(stderr, "[VYGO] áudio: %s\n", m_lastError.c_str());
        return false;
    }
    m_playing = true; // antes do resume: o callback já pode alimentar
    SDL_ResumeAudioStreamDevice(m_impl->stream);
    return true;
}

#else // sem SDL (headless/testes)

struct AudioPreview::Impl {};

AudioPreview& AudioPreview::Instance()
{
    static AudioPreview s;
    return s;
}

AudioPreview::~AudioPreview() { Stop(); }

void AudioPreview::Stop()
{
    m_playing = false;
    m_name.clear();
    m_cursorFrames = 0;
}

bool AudioPreview::Play(const std::string& absPath)
{
    (void)absPath;
    m_lastError = "build sem áudio (backend SDL3 indisponível)";
    return false;
}
#endif

} // namespace vygo::va
