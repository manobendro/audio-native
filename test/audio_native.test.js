'use strict';

/**
 * audio-native test suite — uses Node's built-in test runner (node:test).
 *
 * Run:  node --test test/audio_native.test.js
 *   or: npm test
 */

const { test, describe, before, after, beforeEach } = require('node:test');
const assert = require('node:assert/strict');
const path = require('node:path');
const fs = require('node:fs');
const os = require('node:os');

// ── Load the addon ────────────────────────────────────────────────────────────

let audio;
try {
    audio = require('../index.js');
} catch (err) {
    console.error('FATAL: Could not load addon. Run `npm run build` first.\n', err.message);
    process.exit(1);
}

// ── Helpers ───────────────────────────────────────────────────────────────────

const FIXTURE_DIR = path.join(__dirname, 'fixtures');
const WAV_FILE = path.join(FIXTURE_DIR, 'sine_440.wav');

/** Generate a minimal valid 44-byte WAV (1 frame silence, mono, 44100) */
function makeTmpWav(options = {}) {
    const { sampleRate = 44100, channels = 1, durationMs = 50, freq = 440 } = options;
    const numFrames = Math.floor(sampleRate * durationMs / 1000);
    const dataBytes = numFrames * channels * 2;
    const buf = Buffer.alloc(44 + dataBytes);
    let p = 0;

    buf.write('RIFF', p); p += 4;
    buf.writeUInt32LE(36 + dataBytes, p); p += 4;
    buf.write('WAVE', p); p += 4;
    buf.write('fmt ', p); p += 4;
    buf.writeUInt32LE(16, p); p += 4;
    buf.writeUInt16LE(1, p); p += 2;              // PCM
    buf.writeUInt16LE(channels, p); p += 2;
    buf.writeUInt32LE(sampleRate, p); p += 4;
    buf.writeUInt32LE(sampleRate * channels * 2, p); p += 4;
    buf.writeUInt16LE(channels * 2, p); p += 2;
    buf.writeUInt16LE(16, p); p += 2;
    buf.write('data', p); p += 4;
    buf.writeUInt32LE(dataBytes, p); p += 4;

    for (let i = 0; i < numFrames; i++) {
        const v = Math.sin(2 * Math.PI * freq * i / sampleRate);
        const s = Math.round(v * 32767);
        for (let ch = 0; ch < channels; ch++) {
            buf.writeInt16LE(s, p); p += 2;
        }
    }

    const tmp = path.join(os.tmpdir(), `audio_native_test_${Date.now()}_${Math.random().toString(36).slice(2)}.wav`);
    fs.writeFileSync(tmp, buf);
    return tmp;
}

/** Sleep for ms milliseconds */
const sleep = ms => new Promise(r => setTimeout(r, ms));

// ── Test state ────────────────────────────────────────────────────────────────

const tmpFiles = [];   // track temp files for cleanup

// ═══════════════════════════════════════════════════════════════════════════════
// 1. MODULE SHAPE
// ═══════════════════════════════════════════════════════════════════════════════

describe('Module shape', () => {
    test('exports the expected API surface', () => {
        const expected = ['init', 'load', 'play', 'stop', 'unload', 'setVolume', 'destroy'];
        for (const fn of expected) {
            assert.strictEqual(typeof audio[fn], 'function', `audio.${fn} should be a function`);
        }
    });
});

// ═══════════════════════════════════════════════════════════════════════════════
// 2. LIFECYCLE — init / destroy
// ═══════════════════════════════════════════════════════════════════════════════

describe('Lifecycle', () => {
    after(() => { try { audio.destroy(); } catch { } });

    test('init() returns true', () => {
        const result = audio.init();
        assert.strictEqual(result, true);
    });

    test('init() is idempotent (safe to call twice)', () => {
        assert.doesNotThrow(() => audio.init());
    });

    test('setVolume(0.5) does not throw after init', () => {
        assert.doesNotThrow(() => audio.setVolume(0.5));
    });

    test('setVolume clamps values > 1.0 gracefully', () => {
        assert.doesNotThrow(() => audio.setVolume(2.0));
    });

    test('setVolume clamps values < 0.0 gracefully', () => {
        assert.doesNotThrow(() => audio.setVolume(-1.0));
    });

    test('destroy() does not throw', () => {
        assert.doesNotThrow(() => audio.destroy());
    });

    test('destroy() is idempotent (safe to call twice)', () => {
        assert.doesNotThrow(() => audio.destroy());
    });
});

