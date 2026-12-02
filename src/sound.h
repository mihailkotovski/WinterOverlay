#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

class SoundEngine {
public:
    SoundEngine() = default;
    ~SoundEngine();

    SoundEngine(const SoundEngine&) = delete;
    SoundEngine& operator=(const SoundEngine&) = delete;

    void SetEnabled(bool enabled);
    bool IsEnabled() const { return m_enabled.load(std::memory_order_relaxed); }
    void Shutdown();

    void PlayIcicleSnap(float pitchScale = 1.0f);
    void PlayIcicleShatter(float pitchScale = 1.0f, float intensity = 1.0f);
    void PlaySnowBrush(float intensity = 0.6f);
    void PlayFireworkBurst(float pitchScale = 1.0f, float intensity = 1.0f);
    void PlaySnowBurst(float pitchScale = 1.0f, float intensity = 1.0f);

private:
    enum class Bank : size_t {
        IcicleSnap = 0,
        IcicleShatter = 1,
        SnowBrush = 2,
        FireworkBurst = 3,
        SnowBurst = 4,
        Count = 5
    };

    struct AudioClip {
        int sampleRate = 44100;
        int channels = 1;
        size_t frameCount = 0;
        std::vector<float> samples;
    };

    struct Voice {
        bool active = false;
        bool fadingOut = false;
        Bank bank = Bank::IcicleSnap;
        const AudioClip* clip = nullptr;
        double position = 0.0;
        double rate = 1.0;
        float gainL = 0.0f;
        float gainR = 0.0f;
        float fadeOutGain = 1.0f;
        uint32_t ageFrames = 0;
    };

    void EnsureClipsLoaded();
    bool LoadWavResource(uint32_t resourceId, AudioClip& outClip);
    const AudioClip* PickClip(Bank bank);
    void TriggerBank(Bank bank, float gain, float pitchScale, float panSpread);

    void StartAudioThread();
    void StopAudioThread();
    void AudioThreadMain();
    void MixBlock(int16_t* outStereo, int frameCount, std::vector<float>& mixL, std::vector<float>& mixR);
    void PushVoice(const Voice& v);

    std::atomic<bool> m_enabled{ false };
    std::atomic<bool> m_stopThread{ false };
    std::thread m_thread;

    bool m_clipsLoaded = false;
    std::array<std::vector<AudioClip>, static_cast<size_t>(Bank::Count)> m_banks;
    std::array<int, static_cast<size_t>(Bank::Count)> m_lastVariant{ -1, -1, -1, -1, -1 };

    std::mutex m_voiceMutex;
    std::vector<Voice> m_voices;
    uint32_t m_rngState = 0x5EED1234u;
    uint64_t m_lastSnapTickMs = 0;
    uint64_t m_lastShatterTickMs = 0;
    uint64_t m_lastBrushTickMs = 0;
    uint64_t m_lastClickTickMs = 0;
};
