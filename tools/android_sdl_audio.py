"""SDL's Android sound, for a long path such as Bluetooth (docs/SOUND_TIMING.md).

Applied to the downloaded SDL in the build cache, like the receiver fix in
build_android.py. SDL leaves the stream Android's default buffer: 180 ms on one
phone's Bluetooth. This starts from a third of it, that device's period, and
adds a sixth only when Android reports that it ran dry. (The burst Android
reports is no guide: with a callback it is the size of SDL's own block.) It also times SDL's own stream and
publishes what it finds as SDL global properties for sound_timing.c.
"""
MARK='/* snesrecomp: long-path buffer */'

FUNCS=[('SDL_PROC_UNUSED(aaudio_result_t, AAudioStream_setBufferSizeInFrames','SDL_PROC(aaudio_result_t, AAudioStream_setBufferSizeInFrames'),
    ('SDL_PROC_UNUSED(int32_t, AAudioStream_getBufferSizeInFrames','SDL_PROC(int32_t, AAudioStream_getBufferSizeInFrames'),
    ('SDL_PROC_UNUSED(int32_t, AAudioStream_getFramesPerBurst','SDL_PROC(int32_t, AAudioStream_getFramesPerBurst'),
    ('SDL_PROC_UNUSED(int32_t, AAudioStream_getXRunCount','SDL_PROC(int32_t, AAudioStream_getXRunCount'),
    ('SDL_PROC_UNUSED(aaudio_performance_mode_t, AAudioStream_getPerformanceMode','SDL_PROC(aaudio_performance_mode_t, AAudioStream_getPerformanceMode'),
    ('SDL_PROC_UNUSED(int64_t, AAudioStream_getFramesWritten','SDL_PROC(int64_t, AAudioStream_getFramesWritten')]