// ═══════════════════════════════════════════════════════════════════════════════
// 3. WAV LOADING & CACHE
// ═══════════════════════════════════════════════════════════════════════════════

describe('WAV loading', () => {
    before(() => audio.init());
    after(() => audio.destroy());

    test('load() returns a non-empty string soundId', () => {
        const tmp = makeTmpWav();
        tmpFiles.push(tmp);
        const id = audio.load(tmp);
        assert.strictEqual(typeof id, 'string');
        assert.ok(id.length > 0, 'soundId should not be empty');
    });

    test('each load() call returns a unique soundId', () => {
        const tmp1 = makeTmpWav();
        const tmp2 = makeTmpWav();
        tmpFiles.push(tmp1, tmp2);
        const id1 = audio.load(tmp1);
        const id2 = audio.load(tmp2);
        assert.notStrictEqual(id1, id2);
    });

    test('loading the same file twice returns different soundIds', () => {
        const tmp = makeTmpWav();
        tmpFiles.push(tmp);
        const id1 = audio.load(tmp);
        const id2 = audio.load(tmp);
        assert.notStrictEqual(id1, id2);
    });

    test('load() handles mono WAV (1 channel)', () => {
        const tmp = makeTmpWav({ channels: 1 });
        tmpFiles.push(tmp);
        assert.doesNotThrow(() => audio.load(tmp));
    });

    test('load() handles stereo WAV (2 channels)', () => {
        const tmp = makeTmpWav({ channels: 2 });
        tmpFiles.push(tmp);
        assert.doesNotThrow(() => audio.load(tmp));
    });

    test('load() handles 22050 Hz WAV', () => {
        const tmp = makeTmpWav({ sampleRate: 22050 });
        tmpFiles.push(tmp);
        assert.doesNotThrow(() => audio.load(tmp));
    });
});

// ═══════════════════════════════════════════════════════════════════════════════
// 4. PLAY / STOP
// ═══════════════════════════════════════════════════════════════════════════════

describe('Playback', () => {
    let soundId;

    before(() => {
        audio.init();
        const tmp = makeTmpWav({ durationMs: 200 });
        tmpFiles.push(tmp);
        soundId = audio.load(tmp);
    });
    after(() => audio.destroy());

    test('play() returns immediately (non-blocking)', () => {
        const start = Date.now();
        audio.play(soundId);
        const elapsed = Date.now() - start;
        assert.ok(elapsed < 50, `play() blocked for ${elapsed}ms — should be near-instant`);
    });

    test('play() with volume option does not throw', () => {
        assert.doesNotThrow(() => audio.play(soundId, { volume: 0.5 }));
    });

    test('play() with loop option does not throw', () => {
        // Start a looping sound — we'll stop it immediately
        assert.doesNotThrow(() => audio.play(soundId, { loop: true, volume: 0.1 }));
        audio.stop(soundId);
    });

    test('play() with volume=0 does not throw', () => {
        assert.doesNotThrow(() => audio.play(soundId, { volume: 0 }));
    });

    test('play() with volume=1 does not throw', () => {
        assert.doesNotThrow(() => audio.play(soundId, { volume: 1 }));
    });

    test('polyphony: play() same sound multiple times without error', () => {
        assert.doesNotThrow(() => {
            audio.play(soundId, { volume: 0.3 });
            audio.play(soundId, { volume: 0.3 });
            audio.play(soundId, { volume: 0.3 });
        });
    });

    test('stop() on a playing soundId does not throw', () => {
        audio.play(soundId, { loop: true });
        assert.doesNotThrow(() => audio.stop(soundId));
    });

    test('stop() on a non-playing soundId is a no-op (no throw)', () => {
        assert.doesNotThrow(() => audio.stop(soundId));
    });
});

// ═══════════════════════════════════════════════════════════════════════════════
// 5. UNLOAD
// ═══════════════════════════════════════════════════════════════════════════════

