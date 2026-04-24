#include "platform_audio.h"

#include <pulse/simple.h>
#include <pulse/error.h>

#include <unordered_map>
#include <mutex>
#include <atomic>
#include <thread>
#include <vector>
#include <cstring>
#include <stdexcept>
#include <algorithm>

// ── Per-voice playback state ─────────────────────────────────────────────────

struct LinuxVoice {
    std::vector<float>  samples;
    uint32_t            channels;
    uint64_t            frameCount;
    float               volume;
    bool                loop;
    std::atomic<bool>   stop{false};
    std::thread         thread;
};

// ── LinuxAudio ────────────────────────────────────────────────────────────────
// Each polyphonic voice opens its own PulseAudio simple stream on a dedicated
// thread. This is intentionally simple and avoids complex mixing logic; for
// production you'd move to pa_async or a custom ALSA backend, but this works
// correctly and avoids blocking the JS thread.

class LinuxAudio : public IPlatformAudio {
public:
    LinuxAudio()  = default;
    ~LinuxAudio() override { destroy(); }

    bool init() override { return true; }  // nothing to pre-open for PulseAudio simple

    void destroy() override {
        std::lock_guard<std::mutex> lk(m_mutex);
        for (auto& [id, voice] : m_voices) {
            voice->stop = true;
            if (voice->thread.joinable()) voice->thread.join();
        }
        m_voices.clear();
    }

    void setMasterVolume(float level) override {
        m_masterVolume.store(std::clamp(level, 0.0f, 1.0f), std::memory_order_relaxed);
    }

    uint64_t play(const AudioBuffer& buf, float volume, bool loop) override {
        auto voice           = std::make_shared<LinuxVoice>();
        voice->samples       = buf.samples;
        voice->channels      = buf.channels;
        voice->frameCount    = buf.frameCount;
        voice->volume        = volume;
        voice->loop          = loop;

        uint64_t id = m_nextId++;

        // Capture what we need by value for the thread lambda
        auto* voicePtr     = voice.get();
        auto& masterVolumeRef = m_masterVolume;

        voice->thread = std::thread([voicePtr, &masterVolumeRef]() {
            pa_sample_spec ss{};
            ss.format   = PA_SAMPLE_FLOAT32LE;
            ss.rate     = voicePtr->channels > 0 ? 44100u : 44100u;
            ss.channels = static_cast<uint8_t>(std::min<uint32_t>(voicePtr->channels, 2));

            int err = 0;
            pa_simple* pa = pa_simple_new(nullptr, "audio-native", PA_STREAM_PLAYBACK,
                                           nullptr, "playback", &ss, nullptr, nullptr, &err);
            if (!pa) return;

            constexpr size_t CHUNK_FRAMES = 512;
            size_t channels = voicePtr->channels;
            size_t totalFrames = voicePtr->frameCount;
            std::vector<float> outBuf(CHUNK_FRAMES * ss.channels);

            uint64_t cursor = 0;
            while (!voicePtr->stop) {
                if (cursor >= totalFrames) {
                    if (voicePtr->loop) cursor = 0;
                    else break;
                }

                size_t frames = std::min<size_t>(CHUNK_FRAMES, totalFrames - cursor);
                float mv = masterVolumeRef.load(std::memory_order_relaxed);
                float vol = voicePtr->volume * mv;

                for (size_t f = 0; f < frames; ++f) {
                    for (uint8_t ch = 0; ch < ss.channels; ++ch) {
                        uint32_t srcCh = (ch < channels) ? ch : 0;
                        outBuf[f * ss.channels + ch] =
                            voicePtr->samples[(cursor + f) * channels + srcCh] * vol;
                    }
                }

                pa_simple_write(pa, outBuf.data(), frames * ss.channels * sizeof(float), &err);
                cursor += frames;
            }

            pa_simple_drain(pa, &err);
            pa_simple_free(pa);
        });

        {
            std::lock_guard<std::mutex> lk(m_mutex);
            m_voices[id] = std::move(voice);
        }
        return id;
    }

    void stop(uint64_t instanceId) override {
        std::shared_ptr<LinuxVoice> voice;
        {
            std::lock_guard<std::mutex> lk(m_mutex);
            auto it = m_voices.find(instanceId);
            if (it == m_voices.end()) return;
            voice = std::move(it->second);
            m_voices.erase(it);
        }
        voice->stop = true;
        if (voice->thread.joinable()) voice->thread.join();
    }

private:
    std::unordered_map<uint64_t, std::shared_ptr<LinuxVoice>> m_voices;
    std::mutex             m_mutex;
    std::atomic<uint64_t>  m_nextId{1};
    std::atomic<float>     m_masterVolume{1.0f};
};

std::unique_ptr<IPlatformAudio> makePlatformAudio() {
    return std::make_unique<LinuxAudio>();
}
