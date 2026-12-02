#include "sound.h"
#include "resource.h"

#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

constexpr int kSampleRate = 44100;
constexpr int kBlockFrames = 1024;
constexpr int kNumBuffers = 4;
constexpr size_t kMaxVoices = 24;
constexpr float kHalfPi = 1.57079632679f;
constexpr float kSqrt2 = 1.41421356237f;
constexpr float kStealFadeStep = 1.0f / 441.0f; // ~10ms click-free voice-steal fade-out

float NextRandSigned(uint32_t& state) {
    uint32_t x = state ? state : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state = x;
    return (static_cast<float>(x & 0x00FFFFFFu) / static_cast<float>(0x00800000u)) - 1.0f;
}

uint32_t NextRandU32(uint32_t& state) {
    uint32_t x = state ? state : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state = x;
    return x;
}

uint16_t ReadU16LE(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t ReadU32LE(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

}

SoundEngine::~SoundEngine() {
    Shutdown();
}

bool SoundEngine::LoadWavResource(uint32_t resourceId, AudioClip& outClip) {
    HMODULE hMod = GetModuleHandleW(nullptr);
    HRSRC hRes = FindResourceW(hMod, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
    if (!hRes) return false;

    const DWORD resSize = SizeofResource(hMod, hRes);
    if (resSize < 44) return false;

    HGLOBAL hMem = LoadResource(hMod, hRes);
    if (!hMem) return false;

    const auto* data = static_cast<const uint8_t*>(LockResource(hMem));
    if (!data) return false;

    if (std::memcmp(data, "RIFF", 4) != 0 || std::memcmp(data + 8, "WAVE", 4) != 0) {
        return false;
    }

    bool hasFmt = false;
    uint16_t audioFmt = 0;
    uint16_t channels = 0;
    uint32_t sampleRate = 0;
    uint16_t bitsPerSample = 0;

    const uint8_t* pcmBytes = nullptr;
    uint32_t pcmByteSize = 0;

    size_t pos = 12;
    while (pos + 8 <= static_cast<size_t>(resSize)) {
        const uint8_t* chunkId = data + pos;
        const uint32_t chunkSize = ReadU32LE(data + pos + 4);
        pos += 8;
        if (pos + chunkSize > static_cast<size_t>(resSize)) {
            break;
        }

        if (std::memcmp(chunkId, "fmt ", 4) == 0 && chunkSize >= 16) {
            audioFmt = ReadU16LE(data + pos + 0);
            channels = ReadU16LE(data + pos + 2);
            sampleRate = ReadU32LE(data + pos + 4);
            bitsPerSample = ReadU16LE(data + pos + 14);
            hasFmt = true;
        } else if (std::memcmp(chunkId, "data", 4) == 0) {
            pcmBytes = data + pos;
            pcmByteSize = chunkSize;
        }

        pos += static_cast<size_t>(chunkSize) + (chunkSize & 1u);
    }

    if (!hasFmt || !pcmBytes || pcmByteSize == 0) return false;
    if (audioFmt != 1 || bitsPerSample != 16) return false;
    if ((channels != 1 && channels != 2) || sampleRate == 0) return false;

    const size_t totalSamples = static_cast<size_t>(pcmByteSize) / sizeof(int16_t);
    const size_t frameCount = totalSamples / static_cast<size_t>(channels);
    if (frameCount == 0) return false;

    outClip.sampleRate = static_cast<int>(sampleRate);
    outClip.channels = static_cast<int>(channels);
    outClip.frameCount = frameCount;
    outClip.samples.resize(frameCount * static_cast<size_t>(channels));

    constexpr float kInv32768 = 1.0f / 32768.0f;
    for (size_t i = 0; i < outClip.samples.size(); ++i) {
        int16_t s = static_cast<int16_t>(ReadU16LE(pcmBytes + i * 2));
        outClip.samples[i] = static_cast<float>(s) * kInv32768;
    }
    return true;
}

void SoundEngine::EnsureClipsLoaded() {
    if (m_clipsLoaded) return;
    m_clipsLoaded = true;

    struct BankDef {
        Bank bank;
        uint32_t ids[3];
    };
    static constexpr BankDef kDefs[] = {
        { Bank::IcicleSnap,    { IDR_SFX_ICICLE_SNAP_1,    IDR_SFX_ICICLE_SNAP_2,    IDR_SFX_ICICLE_SNAP_3    } },
        { Bank::IcicleShatter, { IDR_SFX_ICICLE_SHATTER_1, IDR_SFX_ICICLE_SHATTER_2, IDR_SFX_ICICLE_SHATTER_3 } },
        { Bank::SnowBrush,     { IDR_SFX_SNOW_BRUSH_1,     IDR_SFX_SNOW_BRUSH_2,     IDR_SFX_SNOW_BRUSH_3     } },
        { Bank::FireworkBurst, { IDR_SFX_FIREWORK_BURST_1, IDR_SFX_FIREWORK_BURST_2, IDR_SFX_FIREWORK_BURST_3 } },
        { Bank::SnowBurst,     { IDR_SFX_SNOW_BURST_1,     IDR_SFX_SNOW_BURST_2,     IDR_SFX_SNOW_BURST_3     } },
    };

    for (const auto& def : kDefs) {
        auto& bankVec = m_banks[static_cast<size_t>(def.bank)];
        bankVec.reserve(3);
        for (uint32_t resId : def.ids) {
            AudioClip clip;
            if (LoadWavResource(resId, clip)) {
                bankVec.push_back(std::move(clip));
            }
        }
    }
}

void SoundEngine::SetEnabled(bool enabled) {
    bool prev = m_enabled.exchange(enabled);
    if (enabled && !prev) {
        EnsureClipsLoaded();
        StartAudioThread();
    } else if (!enabled && prev) {
        StopAudioThread();
    }
}

void SoundEngine::Shutdown() {
    m_enabled.store(false);
    StopAudioThread();
}

void SoundEngine::StartAudioThread() {
    StopAudioThread();
    m_stopThread.store(false);
    m_thread = std::thread([this]() { AudioThreadMain(); });
}

void SoundEngine::StopAudioThread() {
    m_stopThread.store(true);
    if (m_thread.joinable()) {
        m_thread.join();
    }
    std::lock_guard<std::mutex> lock(m_voiceMutex);
    m_voices.clear();
}

void SoundEngine::PushVoice(const Voice& v) {
    static constexpr int kBankPolyLimit[static_cast<size_t>(Bank::Count)] = {
        4, // IcicleSnap
        4, // IcicleShatter
        2, // SnowBrush
        4, // FireworkBurst
        4  // SnowBurst
    };

    std::lock_guard<std::mutex> lock(m_voiceMutex);

    // Softly fade out the oldest active voice in the same bank if bank polyphony is full
    const int limit = kBankPolyLimit[static_cast<size_t>(v.bank)];
    int bankCount = 0;
    int oldestInBank = -1;
    uint32_t oldestAge = 0;
    for (size_t i = 0; i < m_voices.size(); ++i) {
        const auto& slot = m_voices[i];
        if (slot.active && !slot.fadingOut && slot.bank == v.bank) {
            ++bankCount;
            if (oldestInBank < 0 || slot.ageFrames >= oldestAge) {
                oldestAge = slot.ageFrames;
                oldestInBank = static_cast<int>(i);
            }
        }
    }
    if (bankCount >= limit && oldestInBank >= 0) {
        m_voices[static_cast<size_t>(oldestInBank)].fadingOut = true;
    }

    for (auto& slot : m_voices) {
        if (!slot.active) {
            slot = v;
            return;
        }
    }
    if (m_voices.size() < kMaxVoices) {
        m_voices.push_back(v);
    } else {
        size_t bestIdx = 0;
        uint32_t bestScore = 0;
        for (size_t i = 0; i < m_voices.size(); ++i) {
            // Prefer replacing a voice that is already fading out, otherwise the oldest voice
            uint32_t score = m_voices[i].ageFrames + (m_voices[i].fadingOut ? 10'000'000u : 0u);
            if (score >= bestScore) {
                bestScore = score;
                bestIdx = i;
            }
        }
        m_voices[bestIdx] = v;
    }
}

const SoundEngine::AudioClip* SoundEngine::PickClip(Bank bank) {
    const size_t bi = static_cast<size_t>(bank);
    const auto& list = m_banks[bi];
    if (list.empty()) return nullptr;
    if (list.size() == 1) return &list[0];

    int idx = static_cast<int>(NextRandU32(m_rngState) % static_cast<uint32_t>(list.size()));
    if (idx == m_lastVariant[bi]) {
        idx = (idx + 1 + static_cast<int>(NextRandU32(m_rngState) % static_cast<uint32_t>(list.size() - 1)))
              % static_cast<int>(list.size());
    }
    m_lastVariant[bi] = idx;
    return &list[static_cast<size_t>(idx)];
}

void SoundEngine::TriggerBank(Bank bank, float gain, float pitchScale, float panSpread) {
    const AudioClip* clip = PickClip(bank);
    if (!clip || clip->frameCount == 0) return;

    // Gentle acoustic pitch shift so real recordings vary naturally without artifacts
    const float pitchMod = 1.0f + std::clamp((pitchScale - 1.0f) * 0.18f, -0.10f, 0.12f);
    const float jitter = 1.0f + NextRandSigned(m_rngState) * 0.025f;
    const double rate = (static_cast<double>(clip->sampleRate) / static_cast<double>(kSampleRate)) *
                        static_cast<double>(std::clamp(pitchMod * jitter, 0.88f, 1.15f));

    const float pan = std::clamp(NextRandSigned(m_rngState) * panSpread, -0.35f, 0.35f);
    const float theta = (pan + 1.0f) * 0.5f * kHalfPi;
    const float panL = std::cos(theta) * kSqrt2;
    const float panR = std::sin(theta) * kSqrt2;

    Voice v{};
    v.active = true;
    v.fadingOut = false;
    v.bank = bank;
    v.clip = clip;
    v.position = 0.0;
    v.rate = rate;
    v.gainL = gain * panL;
    v.gainR = gain * panR;
    v.fadeOutGain = 1.0f;
    v.ageFrames = 0;
    PushVoice(v);
}

void SoundEngine::PlayIcicleSnap(float pitchScale) {
    if (!m_enabled.load(std::memory_order_relaxed)) return;

    const uint64_t now = GetTickCount64();
    if (now - m_lastSnapTickMs < 40) return;
    m_lastSnapTickMs = now;

    TriggerBank(Bank::IcicleSnap, 0.25f, pitchScale, 0.22f);
}

void SoundEngine::PlayIcicleShatter(float pitchScale, float intensity) {
    if (!m_enabled.load(std::memory_order_relaxed)) return;

    const uint64_t now = GetTickCount64();
    if (now - m_lastShatterTickMs < 55) return;
    m_lastShatterTickMs = now;

    const float amp = std::clamp(intensity, 0.45f, 1.15f);
    TriggerBank(Bank::IcicleShatter, 0.26f * amp, pitchScale, 0.18f);
}

void SoundEngine::PlaySnowBrush(float intensity) {
    if (!m_enabled.load(std::memory_order_relaxed)) return;

    const uint64_t now = GetTickCount64();
    if (now - m_lastBrushTickMs < 185) return;
    m_lastBrushTickMs = now;

    const float amp = std::clamp(intensity, 0.30f, 1.0f);
    TriggerBank(Bank::SnowBrush, 0.21f * amp, 1.0f, 0.18f);
}

void SoundEngine::PlayFireworkBurst(float pitchScale, float intensity) {
    if (!m_enabled.load(std::memory_order_relaxed)) return;

    const uint64_t now = GetTickCount64();
    if (now - m_lastClickTickMs < 75) return;
    m_lastClickTickMs = now;

    const float amp = std::clamp(intensity, 0.55f, 1.10f);
    TriggerBank(Bank::FireworkBurst, 0.24f * amp, pitchScale, 0.16f);
}

void SoundEngine::PlaySnowBurst(float pitchScale, float intensity) {
    if (!m_enabled.load(std::memory_order_relaxed)) return;

    const uint64_t now = GetTickCount64();
    if (now - m_lastClickTickMs < 75) return;
    m_lastClickTickMs = now;

    const float amp = std::clamp(intensity, 0.55f, 1.10f);
    TriggerBank(Bank::SnowBurst, 0.23f * amp, pitchScale, 0.14f);
}

void SoundEngine::MixBlock(
    int16_t* outStereo,
    int frameCount,
    std::vector<float>& mixL,
    std::vector<float>& mixR
) {
    std::memset(outStereo, 0, static_cast<size_t>(frameCount) * 2 * sizeof(int16_t));

    std::lock_guard<std::mutex> lock(m_voiceMutex);
    bool anyActive = false;
    for (const auto& v : m_voices) {
        if (v.active && v.clip) {
            anyActive = true;
            break;
        }
    }
    if (!anyActive) return;

    std::fill(mixL.begin(), mixL.end(), 0.0f);
    std::fill(mixR.begin(), mixR.end(), 0.0f);

    for (auto& v : m_voices) {
        if (!v.active || !v.clip) continue;
        const AudioClip& clip = *v.clip;
        const size_t maxFrame = clip.frameCount;
        const int ch = clip.channels;
        const float* src = clip.samples.data();

        for (int n = 0; n < frameCount; ++n) {
            const size_t idx0 = static_cast<size_t>(v.position);
            if (idx0 >= maxFrame) {
                v.active = false;
                break;
            }
            const size_t idx1 = std::min(idx0 + 1, maxFrame - 1);
            const float frac = static_cast<float>(v.position - static_cast<double>(idx0));

            // Smooth 1.5ms start ramp + optional 10ms soft voice-steal fade-out
            const float startEnv = (v.ageFrames < 64u)
                ? (static_cast<float>(v.ageFrames) / 64.0f)
                : 1.0f;
            float env = startEnv;
            if (v.fadingOut) {
                v.fadeOutGain -= kStealFadeStep;
                if (v.fadeOutGain <= 0.0f) {
                    v.active = false;
                    break;
                }
                env *= v.fadeOutGain;
            }

            float sL = 0.0f;
            float sR = 0.0f;
            if (ch == 2) {
                const float l0 = src[idx0 * 2 + 0];
                const float r0 = src[idx0 * 2 + 1];
                const float l1 = src[idx1 * 2 + 0];
                const float r1 = src[idx1 * 2 + 1];
                sL = (l0 + (l1 - l0) * frac) * v.gainL * env;
                sR = (r0 + (r1 - r0) * frac) * v.gainR * env;
            } else {
                const float m0 = src[idx0];
                const float m1 = src[idx1];
                const float m = (m0 + (m1 - m0) * frac) * env;
                sL = m * v.gainL;
                sR = m * v.gainR;
            }

            mixL[static_cast<size_t>(n)] += sL;
            mixR[static_cast<size_t>(n)] += sR;

            v.position += v.rate;
            ++v.ageFrames;
        }
    }

    for (int n = 0; n < frameCount; ++n) {
        const float l = std::tanh(mixL[static_cast<size_t>(n)] * 0.92f) * 30000.0f;
        const float r = std::tanh(mixR[static_cast<size_t>(n)] * 0.92f) * 30000.0f;
        outStereo[n * 2 + 0] = static_cast<int16_t>(std::clamp(l, -32767.0f, 32767.0f));
        outStereo[n * 2 + 1] = static_cast<int16_t>(std::clamp(r, -32767.0f, 32767.0f));
    }
}

void SoundEngine::AudioThreadMain() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);

    WAVEFORMATEX wfx{};
    wfx.wFormatTag = WAVE_FORMAT_PCM;
    wfx.nChannels = 2;
    wfx.nSamplesPerSec = kSampleRate;
    wfx.wBitsPerSample = 16;
    wfx.nBlockAlign = (wfx.nChannels * wfx.wBitsPerSample) / 8;
    wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;

    HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!ev) return;

    HWAVEOUT hWaveOut = nullptr;
    if (waveOutOpen(&hWaveOut, WAVE_MAPPER, &wfx, reinterpret_cast<DWORD_PTR>(ev), 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        CloseHandle(ev);
        return;
    }

    std::vector<int16_t> pcm[kNumBuffers];
    WAVEHDR hdrs[kNumBuffers]{};
    for (int i = 0; i < kNumBuffers; ++i) {
        pcm[i].assign(static_cast<size_t>(kBlockFrames) * 2, 0);
        hdrs[i].lpData = reinterpret_cast<LPSTR>(pcm[i].data());
        hdrs[i].dwBufferLength = static_cast<DWORD>(pcm[i].size() * sizeof(int16_t));
        waveOutPrepareHeader(hWaveOut, &hdrs[i], sizeof(WAVEHDR));
        waveOutWrite(hWaveOut, &hdrs[i], sizeof(WAVEHDR));
    }

    std::vector<float> mixL(static_cast<size_t>(kBlockFrames), 0.0f);
    std::vector<float> mixR(static_cast<size_t>(kBlockFrames), 0.0f);
    int nextBuf = 0;

    while (!m_stopThread.load(std::memory_order_relaxed)) {
        WaitForSingleObject(ev, 25);
        if (m_stopThread.load(std::memory_order_relaxed)) break;

        for (int n = 0; n < kNumBuffers; ++n) {
            if ((hdrs[nextBuf].dwFlags & WHDR_DONE) == 0) {
                break;
            }
            MixBlock(pcm[nextBuf].data(), kBlockFrames, mixL, mixR);
            waveOutWrite(hWaveOut, &hdrs[nextBuf], sizeof(WAVEHDR));
            nextBuf = (nextBuf + 1) % kNumBuffers;
        }
    }

    waveOutReset(hWaveOut);
    for (int i = 0; i < kNumBuffers; ++i) {
        waveOutUnprepareHeader(hWaveOut, &hdrs[i], sizeof(WAVEHDR));
    }
    waveOutClose(hWaveOut);
    CloseHandle(ev);
}
