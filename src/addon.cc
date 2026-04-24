#include <napi.h>
#include "audio_engine.h"

// Single global engine instance (one per process)
static AudioEngine g_engine;

// ── init() ───────────────────────────────────────────────────────────────────

Napi::Value Init(const Napi::CallbackInfo& info) {
    Napi::Env env = info.Env();
    try {
        bool ok = g_engine.init();
        return Napi::Boolean::New(env, ok);
    } catch (const std::exception& e) {
        throw Napi::Error::New(env, e.what());
    }
}

// ── load(filePath) → soundId ──────────────────────────────────────────────────

Napi::Value Load(const Napi::CallbackInfo& info) {
    Napi::Env env = info.Env();
    if (info.Length() < 1 || !info[0].IsString())
        throw Napi::TypeError::New(env, "audio-native: load(filePath: string) expected");
    try {
        std::string id = g_engine.load(info[0].As<Napi::String>().Utf8Value());
        return Napi::String::New(env, id);
    } catch (const std::exception& e) {
        throw Napi::Error::New(env, e.what());
    }
}

// ── play(soundId, options?) ───────────────────────────────────────────────────

Napi::Value Play(const Napi::CallbackInfo& info) {
    Napi::Env env = info.Env();
    if (info.Length() < 1 || !info[0].IsString())
        throw Napi::TypeError::New(env, "audio-native: play(soundId: string, options?) expected");

    std::string soundId = info[0].As<Napi::String>().Utf8Value();
    float volume = 1.0f;
    bool  loop   = false;

    if (info.Length() >= 2 && info[1].IsObject()) {
        Napi::Object opts = info[1].As<Napi::Object>();
        if (opts.Has("volume") && opts.Get("volume").IsNumber())
            volume = opts.Get("volume").As<Napi::Number>().FloatValue();
        if (opts.Has("loop") && opts.Get("loop").IsBoolean())
            loop = opts.Get("loop").As<Napi::Boolean>().Value();
    }

    try {
        g_engine.play(soundId, volume, loop);
    } catch (const std::exception& e) {
        throw Napi::Error::New(env, e.what());
    }
    return env.Undefined();
}

// ── stop(soundId) ────────────────────────────────────────────────────────────

Napi::Value Stop(const Napi::CallbackInfo& info) {
    Napi::Env env = info.Env();
    if (info.Length() < 1 || !info[0].IsString())
        throw Napi::TypeError::New(env, "audio-native: stop(soundId: string) expected");
    try {
        g_engine.stop(info[0].As<Napi::String>().Utf8Value());
    } catch (const std::exception& e) {
        throw Napi::Error::New(env, e.what());
    }
    return env.Undefined();
}

// ── unload(soundId) ──────────────────────────────────────────────────────────

Napi::Value Unload(const Napi::CallbackInfo& info) {
    Napi::Env env = info.Env();
    if (info.Length() < 1 || !info[0].IsString())
        throw Napi::TypeError::New(env, "audio-native: unload(soundId: string) expected");
    try {
        g_engine.unload(info[0].As<Napi::String>().Utf8Value());
    } catch (const std::exception& e) {
        throw Napi::Error::New(env, e.what());
    }
    return env.Undefined();
}

// ── setVolume(level) ─────────────────────────────────────────────────────────

Napi::Value SetVolume(const Napi::CallbackInfo& info) {
    Napi::Env env = info.Env();
    if (info.Length() < 1 || !info[0].IsNumber())
        throw Napi::TypeError::New(env, "audio-native: setVolume(level: number) expected");
    try {
        g_engine.setVolume(info[0].As<Napi::Number>().FloatValue());
    } catch (const std::exception& e) {
        throw Napi::Error::New(env, e.what());
    }
    return env.Undefined();
}

// ── destroy() ────────────────────────────────────────────────────────────────

Napi::Value Destroy(const Napi::CallbackInfo& info) {
    Napi::Env env = info.Env();
    try {
        g_engine.destroy();
    } catch (const std::exception& e) {
        throw Napi::Error::New(env, e.what());
    }
    return env.Undefined();
}

// ── Module registration ───────────────────────────────────────────────────────

Napi::Object RegisterModule(Napi::Env env, Napi::Object exports) {
    exports.Set("init",       Napi::Function::New(env, Init));
    exports.Set("load",       Napi::Function::New(env, Load));
    exports.Set("play",       Napi::Function::New(env, Play));
    exports.Set("stop",       Napi::Function::New(env, Stop));
    exports.Set("unload",     Napi::Function::New(env, Unload));
    exports.Set("setVolume",  Napi::Function::New(env, SetVolume));
    exports.Set("destroy",    Napi::Function::New(env, Destroy));
    return exports;
}

NODE_API_MODULE(audio_native, RegisterModule)
