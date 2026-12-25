#include "p4synth/p4_sampler.h"
#include "p4synth/p4_sdcard.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "esp_heap_caps.h"
#include "esp_attr.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

void p4_sampler_init(p4_sampler_t *s, float sample_rate)
{
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
    s->attack_ms = 2.0f;
    s->release_ms = 180.0f;
}

void p4_sampler_free(p4_sampler_t *s)
{
    if (!s) return;
    for (int i = 0; i < s->num_zones; i++) {
        if (s->zones[i].owns_mem) {
            if (s->zones[i].pcm)   free(s->zones[i].pcm);
            if (s->zones[i].pcm16) free(s->zones[i].pcm16);
        }
    }
    float sr = s->sr;
    p4_sampler_init(s, sr);
}

int p4_sampler_add_zone(p4_sampler_t *s, const p4_sample_zone_t *zone)
{
    if (!s || !zone || (!zone->pcm && !zone->pcm16) || zone->num_frames < 4 || s->num_zones >= P4_SAMPLER_MAX_ZONES) {
        return -1;
    }
    int idx = s->num_zones++;
    s->zones[idx] = *zone;
    if (s->zones[idx].sample_rate == 0) s->zones[idx].sample_rate = (uint32_t)s->sr;
    if (s->zones[idx].gain <= 0.0f) s->zones[idx].gain = 1.0f;
    if (s->zones[idx].hi_vel == 0) s->zones[idx].hi_vel = 127;
    if (s->zones[idx].hi_note == 0) s->zones[idx].hi_note = 127;
    return idx;
}

bool p4_sampler_load_builtin_epiano(p4_sampler_t *s)
{
    if (!s) return false;
    p4_sampler_free(s);

    /* Synthesize 4 velocity/keygroup Rhodes tines in PSRAM (C3, C4, C5, C6) */
    static const uint8_t roots[4] = { 48, 60, 72, 84 };
    static const uint8_t lo[4]    = {  0, 54, 66, 78 };
    static const uint8_t hi[4]    = { 53, 65, 77, 127 };
    const uint32_t len = (uint32_t)(s->sr * 1.6f);

    for (int z = 0; z < 4; z++) {
        int16_t *buf = (int16_t *)heap_caps_calloc(len, sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!buf) return false;
        float f0 = 440.0f * powf(2.0f, ((float)roots[z] - 69.0f) / 12.0f);
        for (uint32_t i = 0; i < len; i++) {
            float t = (float)i / s->sr;
            float env_body = expf(-t * (1.8f + 0.35f * (float)z));
            float env_bell = expf(-t * (14.0f + 2.0f * (float)z));
            float bell = sinf(2.0f * (float)M_PI * f0 * 7.0f * t) * 0.28f * env_bell;
            float body = sinf(2.0f * (float)M_PI * f0 * t + 0.35f * sinf(2.0f * (float)M_PI * f0 * 2.0f * t) * env_bell) * env_body;
            float atk  = (i < 96) ? ((float)i / 96.0f) : 1.0f;
            float smp = (body + bell) * atk * 0.78f;
            if (smp > 1.0f) smp = 1.0f; else if (smp < -1.0f) smp = -1.0f;
            buf[i] = (int16_t)(smp * 32767.0f);
        }
        p4_sample_zone_t zn = {
            .pcm = NULL,
            .pcm16 = buf,
            .num_frames = len,
            .sample_rate = (uint32_t)s->sr,
            .root_note = roots[z],
            .lo_note = lo[z],
            .hi_note = hi[z],
            .lo_vel = 0,
            .hi_vel = 127,
            .loop_enable = false,
            .gain = 1.0f,
            .owns_mem = true,
        };
        p4_sampler_add_zone(s, &zn);
    }
    return true;
}

