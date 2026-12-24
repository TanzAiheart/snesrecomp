/* A track whose last samples were damaged by a resampler must repeat without a
 * click; every other loop must repeat exactly as its file says. */
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "snes/msu1.h"

void RtlApuLock(void) {}
void RtlApuUnlock(void) {}
double RtlAudioOutputRate(void) { return 44100; }

enum { PERIOD = 4410, FRAMES = PERIOD * 4, LOOP = PERIOD };

static int16_t music(int i) { return (int16_t)(6000 * sin(i % PERIOD * (2 * 3.14159265358979 * 10 / PERIOD))); }

/* damage: the last samples; shift: the loop's two sides differ. */
static void track(int n, int damage, int shift) {
    static int16_t d[FRAMES * 2];
    char name[40];
    const uint32_t loop = LOOP;
    for (int i = 0; i < FRAMES; i++) d[2 * i] = d[2 * i + 1] = music(i + (i < LOOP ? shift : 0));
    for (int i = 0; i < damage; i++) d[2 * (FRAMES - 1 - i)] += (int16_t)((i & 1 ? 900 : -900) / (i + 1));
    snprintf(name, sizeof name, "seam-%d.pcm", n);
    FILE *f = fopen(name, "wb");
    assert(f && fwrite("MSU1", 1, 4, f) == 4 && fwrite(&loop, 4, 1, f) == 1 && fwrite(d, 4, FRAMES, f) == FRAMES);
    fclose(f);
}

static int16_t out[FRAMES * 3];
static void play(int n, int control, int skip) {
    msu1_write(0x2006, 255);
    msu1_write(0x2004, (uint8_t)n);
    msu1_write(0x2005, 0);
    msu1_write(0x2007, (uint8_t)control);
    const int total = FRAMES + PERIOD * 2;
    if (skip) { /* a save state taken after the repeat goes on in the same place */
        uint8_t state[MSU1_PLAYBACK_STATE_SIZE];
        memset(out, 0, sizeof out);
        msu1_mix(out, skip);
        msu1_capture_playback(state);
        msu1_write(0x2007, 0);
        assert(msu1_restore_playback(state));
        memset(out, 0, sizeof out);
        msu1_mix(out, total - skip);
        return;
    }
    memset(out, 0, sizeof out);
    for (int i = 0; i < total; i += 735) msu1_mix(out + 2 * i, total - i < 735 ? total - i : 735);
}

static int sharpest(int from, int to) {
    int top = 0;
    for (int i = from; i < to; i++) {
        const int c = abs(out[2 * i] - 2 * out[2 * (i + 1)] + out[2 * (i + 2)]);
        if (c > top) top = c;
    }
    return top;
}

int main(void) {
    track(1, 5, 0);
    track(2, 0, 0);
    track(3, 5, 200);
#ifdef _WIN32
    _putenv_s("SNESRECOMP_MSU1", "seam");
#else
    setenv("SNESRECOMP_MSU1", "seam", 1);
#endif
    msu1_init();
    assert(msu1_enabled());

    play(1, 3, 0);
    assert(sharpest(FRAMES - 100, FRAMES + 100) < 20);
    for (int i = 0; i < FRAMES + PERIOD; i++) assert(abs(out[2 * i] - music(i)) <= 1);
    play(1, 3, FRAMES + 500);
    for (int i = 0; i < PERIOD; i++) assert(abs(out[2 * i] - music(FRAMES + 500 + i)) <= 1);

    play(1, 1, 0); /* once: to the file's end, damage and all */
    assert(sharpest(FRAMES - 20, FRAMES - 2) > 500);
    assert(out[2 * (FRAMES + 10)] == 0);

    play(2, 3, 0);
    for (int i = 0; i < FRAMES + PERIOD; i++) assert(abs(out[2 * i] - music(i)) <= 1);

    play(3, 3, 0); /* the sides differ: leave it as the file asks */
    for (int i = 0; i < PERIOD; i++) assert(abs(out[2 * (FRAMES + i)] - music(i)) <= 1);
    for (int n = 1; n <= 3; n++) { char name[40]; snprintf(name, sizeof name, "seam-%d.pcm", n); remove(name); }
    return 0;
}
