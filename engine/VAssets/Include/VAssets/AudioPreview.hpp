// VYGO Engine — VAssets/AudioPreview.hpp
// Bloco 3: pré-audição de assets de áudio (OGG/WAV) no NÚCLEO — a SDL
// AudioStream corre em Android, Windows e Linux; as UIs (ImGui no
// desktop, Views no Android) só chamam Play/Stop. Descodificação: WAV
// (PCM 8/16/32-bit e float) e OGG Vorbis (stb_vorbis).

#pragma once

#include "VCore/Fundamental.hpp"

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace vygo::va
{

/// Pré-audição de um asset de áudio (uma reprodução de cada vez).
/// Singleton de processo: as duas UIs partilham o mesmo estado.
class AudioPreview
{
public:
    static AudioPreview& Instance();

    /// Descodifica e começa a reproduzir o ficheiro (caminho ABSOLUTO).
    /// Devolve false (com motivo em m_lastError) quando ilegível ou
    /// quando não há dispositivo de áudio (ex.: CI headless) — nunca
    /// crasheia.
    bool Play(const std::string& absPath);

    /// Para a reprodução actual (se houver).
    void Stop();

    [[nodiscard]] bool Playing() const { return m_playing; }
    /// Nome do ficheiro em reprodução ("" se nenhum).
    [[nodiscard]] const std::string& Name() const { return m_name; }
    [[nodiscard]] const std::string& LastError() const { return m_lastError; }

    // ------------------------------------------------------ descodificação
    /// PCM f32 interleaved + formato — usado pela pré-audição e pelos
    /// testes (sem dispositivo).
    struct Pcm
    {
        u32 rate = 0;
        u32 channels = 0;
        std::vector<f32> samples; // interleaved LRLR...
        [[nodiscard]] usize FrameCount() const
        {
            return channels > 0 ? samples.size() / channels : 0;
        }
    };

    [[nodiscard]] static bool DecodeWav(const u8* data, usize size, Pcm* out,
                                       std::string* outError);
    [[nodiscard]] static bool DecodeOgg(const u8* data, usize size, Pcm* out,
                                       std::string* outError);

private:
    AudioPreview() = default;
    ~AudioPreview(); // para o áudio e liberta o stream da SDL

    bool OpenDevice(u32 rate, u32 channels);

    std::mutex m_mu;
    std::vector<f32> m_pcm;            // interleaved f32
    std::atomic<usize> m_cursorFrames{0}; // posição de reprodução
    u32 m_rate = 0, m_channels = 0;
    std::atomic<bool> m_playing{false};
    std::string m_name;
    std::string m_lastError;

    struct Impl;                       // SDL_AudioStream* (fora do header)
    Impl* m_impl = nullptr;
};

} // namespace vygo::va
