#import <Foundation/Foundation.h>
#import <AudioToolbox/AudioToolbox.h>
#import <CoreAudio/CoreAudio.h>

#include "platform_audio.h"

#include <unordered_map>
#include <mutex>
#include <atomic>
#include <stdexcept>
#include <cstring>
#include <vector>
#include <algorithm>

// ── Per-voice render state ────────────────────────────────────────────────────

struct VoiceState {
    std::vector<float> samples;
    uint32_t           channels;
    uint64_t           frameCount;
    float              volume;
    bool               loop;
    std::atomic<uint64_t> cursor{0};   // in frames
    std::atomic<bool>  active{true};
};

// ── CoreAudio render callback ─────────────────────────────────────────────────

static OSStatus renderCallback(void*                       inRefCon,
                                AudioUnitRenderActionFlags* /*ioActionFlags*/,
                                const AudioTimeStamp*       /*inTimeStamp*/,
                                UInt32                      /*inBusNumber*/,
                                UInt32                      inNumberFrames,
                                AudioBufferList*            ioData)
{
    VoiceState* vs = static_cast<VoiceState*>(inRefCon);

    for (UInt32 ch = 0; ch < ioData->mNumberBuffers; ++ch) {
        float* out   = static_cast<float*>(ioData->mBuffers[ch].mData);
        UInt32 frames = inNumberFrames;

        if (!vs->active) {
            memset(out, 0, frames * sizeof(float));
            continue;
        }

        uint64_t cursor = vs->cursor.load(std::memory_order_relaxed);
        uint32_t vsChannels = vs->channels;

        for (UInt32 f = 0; f < frames; ++f) {
            if (cursor >= vs->frameCount) {
                if (vs->loop) cursor = 0;
                else { vs->active = false; out[f] = 0.0f; continue; }
            }
            // Pick the channel or use channel 0 if mono
            uint32_t srcCh = (ch < vsChannels) ? ch : 0;
            out[f] = vs->samples[cursor * vsChannels + srcCh] * vs->volume;
            ++cursor;
        }
        vs->cursor.store(cursor, std::memory_order_relaxed);
    }
    return noErr;
}

// ── MacAudio ─────────────────────────────────────────────────────────────────

class MacAudio : public IPlatformAudio {
public:
    MacAudio()  = default;
    ~MacAudio() override { destroy(); }

    bool init() override {
        // Find default output device
        AudioObjectPropertyAddress addr{
            kAudioHardwarePropertyDefaultOutputDevice,
            kAudioObjectPropertyScopeGlobal,
            kAudioObjectPropertyElementMain
        };
        UInt32 size = sizeof(AudioDeviceID);
        AudioDeviceID deviceId = kAudioObjectUnknown;
        if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &addr, 0, nullptr,
                                       &size, &deviceId) != noErr)
            return false;

        // Build an AudioUnit from the device
        AudioComponentDescription desc{};
        desc.componentType          = kAudioUnitType_Output;
        desc.componentSubType       = kAudioUnitSubType_DefaultOutput;
        desc.componentManufacturer  = kAudioUnitManufacturer_Apple;

        AudioComponent comp = AudioComponentFindNext(nullptr, &desc);
        if (!comp) return false;

        if (AudioComponentInstanceNew(comp, &m_audioUnit) != noErr) return false;

        // Set output format: 32-bit float, non-interleaved, stereo, 44100
        AudioStreamBasicDescription fmt{};
        fmt.mSampleRate       = 44100.0;
        fmt.mFormatID         = kAudioFormatLinearPCM;
        fmt.mFormatFlags      = kAudioFormatFlagsNativeFloatPacked |
                                 kAudioFormatFlagIsNonInterleaved;
        fmt.mBitsPerChannel   = 32;
        fmt.mChannelsPerFrame = 2;
        fmt.mFramesPerPacket  = 1;
        fmt.mBytesPerPacket   = 4;
        fmt.mBytesPerFrame    = 4;

        AudioUnitSetProperty(m_audioUnit,
                              kAudioUnitProperty_StreamFormat,
                              kAudioUnitScope_Input, 0,
                              &fmt, sizeof(fmt));

        // Install mixer render callback (we mix all active voices)
        AURenderCallbackStruct cb{mixerCallback, this};
        AudioUnitSetProperty(m_audioUnit,
                              kAudioUnitProperty_SetRenderCallback,
                              kAudioUnitScope_Input, 0,
                              &cb, sizeof(cb));

        AudioUnitInitialize(m_audioUnit);
        AudioOutputUnitStart(m_audioUnit);
        return true;
    }

    void destroy() override {
        std::lock_guard<std::mutex> lk(m_mutex);
        if (m_audioUnit) {
            AudioOutputUnitStop(m_audioUnit);
            AudioUnitUninitialize(m_audioUnit);
            AudioComponentInstanceDispose(m_audioUnit);
            m_audioUnit = nullptr;
        }
        m_voices.clear();
    }

    void setMasterVolume(float level) override {
        m_masterVolume.store(level, std::memory_order_relaxed);
    }

    uint64_t play(const AudioBuffer& buf, float volume, bool loop) override {
        auto vs           = std::make_shared<VoiceState>();
        vs->samples       = buf.samples;
        vs->channels      = buf.channels;
        vs->frameCount    = buf.frameCount;
        vs->volume        = volume;
        vs->loop          = loop;
        vs->cursor        = 0;
        vs->active        = true;

        uint64_t id = m_nextId++;
        std::lock_guard<std::mutex> lk(m_mutex);
        m_voices[id] = std::move(vs);
        return id;
    }

    void stop(uint64_t instanceId) override {
        std::lock_guard<std::mutex> lk(m_mutex);
        auto it = m_voices.find(instanceId);
        if (it != m_voices.end()) {
            it->second->active = false;
            m_voices.erase(it);
        }
    }