describe('Unload', () => {
    before(() => audio.init());
    after(() => audio.destroy());

    test('unload() removes soundId from cache — subsequent play() throws', () => {
        const tmp = makeTmpWav();
        tmpFiles.push(tmp);
        const id = audio.load(tmp);
        audio.unload(id);
        assert.throws(() => audio.play(id), /soundId not found/i);
    });

    test('unload() on unknown id is a no-op (no throw)', () => {
        assert.doesNotThrow(() => audio.unload('nonexistent-id-12345'));
    });

    test('can reload the same file after unloading', () => {
        const tmp = makeTmpWav();
        tmpFiles.push(tmp);
        const id1 = audio.load(tmp);
        audio.unload(id1);
        const id2 = audio.load(tmp);
        assert.ok(id2.length > 0);
        assert.doesNotThrow(() => audio.play(id2, { volume: 0 }));
    });
});

// ═══════════════════════════════════════════════════════════════════════════════
// 6. ERROR HANDLING
// ═══════════════════════════════════════════════════════════════════════════════

describe('Error handling', () => {
    before(() => audio.init());
    after(() => audio.destroy());

    test('load() throws on non-existent file', () => {
        assert.throws(
            () => audio.load('/no/such/file_that_does_not_exist.wav'),
            /cannot open file|no such file|not found/i
        );
    });

    test('load() throws on unsupported extension', () => {
        const tmp = path.join(os.tmpdir(), `audio_test_${Date.now()}.xyz`);
        fs.writeFileSync(tmp, Buffer.alloc(64));
        tmpFiles.push(tmp);
        assert.throws(() => audio.load(tmp), /unsupported/i);
    });

    test('load() throws if a valid-extension file contains corrupt data', () => {
        const tmp = path.join(os.tmpdir(), `audio_test_${Date.now()}_corrupt.wav`);
        fs.writeFileSync(tmp, Buffer.from('this is not wav data at all!!!'));
        tmpFiles.push(tmp);
        assert.throws(() => audio.load(tmp));
    });

    test('play() throws when given an unknown soundId', () => {
        assert.throws(
            () => audio.play('does-not-exist'),
            /soundId not found/i
        );
    });

    test('play() throws with wrong argument type (number instead of string)', () => {
        assert.throws(() => audio.play(42));
    });

    test('load() throws with wrong argument type (number instead of string)', () => {
        assert.throws(() => audio.load(99));
    });

    test('setVolume() throws with wrong argument type (string instead of number)', () => {
        assert.throws(() => audio.setVolume('loud'));
    });
});

// ═══════════════════════════════════════════════════════════════════════════════
// 7. VOLUME CONTROL
// ═══════════════════════════════════════════════════════════════════════════════

describe('Volume control', () => {
    before(() => audio.init());
    after(() => audio.destroy());

    const VALID_LEVELS = [0, 0.0, 0.25, 0.5, 0.75, 1.0, 1];
    for (const level of VALID_LEVELS) {
        test(`setVolume(${level}) does not throw`, () => {
            assert.doesNotThrow(() => audio.setVolume(level));
        });
    }
});

// ═══════════════════════════════════════════════════════════════════════════════
// 8. FIXTURE FILE TESTS (if WAV fixture exists)
// ═══════════════════════════════════════════════════════════════════════════════

describe('Fixture file tests', () => {
    before(() => audio.init());
    after(() => audio.destroy());

    test('WAV fixture: load → play → stop cycle', () => {
        if (!fs.existsSync(WAV_FILE)) {
            // Generate the fixture on-the-fly
            const tmp = makeTmpWav({ durationMs: 100 });
            tmpFiles.push(tmp);
            fs.copyFileSync(tmp, WAV_FILE);
        }
        const id = audio.load(WAV_FILE);
        audio.play(id, { volume: 0.5 });
        audio.stop(id);
        audio.unload(id);
    });
});

// ═══════════════════════════════════════════════════════════════════════════════
// CLEANUP
// ═══════════════════════════════════════════════════════════════════════════════

process.on('exit', () => {
    for (const f of tmpFiles) {
        try { fs.unlinkSync(f); } catch { }
    }
});
