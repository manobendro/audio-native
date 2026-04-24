#pragma once

#include "platform_audio.h"
#include <string>
#include <unordered_map>
#include <mutex>
#include <memory>
#include <cstdint>

class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();

    // Lifecycle
    bool        init();
    void        destroy();

    // Cache management
    std::string load(const std::string& filePath);
    void        unload(const std::string& soundId);

    // Playback
    void        play(const std::string& soundId, float volume, bool loop);
    void        stop(const std::string& soundId);

    // Volume
    void        setVolume(float level);

private:
    std::unique_ptr<IPlatformAudio>                       m_platform;
    std::unordered_map<std::string, AudioBuffer>          m_cache;
    std::unordered_map<std::string, uint64_t>             m_playingInstances;
    std::mutex                                             m_mutex;
    bool                                                   m_initialized{false};

    static AudioBuffer decodeFile(const std::string& path);
    static AudioBuffer decodeWav(const std::vector<uint8_t>& data);
    static AudioBuffer decodeMp3(const std::vector<uint8_t>& data);
    static AudioBuffer decodeOgg(const std::vector<uint8_t>& data);

    static std::string generateId();
};
