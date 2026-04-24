#include "audio_engine.h"

#include <fstream>
#include <stdexcept>
#include <cstring>
#include <chrono>
#include <sstream>
#include <iomanip>
#include <random>
#include <algorithm>

// ── header-only decoders ────────────────────────────────────────────────────
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_FLOAT_OUTPUT
#include "minimp3.h"

// stb_vorbis needs these defines before the first include
#define STB_VORBIS_NO_STDIO
#include "stb_vorbis.c"

// makePlatformAudio() is defined in the platform-specific source file
// (win_audio.cc / mac_audio.mm / linux_audio.cc), compiled as a separate
// translation unit by node-gyp.  Declared in platform_audio.h.

// ── helpers ─────────────────────────────────────────────────────────────────

static std::vector<uint8_t> readFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f.is_open())
        throw std::runtime_error("audio-native: cannot open file: " + path);
    auto size = static_cast<std::streamsize>(f.tellg());
    f.seekg(0);
    std::vector<uint8_t> buf(static_cast<size_t>(size));
    if (!f.read(reinterpret_cast<char*>(buf.data()), size))
        throw std::runtime_error("audio-native: read error: " + path);
    return buf;
}

// ── AudioEngine ─────────────────────────────────────────────────────────────

AudioEngine::AudioEngine() = default;
AudioEngine::~AudioEngine() { destroy(); }

bool AudioEngine::init() {
    std::lock_guard<std::mutex> lk(m_mutex);
    if (m_initialized) return true;
    m_platform = makePlatformAudio();
    if (!m_platform->init()) return false;
    m_initialized = true;
    return true;
}

void AudioEngine::destroy() {
    std::lock_guard<std::mutex> lk(m_mutex);
    if (!m_initialized) return;
    m_platform->destroy();
    m_platform.reset();
    m_cache.clear();
    m_playingInstances.clear();
    m_initialized = false;
}

void AudioEngine::setVolume(float level) {
    std::lock_guard<std::mutex> lk(m_mutex);
    if (!m_initialized) throw std::runtime_error("audio-native: engine not initialized");
    level = std::clamp(level, 0.0f, 1.0f);
    m_platform->setMasterVolume(level);
}

std::string AudioEngine::load(const std::string& filePath) {
    auto buf = decodeFile(filePath);
    auto id  = generateId();
    std::lock_guard<std::mutex> lk(m_mutex);
    m_cache[id] = std::move(buf);
    return id;
}

void AudioEngine::unload(const std::string& soundId) {
    std::lock_guard<std::mutex> lk(m_mutex);
    m_cache.erase(soundId);
    m_playingInstances.erase(soundId);
}

void AudioEngine::play(const std::string& soundId, float volume, bool loop) {
    std::lock_guard<std::mutex> lk(m_mutex);
    if (!m_initialized) throw std::runtime_error("audio-native: engine not initialized");
    auto it = m_cache.find(soundId);
    if (it == m_cache.end())
        throw std::runtime_error("audio-native: soundId not found in cache: " + soundId);
    volume = std::clamp(volume, 0.0f, 1.0f);
    uint64_t instanceId = m_platform->play(it->second, volume, loop);
    if (instanceId) m_playingInstances[soundId] = instanceId;
}

void AudioEngine::stop(const std::string& soundId) {
    std::lock_guard<std::mutex> lk(m_mutex);
    auto it = m_playingInstances.find(soundId);
    if (it == m_playingInstances.end()) return;
    m_platform->stop(it->second);
    m_playingInstances.erase(it);
}

// ── Decode dispatch ─────────────────────────────────────────────────────────

static std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), ::tolower);
    return s;
}

