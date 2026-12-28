#include "glnac.h"
#include <SDL2/SDL.h>
#include <math.h>
#include <string.h>

#define AUDIO_RATE 22050
#define MAX_VOICES 10

typedef struct {
    bool active;
    int kind;
    float phase;
    float time;
    float dur;
    float amp;
} Voice;

static SDL_AudioDeviceID g_dev = 0;
static Voice g_voices[MAX_VOICES];
static uint32_t g_noise = 0x2468ACE1u;

static float next_noise(void) {
    g_noise ^= g_noise << 13;
    g_noise ^= g_noise >> 17;
    g_noise ^= g_noise << 5;
    return ((float)(g_noise & 0xFFFFu) / 32767.5f) - 1.0f;
}

static void audio_callback(void *userdata, Uint8 *stream, int len) {
    (void)userdata;
    int16_t *out = (int16_t *)stream;
    int samples = len / (int)sizeof(int16_t);
    const float dt = 1.0f / (float)AUDIO_RATE;
    for (int i = 0; i < samples; i++) {
        float mix = 0.0f;
        for (int v = 0; v < MAX_VOICES; v++) {
            Voice *vc = &g_voices[v];
            if (!vc->active) continue;
            float t = vc->time;
            float env = 1.0f - t / vc->dur;
            if (env < 0.0f) env = 0.0f;
            float f = 440.0f;
            float s = 0.0f;
            switch (vc->kind) {
            case SND_SHOT:   f = 1400.0f - 900.0f * t / vc->dur; break;
            case SND_SUB:    f = 700.0f + 500.0f * t / vc->dur; break;
            case SND_HIT:    f = 300.0f; break;
            case SND_PICKUP: f = 880.0f + 660.0f * floorf(t * 20.0f) / 3.0f; break;
            case SND_MENU:   f = 1200.0f; break;
            case SND_DIE:    f = 220.0f - 120.0f * t / vc->dur; break;
            case SND_BOOM:   f = 90.0f; break;
            case SND_NOVA:   f = 60.0f; break;
            default: break;
            }
            vc->phase += f * dt;
            if (vc->phase > 1.0f) vc->phase -= floorf(vc->phase);
            float sq = vc->phase < 0.5f ? 1.0f : -1.0f;
            if (vc->kind == SND_BOOM || vc->kind == SND_NOVA || vc->kind == SND_DIE) {
                s = next_noise() * 0.8f + sq * 0.2f;
            } else {
                s = sq;
            }
            mix += s * env * vc->amp;
            vc->time += dt;
            if (vc->time >= vc->dur) vc->active = false;
        }
        if (mix > 1.0f) mix = 1.0f;
        if (mix < -1.0f) mix = -1.0f;
        out[i] = (int16_t)(mix * 9000.0f);
    }
}

void audio_init(bool muted) {
    if (muted) return;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return;
    SDL_AudioSpec want, have;
    memset(&want, 0, sizeof(want));
    want.freq = AUDIO_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 1;
    want.samples = 512;
    want.callback = audio_callback;
    g_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (g_dev != 0) SDL_PauseAudioDevice(g_dev, 0);
}

void audio_shutdown(void) {
    if (g_dev != 0) {
        SDL_CloseAudioDevice(g_dev);
        g_dev = 0;
    }
}

void audio_play(int kind) {
    if (g_dev == 0) return;
    SDL_LockAudioDevice(g_dev);
    int slot = -1;
    for (int v = 0; v < MAX_VOICES; v++) {
        if (!g_voices[v].active) { slot = v; break; }
    }
    if (slot < 0) slot = 0;
    Voice *vc = &g_voices[slot];
    vc->active = true;
    vc->kind = kind;
    vc->phase = 0.0f;
    vc->time = 0.0f;
    vc->amp = 0.35f;
    switch (kind) {
    case SND_SHOT: vc->dur = 0.06f; vc->amp = 0.18f; break;
    case SND_SUB: vc->dur = 0.10f; vc->amp = 0.22f; break;
    case SND_HIT: vc->dur = 0.04f; vc->amp = 0.2f; break;
    case SND_PICKUP: vc->dur = 0.22f; vc->amp = 0.3f; break;
    case SND_MENU: vc->dur = 0.05f; vc->amp = 0.2f; break;
    case SND_BOOM: vc->dur = 0.30f; vc->amp = 0.45f; break;
    case SND_DIE: vc->dur = 0.6f; vc->amp = 0.5f; break;
    case SND_NOVA: vc->dur = 0.8f; vc->amp = 0.55f; break;
    default: vc->dur = 0.1f; break;
    }
    SDL_UnlockAudioDevice(g_dev);
}
