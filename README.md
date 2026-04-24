# audio-native

A production-ready native Node.js addon for Electron that plays audio entirely in the main process with in-memory PCM caching for fast, repeated sound-effect playback.

- **Zero renderer involvement** — runs entirely in the main process
- **In-memory cache** — files are decoded to PCM once; subsequent `play()` calls have near-zero latency
- **Polyphonic** — multiple sounds play simultaneously
- **Cross-platform** — XAudio2 (Windows) · CoreAudio (macOS) · PulseAudio (Linux)
- **Format support** — WAV (PCM 16/24/32-bit) · MP3 (minimp3) · OGG (stb_vorbis)
- **No dynamic dependencies** — only OS-provided audio APIs; decoders are header-only

---

## Prerequisites

### Windows

| Requirement                | Notes                                        |
| -------------------------- | -------------------------------------------- |
| Visual Studio 2019+ (MSVC) | With "Desktop development with C++" workload |
| Windows 10 SDK             | Ships XAudio2 headers                        |
| Node.js 18+                | Includes npm                                 |
| Python 3                   | Required by node-gyp                         |

```powershell
npm install --global node-gyp windows-build-tools
```

### macOS

| Requirement | Notes                                        |
| ----------- | -------------------------------------------- |
| Xcode 13+   | Includes CoreAudio / AudioToolbox frameworks |
| Node.js 18+ |                                              |
| Python 3    |                                              |

```bash
xcode-select --install
npm install --global node-gyp
```

### Linux

| Requirement            | Notes                                                              |
| ---------------------- | ------------------------------------------------------------------ |
| GCC 9+ or Clang 10+    | C++17 required                                                     |
| PulseAudio dev headers | `libpulse-dev` (Ubuntu/Debian) or `pulseaudio-libs-devel` (Fedora) |
| Node.js 18+            |                                                                    |
| Python 3               |                                                                    |

```bash
# Ubuntu / Debian
sudo apt install -y libpulse-dev build-essential

# Fedora
sudo dnf install -y pulseaudio-libs-devel gcc-c++
```

---

## Install & Build

```bash
# 1. Install dependencies (node-addon-api)
npm install

# 2. Build the native addon
npm run build

# The compiled binary is placed at:
# build/Release/audio_native.node
```

For a debug build:

```bash
npm run build:debug
# build/Debug/audio_native.node
```

---

## API Documentation

### `audioNative.init() → boolean`

Initialises the platform audio engine. Call **once** at app startup before any other method.

```js
const audio = require("./audio-native");
audio.init();
```

Throws if the audio device cannot be opened.

---

### `audioNative.load(filePath: string) → string`

Reads and decodes an audio file into the in-memory PCM cache. Returns a unique **soundId**.

```js
const sndClick = audio.load("/absolute/path/to/click.wav");
const sndAlert = audio.load("/absolute/path/to/alert.mp3");
const sndMusic = audio.load("/absolute/path/to/ambient.ogg");
```

Supported formats: `.wav`, `.mp3`, `.ogg` (detected by extension with magic-byte fallback).  
Throws if the file is not found or the format is unsupported.

---

### `audioNative.play(soundId: string, options?: PlayOptions) → void`

Plays a cached sound. Returns **immediately** (non-blocking). Multiple calls create independent simultaneous voices (polyphony).

```js
// Default volume, no loop
audio.play(sndClick);

// Custom volume
audio.play(sndAlert, { volume: 0.8 });

// Looping
audio.play(sndMusic, { loop: true, volume: 0.4 });
```

**PlayOptions**

| Property | Type      | Default | Description                    |
| -------- | --------- | ------- | ------------------------------ |
| `volume` | `number`  | `1.0`   | Per-voice volume `[0.0 – 1.0]` |
| `loop`   | `boolean` | `false` | Repeat indefinitely            |

Throws if the engine is not initialised or the soundId is unknown.

---

### `audioNative.stop(soundId: string) → void`

Stops the most recently started playback instance for the given soundId.

```js
audio.stop(sndMusic);
```

---

### `audioNative.unload(soundId: string) → void`

Removes the PCM buffer for a soundId from the cache and frees its memory.

```js
audio.unload(sndClick);
```

---

### `audioNative.setVolume(level: number) → void`

Sets the **master** output volume. Affects all playing voices.

```js
audio.setVolume(0.5); // 50 %
audio.setVolume(0.0); // Mute
audio.setVolume(1.0); // Full (default)
```

---

### `audioNative.destroy() → void`

Stops all playback, releases all resources, and shuts down the audio engine.  
Call on application exit.

```js
audio.destroy();
```

---

## Electron Main Process Example

```js
// main.js
const { app, BrowserWindow } = require("electron");
const audio = require("./audio-native");
const path = require("path");

let sndClick, sndAlert, sndAmbient;

app.whenReady().then(() => {
  // 1. Initialise audio engine once
  audio.init();

  // 2. Pre-load all sound effects at startup
  sndClick = audio.load(path.join(__dirname, "assets/sounds/click.wav"));
  sndAlert = audio.load(path.join(__dirname, "assets/sounds/alert.mp3"));
  sndAmbient = audio.load(path.join(__dirname, "assets/sounds/ambient.ogg"));

  const win = new BrowserWindow({ width: 1280, height: 720 });
  win.loadFile("index.html");
});

// 3. Play from IPC (renderer sends ipcRenderer.send('play-sound', 'click'))
const { ipcMain } = require("electron");
ipcMain.on("play-sound", (_event, name) => {
  if (name === "click") audio.play(sndClick);
  if (name === "alert") audio.play(sndAlert, { volume: 0.8 });
});

// 4. Clean up on quit
app.on("before-quit", () => {
  audio.destroy();
});
```

---

## Project Structure

```
audio-native/
├── binding.gyp           ← node-gyp build config (Win/Mac/Linux)
├── package.json
├── index.js              ← Loads the .node binary with fallback
├── index.d.ts            ← TypeScript declarations
├── src/
│   ├── addon.cc          ← N-API entry point & JS bindings
│   ├── audio_engine.h    ← AudioEngine class declaration
│   ├── audio_engine.cc   ← Decoding (WAV/MP3/OGG) + cache + dispatch
│   ├── platform_audio.h  ← IPlatformAudio abstract interface
│   ├── win_audio.cc      ← XAudio2 implementation
│   ├── mac_audio.mm      ← CoreAudio implementation (Obj-C++)
│   └── linux_audio.cc    ← PulseAudio implementation
└── deps/
    ├── minimp3.h         ← Header-only MP3 decoder (lieff/minimp3)
    └── stb_vorbis.c      ← Header-only OGG decoder (nothings/stb)
```

---

## License

MIT