AudioBuffer AudioEngine::decodeFile(const std::string& path) {
    auto data = readFile(path);
    // Determine format by extension
    auto dot = path.rfind('.');
    std::string ext = (dot != std::string::npos) ? toLower(path.substr(dot)) : "";
    if (ext == ".wav")  return decodeWav(data);
    if (ext == ".mp3")  return decodeMp3(data);
    if (ext == ".ogg")  return decodeOgg(data);
    // Fallback: sniff magic bytes
    if (data.size() >= 4 && data[0]=='R' && data[1]=='I' && data[2]=='F' && data[3]=='F')
        return decodeWav(data);
    if (data.size() >= 3 && data[0]==0xFF && (data[1]&0xE0)==0xE0)
        return decodeMp3(data);
    if (data.size() >= 4 && data[0]=='O' && data[1]=='g' && data[2]=='g' && data[3]=='S')
        return decodeOgg(data);
    throw std::runtime_error("audio-native: unsupported audio format: " + path);
}

// ── WAV decoder ─────────────────────────────────────────────────────────────
// Supports PCM-16 and PCM-32 RIFF/WAV

AudioBuffer AudioEngine::decodeWav(const std::vector<uint8_t>& data) {
    if (data.size() < 44)
        throw std::runtime_error("audio-native: WAV file too small");

    auto read16 = [&](size_t off) -> uint16_t {
        return static_cast<uint16_t>(data[off] | (data[off+1] << 8));
    };
    auto read32 = [&](size_t off) -> uint32_t {
        return static_cast<uint32_t>(data[off] | (data[off+1]<<8) |
                                     (data[off+2]<<16) | (data[off+3]<<24));
    };

    // RIFF header
    if (!(data[0]=='R'&&data[1]=='I'&&data[2]=='F'&&data[3]=='F'))
        throw std::runtime_error("audio-native: not a RIFF file");
    if (!(data[8]=='W'&&data[9]=='A'&&data[10]=='V'&&data[11]=='E'))
        throw std::runtime_error("audio-native: not a WAVE file");

    // Find fmt  and data chunks
    size_t pos = 12;
    uint16_t audioFmt=0, channels=0, bitsPerSample=0;
    uint32_t sampleRate=0;
    const uint8_t* pcmData = nullptr;
    uint32_t pcmSize = 0;

    while (pos + 8 <= data.size()) {
        char id[5] = {};
        memcpy(id, &data[pos], 4);
        uint32_t chunkSize = read32(pos+4);
        pos += 8;
        if (strcmp(id, "fmt ") == 0 && chunkSize >= 16) {
            audioFmt      = read16(pos);
            channels      = read16(pos+2);
            sampleRate    = read32(pos+4);
            bitsPerSample = read16(pos+14);
        } else if (strcmp(id, "data") == 0) {
            pcmData = &data[pos];
            pcmSize = static_cast<uint32_t>(std::min<size_t>(chunkSize, data.size()-pos));
        }
        pos += chunkSize + (chunkSize & 1); // word-align
        if (pcmData && sampleRate) break;
    }

    if (!pcmData || !sampleRate)
        throw std::runtime_error("audio-native: malformed WAV (missing fmt/data chunks)");
    if (audioFmt != 1 && audioFmt != 3)
        throw std::runtime_error("audio-native: WAV: only PCM (format 1/3) supported");

    AudioBuffer out;
    out.sampleRate = sampleRate;
    out.channels   = channels;

    if (audioFmt == 1 && bitsPerSample == 16) {
        size_t sampleCount = pcmSize / 2;
        out.samples.resize(sampleCount);
        const int16_t* s16 = reinterpret_cast<const int16_t*>(pcmData);
        for (size_t i = 0; i < sampleCount; ++i)
            out.samples[i] = s16[i] / 32768.0f;
    } else if (audioFmt == 1 && bitsPerSample == 24) {
        size_t sampleCount = pcmSize / 3;
        out.samples.resize(sampleCount);
        for (size_t i = 0; i < sampleCount; ++i) {
            int32_t v = (pcmData[i*3+2] << 16) | (pcmData[i*3+1] << 8) | pcmData[i*3];
            if (v & 0x800000) v |= 0xFF000000; // sign extend
            out.samples[i] = v / 8388608.0f;
        }
    } else if (audioFmt == 1 && bitsPerSample == 32) {
        size_t sampleCount = pcmSize / 4;
        out.samples.resize(sampleCount);
        const int32_t* s32 = reinterpret_cast<const int32_t*>(pcmData);
        for (size_t i = 0; i < sampleCount; ++i)
            out.samples[i] = s32[i] / 2147483648.0f;
    } else if (audioFmt == 3 && bitsPerSample == 32) {
        size_t sampleCount = pcmSize / 4;
        out.samples.resize(sampleCount);
        memcpy(out.samples.data(), pcmData, pcmSize);
    } else {
        throw std::runtime_error("audio-native: WAV: unsupported bit depth");
    }

    out.frameCount = out.samples.size() / std::max<uint32_t>(channels, 1);
    return out;
}