static bool load_single_wav_psram(const char *path, int16_t **out_pcm16, uint32_t *out_frames, uint32_t *out_sr)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    setvbuf(f, NULL, _IOFBF, 16384);

    uint8_t hdr[44];
    if (fread(hdr, 1, 12, f) != 12 || memcmp(hdr, "RIFF", 4) != 0 || memcmp(hdr + 8, "WAVE", 4) != 0) {
        fclose(f);
        return false;
    }

    uint16_t channels = 1, bits = 16;
    uint32_t sr = 48000, data_size = 0;
    long data_pos = -1;

    while (!feof(f)) {
        uint8_t chdr[8];
        if (fread(chdr, 1, 8, f) != 8) break;
        uint32_t csz = (uint32_t)chdr[4] | ((uint32_t)chdr[5] << 8) |
                       ((uint32_t)chdr[6] << 16) | ((uint32_t)chdr[7] << 24);
        if (memcmp(chdr, "fmt ", 4) == 0 && csz >= 16) {
            uint8_t fmt[16];
            if (fread(fmt, 1, 16, f) == 16) {
                channels = (uint16_t)(fmt[2] | (fmt[3] << 8));
                sr = (uint32_t)fmt[4] | ((uint32_t)fmt[5] << 8) | ((uint32_t)fmt[6] << 16) | ((uint32_t)fmt[7] << 24);
                bits = (uint16_t)(fmt[14] | (fmt[15] << 8));
            }
            if (csz > 16) fseek(f, (long)(csz - 16), SEEK_CUR);
        } else if (memcmp(chdr, "data", 4) == 0) {
            data_pos = ftell(f);
            data_size = csz;
            break;
        } else {
            fseek(f, (long)(csz + (csz & 1u)), SEEK_CUR);
        }
    }

    if (data_pos < 0 || data_size == 0 || bits != 16 || (channels != 1 && channels != 2)) {
        fclose(f);
        return false;
    }

    /* Native int16_t in PSRAM halves RAM/bus traffic, doubling max zone duration to 24 s! */
    uint32_t frames = data_size / (uint32_t)(channels * 2u);
    if (frames > 48000u * 24u) frames = 48000u * 24u;
    int16_t *pcm16 = (int16_t *)heap_caps_malloc((size_t)frames * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pcm16) { fclose(f); return false; }

    fseek(f, data_pos, SEEK_SET);
    uint32_t done = 0;
    if (channels == 1) {
        done = (uint32_t)fread(pcm16, sizeof(int16_t), frames, f);
    } else {
        int16_t *tmp = (int16_t *)malloc(4096 * 2 * sizeof(int16_t));
        if (!tmp) { free(pcm16); fclose(f); return false; }
        while (done < frames) {
            uint32_t want = frames - done;
            if (want > 4096u) want = 4096u;
            size_t rd = fread(tmp, sizeof(int16_t) * 2u, want, f);
            if (rd == 0) break;
            for (size_t i = 0; i < rd; i++) {
                pcm16[done + i] = (int16_t)(((int32_t)tmp[i * 2] + (int32_t)tmp[i * 2 + 1]) >> 1);
            }
            done += (uint32_t)rd;
        }
        free(tmp);
    }
    fclose(f);
    *out_pcm16 = pcm16;
    *out_frames = done;
    *out_sr = sr;
    return done >= 4;
}

int p4_sampler_load_sfz(p4_sampler_t *s, const char *sfz_path)
{
    if (!s || !sfz_path) return 0;
    FILE *f = fopen(sfz_path, "rb");
    if (!f) return 0;

    char dir[128] = {0};
    const char *slash = strrchr(sfz_path, '/');
    if (slash) {
        size_t dlen = (size_t)(slash - sfz_path);
        if (dlen >= sizeof(dir)) dlen = sizeof(dir) - 1;
        memcpy(dir, sfz_path, dlen);
    }

    p4_sampler_free(s);
    char line[256];
    p4_sample_zone_t cur = { .lo_note = 0, .hi_note = 127, .root_note = 60, .lo_vel = 0, .hi_vel = 127, .gain = 1.0f };
    char sample_rel[128] = {0};
    bool in_region = false;
    int loaded = 0;

    while (fgets(line, sizeof(line), f)) {
        char *nl = strpbrk(line, "\r\n");
        if (nl) *nl = '\0';
        if (strstr(line, "<region>")) {
            if (in_region && sample_rel[0]) {
                char full[260];
                snprintf(full, sizeof(full), "%s/%s", dir, sample_rel);
                if (load_single_wav_psram(full, &cur.pcm16, &cur.num_frames, &cur.sample_rate)) {
                    cur.owns_mem = true;
                    if (p4_sampler_add_zone(s, &cur) >= 0) loaded++;
                }
            }
            memset(&cur, 0, sizeof(cur));
            cur.lo_note = 0; cur.hi_note = 127; cur.root_note = 60;
            cur.lo_vel = 0; cur.hi_vel = 127; cur.gain = 1.0f;
            sample_rel[0] = '\0';
            in_region = true;
        }
        char *p;
        if ((p = strstr(line, "sample=")))          snprintf(sample_rel, sizeof(sample_rel), "%s", p + 7);
        if ((p = strstr(line, "lokey=")))           cur.lo_note = (uint8_t)atoi(p + 6);
        if ((p = strstr(line, "hikey=")))           cur.hi_note = (uint8_t)atoi(p + 6);
        if ((p = strstr(line, "pitch_keycenter="))) cur.root_note = (uint8_t)atoi(p + 16);
        if ((p = strstr(line, "lovel=")))           cur.lo_vel = (uint8_t)atoi(p + 6);
        if ((p = strstr(line, "hivel=")))           cur.hi_vel = (uint8_t)atoi(p + 6);
        if ((p = strstr(line, "loop_mode=loop_continuous"))) cur.loop_enable = true;
        if ((p = strstr(line, "loop_start=")))      cur.loop_start = (uint32_t)strtoul(p + 11, NULL, 10);
        if ((p = strstr(line, "loop_end=")))        cur.loop_end = (uint32_t)strtoul(p + 9, NULL, 10);
    }
    if (in_region && sample_rel[0]) {
        char full[260];
        snprintf(full, sizeof(full), "%s/%s", dir, sample_rel);
        if (load_single_wav_psram(full, &cur.pcm16, &cur.num_frames, &cur.sample_rate)) {
            cur.owns_mem = true;
            if (p4_sampler_add_zone(s, &cur) >= 0) loaded++;
        }
    }
    fclose(f);
    return loaded;
}