SOURCE=[('''    SDL_AtomicInt error_callback_triggered;
};
''','''    SDL_AtomicInt error_callback_triggered;
    '''+MARK+'''
    bool long_path;
    int burst, full_buffer, buffer;  // frames
    int plays, xruns, seen_missed;
    SDL_AtomicInt missed;            // callbacks SDL had too little for
    float delay_ms;
};
'''),
('''static Uint8 *AAUDIO_GetDeviceBuf(''','''static void SetLongPathBuffer(struct SDL_PrivateAudioData *hidden, int frames)
{
    const int got = (int)ctx.AAudioStream_setBufferSizeInFrames(hidden->stream, SDL_min(frames, hidden->full_buffer));
    hidden->buffer = (got > 0) ? got : (int)ctx.AAudioStream_getBufferSizeInFrames(hidden->stream);
}

static void OpenedLongPath(SDL_AudioDevice *device)
{
    struct SDL_PrivateAudioData *hidden = device->hidden;
    hidden->long_path = ctx.AAudioStream_getPerformanceMode(hidden->stream) != AAUDIO_PERFORMANCE_MODE_LOW_LATENCY;
    hidden->burst = (int)ctx.AAudioStream_getFramesPerBurst(hidden->stream);
    hidden->full_buffer = hidden->buffer = (int)ctx.AAudioStream_getBufferSizeInFrames(hidden->stream);
    hidden->plays = hidden->xruns = hidden->seen_missed = 0;
    hidden->delay_ms = 0.0f;
    SDL_SetAtomicInt(&hidden->missed, 0);
    SDL_SetFloatProperty(SDL_GetGlobalProperties(), "snesrecomp.audio.delay_ms", -1.0f);
    SDL_SetNumberProperty(SDL_GetGlobalProperties(), "snesrecomp.audio.path", hidden->long_path ? 2 : 1);
    if (hidden->long_path) {
        SetLongPathBuffer(hidden, hidden->full_buffer / 3);
    }
    SDL_Log("[sound] stream: %s path, %d Hz, burst %d, buffer %d of %d", hidden->long_path ? "slow" : "fast",
            device->spec.freq, hidden->burst, hidden->buffer, hidden->full_buffer);
}

static void WatchLongPath(SDL_AudioDevice *device)
{
    struct SDL_PrivateAudioData *hidden = device->hidden;
    const float rate = (float)device->spec.freq;
    int64_t frame, at;
    if (++hidden->plays % 7 == 0 &&
        ctx.AAudioStream_getTimestamp(hidden->stream, CLOCK_MONOTONIC, &frame, &at) == AAUDIO_OK) {
        // From handing over the block just played to hearing it: what waits in
        // our ring before it, and in Android.
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        const double age_ms = (now.tv_sec * 1e9 + now.tv_nsec - (double)at) / 1e6;
        const double ring = (double)(hidden->processed_bytes - hidden->callback_bytes) / SDL_AUDIO_FRAMESIZE(device->spec) - device->sample_frames;
        const float ms = (float)(((double)(ctx.AAudioStream_getFramesWritten(hidden->stream) - frame) + ring) * 1000.0 / rate - age_ms);
        if (ms >= 0.0f && ms < 3000.0f) {
            hidden->delay_ms = (hidden->delay_ms > 0.0f) ? hidden->delay_ms + (ms - hidden->delay_ms) * 0.1f : ms;
            SDL_SetFloatProperty(SDL_GetGlobalProperties(), "snesrecomp.audio.delay_ms", hidden->delay_ms);
        }
    }
    if (hidden->plays % 100 != 0) {
        return;
    }
    // Each second. The first one is the stream filling up.
    const int xruns = (int)ctx.AAudioStream_getXRunCount(hidden->stream);
    const int missed = SDL_GetAtomicInt(&hidden->missed);
    if (hidden->plays > 100) {
        if (hidden->long_path && xruns > hidden->xruns && hidden->buffer < hidden->full_buffer) {
            SetLongPathBuffer(hidden, hidden->buffer + hidden->full_buffer / 6);
            SDL_Log("[sound] stream ran dry: buffer now %d of %d", hidden->buffer, hidden->full_buffer);
        }
        if (missed > hidden->seen_missed) {
            SDL_Log("[sound] SDL had too little for %d callbacks", missed - hidden->seen_missed);
        }
    }
    hidden->xruns = xruns;
    hidden->seen_missed = missed;
    if (hidden->plays % 500 == 0) {
        SDL_Log("[sound] stream: %.0f ms to be heard, buffer %d of %d, ran dry %d times", hidden->delay_ms,
                hidden->buffer, hidden->full_buffer, xruns);
    }
}

static Uint8 *AAUDIO_GetDeviceBuf('''),
('''        Uint8 *output = (Uint8 *)audioData;
''','''        Uint8 *output = (Uint8 *)audioData;
        // A long path asks for several blocks at once, more than SDL holds.
        // It leaves tens of ms to answer, so let the mixer catch up.
        for (int wait = 0; hidden->long_path && wait < 8 && hidden->processed_bytes - hidden->callback_bytes < callback_bytes; ++wait) {
            SDL_Delay(1);
        }
'''),
('''            LOGI("Audio playback underflow, missed %zu frames", (callback_bytes - size) / framesize);
''','''            LOGI("Audio playback underflow, missed %zu frames", (callback_bytes - size) / framesize);
            SDL_AddAtomicInt(&hidden->missed, 1);
'''),
('''        SDL_MemoryBarrierRelease();
        hidden->processed_bytes += buflen;
    }
''','''        SDL_MemoryBarrierRelease();
        hidden->processed_bytes += buflen;
        WatchLongPath(device);
    }
'''),
('''    res = ctx.AAudioStream_requestStart(hidden->stream);
    if (res != AAUDIO_OK) {
        LOGI("SDL Failed AAudioStream_requestStart %d recording:%d", res, recording);
''','''    if (!recording) {
        OpenedLongPath(device);
    }

    res = ctx.AAudioStream_requestStart(hidden->stream);
    if (res != AAUDIO_OK) {
        LOGI("SDL Failed AAudioStream_requestStart %d recording:%d", res, recording);
''')]


def patched(text,edits):
    for old,new in edits:
        if text.count(old)!=1:raise ValueError('Review SDL sound fix: '+old.strip()[:60])
        text=text.replace(old,new)
    return text


def apply(sdl):
    """Patch an unpacked SDL source tree. An unknown SDL is an error."""
    folder=sdl/'src/audio/aaudio';source=folder/'SDL_aaudio.c'
    if not source.is_file():return              # SDL2 has its own file layout
    text=source.read_text(encoding='utf-8')
    if 'AAudioStream_setBufferSizeInFrames' not in (folder/'SDL_aaudiofuncs.h').read_text(encoding='utf-8'):return
    # Keep the originals, so a changed patch starts from them again.
    for name,edits in (('SDL_aaudio.c',SOURCE),('SDL_aaudiofuncs.h',FUNCS)):
        path=folder/name;original=folder/(name+'.orig')
        if not original.is_file():
            if MARK in text:raise ValueError('SDL sound fix applied without its original')
            original.write_bytes(path.read_bytes())
        new=patched(original.read_text(encoding='utf-8'),edits)
        if new!=path.read_text(encoding='utf-8'):path.write_text(new,encoding='utf-8',newline='\n')
