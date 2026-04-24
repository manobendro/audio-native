'use strict';

const path = require('path');

let native;
try {
    // Standard node-gyp output path
    native = require(path.join(__dirname, 'build', 'Release', 'audio_native.node'));
} catch (primaryErr) {
    try {
        // Debug build fallback
        native = require(path.join(__dirname, 'build', 'Debug', 'audio_native.node'));
    } catch (debugErr) {
        throw new Error(
            `audio-native: failed to load native addon.\n` +
            `  Release error: ${primaryErr.message}\n` +
            `  Debug error:   ${debugErr.message}\n` +
            `  Make sure you ran: npm run build`
        );
    }
}

module.exports = native;