void p4_sampler_set_env(p4_sampler_t *s, float attack_ms, float release_ms)
{
    if (!s) return;
    s->attack_ms = fmaxf(0.5f, fminf(attack_ms, 2000.0f));
    s->release_ms = fmaxf(5.0f, fminf(release_ms, 5000.0f));
}

void p4_sampler_note_on(p4_sampler_t *s, uint8_t midi_note, float vel01)
{
    if (!s || s->num_zones == 0) return;
    uint8_t v7 = (uint8_t)fmaxf(1.0f, fminf(vel01 * 127.0f, 127.0f));

    int best_zone = -1;
    for (int z = 0; z < s->num_zones; z++) {
        const p4_sample_zone_t *zn = &s->zones[z];
        if (midi_note >= zn->lo_note && midi_note <= zn->hi_note &&
            v7 >= zn->lo_vel && v7 <= zn->hi_vel) {
            best_zone = z;
            break;
        }
    }
    if (best_zone < 0) best_zone = 0;

    int slot = -1;
    uint32_t oldest = 0xFFFFFFFFu;
    for (int v = 0; v < P4_SAMPLER_MAX_VOICES; v++) {
        if (!s->voices[v].active) { slot = v; break; }
        if (s->voices[v].age < oldest) { oldest = s->voices[v].age; slot = v; }
    }
    if (slot < 0) return;

    const p4_sample_zone_t *zn = &s->zones[best_zone];
    double ratio = pow(2.0, ((double)midi_note - (double)zn->root_note) / 12.0);
    double inc = ratio * ((double)zn->sample_rate / (double)s->sr);
    float atk_samps = fmaxf(1.0f, (s->attack_ms * 0.001f) * s->sr);
    float rel_samps = fmaxf(1.0f, (s->release_ms * 0.001f) * s->sr);

    s->voices[slot] = (p4_sampler_voice_t){
        .active = true,
        .gate = true,
        .note = midi_note,
        .zone_idx = (uint8_t)best_zone,
        .vel = vel01,
        .pos = 0.0,
        .inc = inc,
        .env = 0.0f,
        .atk_inc = 1.0f / atk_samps,
        .rel_mul = expf(-6.907755f / rel_samps),
        .age = ++s->age_counter,
    };
}

void p4_sampler_note_off(p4_sampler_t *s, uint8_t midi_note)
{
    if (!s) return;
    for (int v = 0; v < P4_SAMPLER_MAX_VOICES; v++) {
        if (s->voices[v].active && s->voices[v].gate && s->voices[v].note == midi_note) {
            s->voices[v].gate = false;
        }
    }
}

static inline float hermite4(float xm1, float x0, float x1, float x2, float t)
{
    float c0 = x0;
    float c1 = 0.5f * (x1 - xm1);
    float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

void IRAM_ATTR p4_sampler_process_block(p4_sampler_t *s, float *out_l, float *out_r, size_t n)
{
    if (!s || !out_l || !out_r) return;

    const float inv16 = 1.0f / 32768.0f;
    for (int v = 0; v < P4_SAMPLER_MAX_VOICES; v++) {
        p4_sampler_voice_t *vc = &s->voices[v];
        if (!vc->active || vc->zone_idx >= s->num_zones) continue;
        const p4_sample_zone_t *zn = &s->zones[vc->zone_idx];
        const float *pcm = zn->pcm;
        const int16_t *pcm16 = zn->pcm16;
        const uint32_t len = zn->num_frames;
        if ((!pcm && !pcm16) || len < 4) { vc->active = false; continue; }

        const float g_base = vc->vel * zn->gain * 0.45f;
        for (size_t i = 0; i < n; i++) {
            uint32_t i0 = (uint32_t)vc->pos;
            if (i0 + 2 >= len) {
                vc->active = false;
                break;
            }
            float frac = (float)(vc->pos - (double)i0);
            float smp;
            if (pcm16) {
                float xm1 = (float)((i0 > 0) ? pcm16[i0 - 1] : pcm16[0]);
                smp = hermite4(xm1, (float)pcm16[i0], (float)pcm16[i0 + 1], (float)pcm16[i0 + 2], frac) * inv16;
            } else {
                float xm1 = (i0 > 0) ? pcm[i0 - 1] : pcm[0];
                smp = hermite4(xm1, pcm[i0], pcm[i0 + 1], pcm[i0 + 2], frac);
            }

            if (vc->gate) {
                vc->env += vc->atk_inc;
                if (vc->env > 1.0f) vc->env = 1.0f;
            } else {
                vc->env *= vc->rel_mul;
                if (vc->env < 0.0004f) { vc->active = false; break; }
            }

            float o = smp * vc->env * g_base;
            out_l[i] += o;
            out_r[i] += o;

            vc->pos += vc->inc;
            if (zn->loop_enable && vc->gate && zn->loop_end > zn->loop_start + 4 && vc->pos >= (double)zn->loop_end) {
                vc->pos -= (double)(zn->loop_end - zn->loop_start);
            }
        }
    }
}