// ── MP3 decoder (minimp3) ────────────────────────────────────────────────────

AudioBuffer AudioEngine::decodeMp3(const std::vector<uint8_t>& data) {
    mp3dec_t dec;
    mp3dec_init(&dec);

    AudioBuffer out;
    out.sampleRate = 0;
    out.channels   = 0;

    mp3dec_frame_info_t info{};
    float frameBuf[MINIMP3_MAX_SAMPLES_PER_FRAME];
    size_t offset = 0;

    while (offset < data.size()) {
        int samples = mp3dec_decode_frame(&dec,
                                          data.data() + offset,
                                          static_cast<int>(data.size() - offset),
                                          frameBuf,
                                          &info);
        if (info.frame_bytes == 0) break;
        offset += static_cast<size_t>(info.frame_bytes);
        if (samples > 0) {
            if (out.sampleRate == 0) {
                out.sampleRate = static_cast<uint32_t>(info.hz);
                out.channels   = static_cast<uint32_t>(info.channels);
            }
            out.samples.insert(out.samples.end(), frameBuf, frameBuf + samples * info.channels);
        }
    }

    if (out.sampleRate == 0)
        throw std::runtime_error("audio-native: failed to decode MP3");

    out.frameCount = out.samples.size() / std::max<uint32_t>(out.channels, 1);
    return out;
}

// ── OGG decoder (stb_vorbis) ─────────────────────────────────────────────────

AudioBuffer AudioEngine::decodeOgg(const std::vector<uint8_t>& data) {
    int error = 0;
    stb_vorbis* v = stb_vorbis_open_memory(data.data(),
                                            static_cast<int>(data.size()),
                                            &error, nullptr);
    if (!v)
        throw std::runtime_error("audio-native: failed to open OGG stream (error " +
                                  std::to_string(error) + ")");

    stb_vorbis_info info = stb_vorbis_get_info(v);
    int totalSamples = stb_vorbis_stream_length_in_samples(v);

    AudioBuffer out;
    out.sampleRate = static_cast<uint32_t>(info.sample_rate);
    out.channels   = static_cast<uint32_t>(info.channels);
    out.samples.resize(static_cast<size_t>(totalSamples) * info.channels);

    int decoded = stb_vorbis_get_samples_float_interleaved(v, info.channels,
                                                            out.samples.data(),
                                                            static_cast<int>(out.samples.size()));
    stb_vorbis_close(v);

    out.frameCount = static_cast<uint64_t>(decoded);
    out.samples.resize(static_cast<size_t>(decoded) * info.channels);
    return out;
}

// ── ID generator ─────────────────────────────────────────────────────────────

std::string AudioEngine::generateId() {
    static std::mt19937_64 rng{std::random_device{}()};
    static std::uniform_int_distribution<uint64_t> dist;
    uint64_t a = dist(rng), b = dist(rng);
    std::ostringstream ss;
    ss << std::hex << std::setfill('0')
       << std::setw(16) << a
       << std::setw(16) << b;
    return ss.str();
}
