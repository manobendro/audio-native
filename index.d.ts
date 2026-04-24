/**
 * audio-native — Native Node.js audio addon for Electron main process.
 * Supports WAV, MP3, OGG with in-memory PCM caching and polyphonic playback.
 */
declare module "audio-native" {
  /**
   * Options passed to `play()`.
   */
  export interface PlayOptions {
    /** Playback volume in the range [0.0, 1.0]. Default: 1.0 */
    volume?: number;
    /** Whether the sound should loop indefinitely. Default: false */
    loop?: boolean;
  }

  /**
   * Initialise the native audio engine.
   * Must be called once before any other method.
   * @returns `true` on success.
   * @throws {Error} if the audio device cannot be opened.
   */
  export function init(): boolean;

  /**
   * Decode an audio file and store it in the in-memory PCM cache.
   * Supported formats: WAV, MP3, OGG.
   *
   * @param filePath Absolute path to the audio file.
   * @returns A unique `soundId` string that identifies this cached buffer.
   * @throws {Error} if the file cannot be read or the format is unsupported.
   */
  export function load(filePath: string): string;

  /**
   * Play a previously loaded sound.
   * Returns immediately (non-blocking).
   *
   * @param soundId The id returned by `load()`.
   * @param options Optional volume and loop settings.
   * @throws {Error} if the engine is not initialised or the soundId is unknown.
   */
  export function play(soundId: string, options?: PlayOptions): void;

  /**
   * Stop a currently playing sound instance.
   *
   * @param soundId The id returned by `load()`.
   */
  export function stop(soundId: string): void;

  /**
   * Remove a sound from the in-memory cache and release its resources.
   *
   * @param soundId The id returned by `load()`.
   */
  export function unload(soundId: string): void;

  /**
   * Set the master output volume.
   *
   * @param level Volume in the range [0.0, 1.0].
   * @throws {Error} if the engine is not initialised.
   */
  export function setVolume(level: number): void;

  /**
   * Shut down the audio engine and free all resources.
   * Should be called when the application is about to exit.
   */
  export function destroy(): void;
}
