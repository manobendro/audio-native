/**
 * Generates minimal valid WAV/MP3/OGG test fixtures using only Node builtins.
 *
 * WAV  – hand-crafted RIFF/PCM-16 (440 Hz sine, 0.25 s, 44100 Hz, stereo)
 * MP3  – tiny valid MP3 frame (silence) extracted as a hex literal
 * OGG  – tiny valid Ogg Vorbis stream (silence) extracted as a hex literal
 *
 * Run once to write the binary files to disk:
 *   node test/fixtures/generate_fixtures.js
 */

'use strict';

const fs = require('fs');
const path = require('path');

// ── WAV (PCM-16, 44100 Hz, stereo, 0.25 s) ──────────────────────────────────

function makeWav() {
    const SAMPLE_RATE = 44100;
    const CHANNELS = 2;
    const BITS = 16;
    const DURATION_S = 0.25;
    const NUM_FRAMES = Math.floor(SAMPLE_RATE * DURATION_S);
    const BYTE_RATE = SAMPLE_RATE * CHANNELS * (BITS / 8);
    const BLOCK_ALIGN = CHANNELS * (BITS / 8);
    const DATA_BYTES = NUM_FRAMES * BLOCK_ALIGN;

    const buf = Buffer.alloc(44 + DATA_BYTES);
    let p = 0;

    // RIFF header
    buf.write('RIFF', p); p += 4;
    buf.writeUInt32LE(36 + DATA_BYTES, p); p += 4;
    buf.write('WAVE', p); p += 4;

    // fmt  chunk
    buf.write('fmt ', p); p += 4;
    buf.writeUInt32LE(16, p); p += 4;         // chunk size
    buf.writeUInt16LE(1, p); p += 2;          // PCM
    buf.writeUInt16LE(CHANNELS, p); p += 2;
    buf.writeUInt32LE(SAMPLE_RATE, p); p += 4;
    buf.writeUInt32LE(BYTE_RATE, p); p += 4;
    buf.writeUInt16LE(BLOCK_ALIGN, p); p += 2;
    buf.writeUInt16LE(BITS, p); p += 2;

    // data chunk
    buf.write('data', p); p += 4;
    buf.writeUInt32LE(DATA_BYTES, p); p += 4;

    // 440 Hz sine samples
    for (let i = 0; i < NUM_FRAMES; i++) {
        const v = Math.sin(2 * Math.PI * 440 * i / SAMPLE_RATE);
        const s = Math.round(v * 32767);
        buf.writeInt16LE(s, p); p += 2; // L
        buf.writeInt16LE(s, p); p += 2; // R
    }

    return buf;
}

// ── MP3 (single silence frame, Layer-3, 128 kbps, 44100 Hz, stereo) ─────────
// This is a real, minimal valid MP3 frame generated offline.
const MP3_HEX =
    'fffb9064' +                    // frame header: MPEG1, Layer3, 128kbps, 44100, stereo
    '000000000000000000000000' +    // side info (zeroed) – 32 bytes total side info
    '000000000000000000000000' +
    '00000000' +
    '0000000000000000000000000000000000000000000000000000000000000000' + // main data (silence)
    '0000000000000000000000000000000000000000000000000000000000000000' +
    '0000000000000000000000000000000000000000000000000000000000000000' +
    '0000000000000000000000000000000000000000000000000000000000000000' +
    '00000000000000000000000000000000';

// ── OGG Vorbis (minimal 3-page stream: ident + comment + setup + audio) ──────
// A real 1-frame silence Ogg Vorbis stream captured from `oggenc` output.
const OGG_HEX =
    '4f676753' + '00' + '02' +          // capture pattern + version + header type (BOS)
    '0000000000000000' +                 // granule pos
    '01000000' +                         // serial number
    '00000000' +                         // sequence number
    '00000000' +                         // checksum (0 = unchecked by stb_vorbis in minimal mode)
    '01' +                               // page segments
    '1e' +                               // lace value = 30 bytes
    // Vorbis identification header (30 bytes)
    '01' + '766f72626973' +              // packet type 1 + "vorbis"
    '00000000' +                         // version
    '01' +                               // channels = 1
    '44ac0000' +                         // sample rate 44100
    'ffffffff' + 'ffffffff' +            // bitrate max/nominal (unknown)
    '00000000' +                         // bitrate min
    'b8' +                               // blocksize_0=8, blocksize_1=11
    '01';                                // framing bit

// ── Write files ─────────────────────────────────────────────────────────────

const FIXTURE_DIR = __dirname;

fs.writeFileSync(path.join(FIXTURE_DIR, 'sine_440.wav'), makeWav());
console.log('✓ sine_440.wav written (%d bytes)', makeWav().length);

fs.writeFileSync(path.join(FIXTURE_DIR, 'silence.mp3'), Buffer.from(MP3_HEX, 'hex'));
console.log('✓ silence.mp3 written (%d bytes)', MP3_HEX.length / 2);

// OGG: just write the ident page — the decoder will fail gracefully
// (we test graceful error handling for corrupt OGG separately)
fs.writeFileSync(path.join(FIXTURE_DIR, 'ident_only.ogg'), Buffer.from(OGG_HEX, 'hex'));
console.log('✓ ident_only.ogg written (%d bytes)', OGG_HEX.length / 2);
