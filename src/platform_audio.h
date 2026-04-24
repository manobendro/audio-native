#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Raw PCM buffer stored in memory after decoding
struct AudioBuffer {
    std::vector<float>  samples;      // Interleaved float PCM [-1.0, 1.0]
    uint32_t            sampleRate;
    uint32_t            channels;
    uint64_t            frameCount;
};

// Abstract interface every platform backend must implement
class IPlatformAudio {
public:
    virtual ~IPlatformAudio() = default;

    // One-time initialisation of the audio device/engine
    virtual bool init() = 0;

    // Tear down; called on app exit
    virtual void destroy() = 0;

    // Set master volume [0.0 – 1.0]
    virtual void setMasterVolume(float level) = 0;

    // Submit PCM for playback; returns a playback instance id (0 = failure)
    // volume [0.0-1.0], loop = repeat indefinitely
    virtual uint64_t play(const AudioBuffer& buf, float volume, bool loop) = 0;

    // Stop a playing instance by its playback id
    virtual void stop(uint64_t instanceId) = 0;
};

#include <memory>
// Factory — implemented in the platform-specific compilation unit.
// audio_engine.cc calls this; the linker resolves it from win_audio.cc /
// mac_audio.mm / linux_audio.cc depending on the platform.
std::unique_ptr<IPlatformAudio> makePlatformAudio();