private:
    AudioUnit              m_audioUnit  = nullptr;
    std::atomic<float>     m_masterVolume{1.0f};
    std::unordered_map<uint64_t, std::shared_ptr<VoiceState>> m_voices;
    std::mutex             m_mutex;
    std::atomic<uint64_t>  m_nextId{1};

    // Mixer: sums all active voices into the output buffers
    static OSStatus mixerCallback(void*                       inRefCon,
                                   AudioUnitRenderActionFlags* /*flags*/,
                                   const AudioTimeStamp*       /*ts*/,
                                   UInt32                      /*bus*/,
                                   UInt32                      nFrames,
                                   AudioBufferList*            ioData)
    {
        MacAudio* self = static_cast<MacAudio*>(inRefCon);
        float mv = self->m_masterVolume.load(std::memory_order_relaxed);

        // Zero output
        for (UInt32 ch = 0; ch < ioData->mNumberBuffers; ++ch)
            memset(ioData->mBuffers[ch].mData, 0, nFrames * sizeof(float));

        std::lock_guard<std::mutex> lk(self->m_mutex);
        std::vector<uint64_t> toRemove;

        for (auto& [id, vs] : self->m_voices) {
            if (!vs->active) { toRemove.push_back(id); continue; }

            uint64_t cursor = vs->cursor.load(std::memory_order_relaxed);

            for (UInt32 f = 0; f < nFrames; ++f) {
                if (cursor >= vs->frameCount) {
                    if (vs->loop) cursor = 0;
                    else { vs->active = false; break; }
                }
                for (UInt32 ch = 0; ch < ioData->mNumberBuffers && ch < 2; ++ch) {
                    float* out   = static_cast<float*>(ioData->mBuffers[ch].mData);
                    uint32_t srcCh = (ch < vs->channels) ? ch : 0;
                    out[f] += vs->samples[cursor * vs->channels + srcCh] * vs->volume * mv;
                }
                ++cursor;
            }
            vs->cursor.store(cursor, std::memory_order_relaxed);
            if (!vs->active) toRemove.push_back(id);
        }

        for (auto id : toRemove) self->m_voices.erase(id);
        return noErr;
    }
};

// ── Factory ───────────────────────────────────────────────────────────────────

std::unique_ptr<IPlatformAudio> makePlatformAudio() {
    return std::make_unique<MacAudio>();
}
