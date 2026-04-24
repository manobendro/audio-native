#include "platform_audio.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wrl/client.h>

// XAudio2 headers – shipped with the Windows SDK
#include <xaudio2.h>
#pragma comment(lib, "ole32.lib")

#include <memory>
#include <unordered_map>
#include <mutex>
#include <atomic>
#include <stdexcept>
#include <algorithm>
#include <cstring>

// ── Voice completion callback ────────────────────────────────────────────────

class VoiceCallback : public IXAudio2VoiceCallback {
public:
    STDMETHOD_(void, OnBufferEnd)(void* pContext) override {
        // pContext carries the heap-allocated BYTE buffer; free it here
        delete[] static_cast<BYTE*>(pContext);
    }
    STDMETHOD_(void, OnStreamEnd)()                                  override {}
    STDMETHOD_(void, OnVoiceProcessingPassStart)(UINT32)             override {}
    STDMETHOD_(void, OnVoiceProcessingPassEnd)()                     override {}
    STDMETHOD_(void, OnBufferStart)(void*)                           override {}
    STDMETHOD_(void, OnLoopEnd)(void*)                               override {}
    STDMETHOD_(void, OnVoiceError)(void*, HRESULT)                   override {}
};

// ── WinAudio ─────────────────────────────────────────────────────────────────

class WinAudio : public IPlatformAudio {
public:
    WinAudio()  = default;
    ~WinAudio() override { destroy(); }

    bool init() override {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(hr) && hr != RPC_E_CHANGED_MODE)
            return false;

        hr = XAudio2Create(&m_xaudio, 0, XAUDIO2_DEFAULT_PROCESSOR);
        if (FAILED(hr)) return false;

        hr = m_xaudio->CreateMasteringVoice(&m_masterVoice);
        if (FAILED(hr)) return false;

        return true;
    }

    void destroy() override {
        std::lock_guard<std::mutex> lk(m_mutex);
        // Stop and destroy all source voices
        for (auto& [id, voice] : m_voices) {
            voice->Stop(0);
            voice->DestroyVoice();
        }
        m_voices.clear();

        if (m_masterVoice) { m_masterVoice->DestroyVoice(); m_masterVoice = nullptr; }
        if (m_xaudio)      { m_xaudio->Release();           m_xaudio      = nullptr; }
        CoUninitialize();
    }

    void setMasterVolume(float level) override {
        if (m_masterVoice) m_masterVoice->SetVolume(level);
    }

    uint64_t play(const AudioBuffer& buf, float volume, bool loop) override {
        if (!m_xaudio || !m_masterVoice) return 0;

        // Build WAVEFORMATEX for 32-bit float PCM
        WAVEFORMATEX wfx{};
        wfx.wFormatTag      = WAVE_FORMAT_IEEE_FLOAT;
        wfx.nChannels       = static_cast<WORD>(buf.channels);
        wfx.nSamplesPerSec  = static_cast<DWORD>(buf.sampleRate);
        wfx.wBitsPerSample  = 32;
        wfx.nBlockAlign     = static_cast<WORD>(buf.channels * 4);
        wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;

        IXAudio2SourceVoice* sourceVoice = nullptr;
        HRESULT hr = m_xaudio->CreateSourceVoice(&sourceVoice, &wfx,
                                                  0, XAUDIO2_DEFAULT_FREQ_RATIO,
                                                  &m_cb);
        if (FAILED(hr)) return 0;
        sourceVoice->SetVolume(volume);

        // Copy PCM into a heap buffer that we'll free in OnBufferEnd
        size_t byteSize = buf.samples.size() * sizeof(float);
        BYTE* pcmCopy   = new BYTE[byteSize];
        memcpy(pcmCopy, buf.samples.data(), byteSize);

        XAUDIO2_BUFFER xbuf{};
        xbuf.AudioBytes = static_cast<UINT32>(byteSize);
        xbuf.pAudioData = pcmCopy;
        xbuf.pContext   = pcmCopy; // freed in OnBufferEnd
        xbuf.Flags      = XAUDIO2_END_OF_STREAM;
        if (loop) xbuf.LoopCount = XAUDIO2_LOOP_INFINITE;

        hr = sourceVoice->SubmitSourceBuffer(&xbuf);
        if (FAILED(hr)) { delete[] pcmCopy; sourceVoice->DestroyVoice(); return 0; }

        hr = sourceVoice->Start(0);
        if (FAILED(hr)) { sourceVoice->DestroyVoice(); return 0; }

        uint64_t id = m_nextId++;
        {
            std::lock_guard<std::mutex> lk(m_mutex);
            m_voices[id] = sourceVoice;
        }
        return id;
    }

    void stop(uint64_t instanceId) override {
        std::lock_guard<std::mutex> lk(m_mutex);
        auto it = m_voices.find(instanceId);
        if (it == m_voices.end()) return;
        it->second->Stop(0);
        it->second->DestroyVoice();
        m_voices.erase(it);
    }

private:
    IXAudio2*               m_xaudio      = nullptr;
    IXAudio2MasteringVoice* m_masterVoice = nullptr;
    VoiceCallback           m_cb;

    std::unordered_map<uint64_t, IXAudio2SourceVoice*> m_voices;
    std::mutex              m_mutex;
    std::atomic<uint64_t>   m_nextId{1};
};

std::unique_ptr<IPlatformAudio> makePlatformAudio() {
    return std::make_unique<WinAudio>();
}
