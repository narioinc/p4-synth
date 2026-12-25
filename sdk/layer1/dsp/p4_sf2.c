#include "p4synth/p4_sf2.h"
#include "esp_heap_caps.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

typedef struct __attribute__((packed)) {
    char     name[20];
    uint32_t start;
    uint32_t end;
    uint32_t start_loop;
    uint32_t end_loop;
    uint32_t sample_rate;
    uint8_t  orig_pitch;
    int8_t   pitch_corr;
    uint16_t sample_link;
    uint16_t sample_type;
} sf2_shdr_t;

static inline float hermite4(float y0, float y1, float y2, float y3, float t)
{
    float c0 = y1;
    float c1 = 0.5f * (y2 - y0);
    float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

void p4_sf2_init(p4_sf2_player_t *sf, float sample_rate)
{
    if (!sf) return;
    memset(sf, 0, sizeof(*sf));
    sf->sample_rate = (sample_rate > 8000.0f) ? sample_rate : 48000.0f;
    sf->attack_s = 0.004f;
    sf->release_s = 0.25f;
}

void p4_sf2_free(p4_sf2_player_t *sf)
{
    if (!sf) return;
    if (sf->smpl_pool) {
        heap_caps_free(sf->smpl_pool);
        sf->smpl_pool = NULL;
    }
    sf->smpl_frames = 0;
    sf->num_zones = 0;
    memset(sf->voices, 0, sizeof(sf->voices));
}

esp_err_t p4_sf2_add_zone(p4_sf2_player_t *sf, const p4_sf2_zone_t *zone)
{
    if (!sf || !zone || sf->num_zones >= P4_SF2_MAX_ZONES) {
        return ESP_ERR_INVALID_ARG;
    }
    sf->zones[sf->num_zones++] = *zone;
    return ESP_OK;
}

esp_err_t p4_sf2_load_file(p4_sf2_player_t *sf, const char *path, size_t max_pool_bytes)
{
    if (!sf || !path || max_pool_bytes < 4096) {
        return ESP_ERR_INVALID_ARG;
    }

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        return ESP_ERR_NOT_FOUND;
    }

    char hdr[12];
    if (fread(hdr, 1, 12, fp) != 12 || memcmp(hdr, "RIFF", 4) != 0 || memcmp(hdr + 8, "sfbk", 4) != 0) {
        fclose(fp);
        return ESP_ERR_INVALID_ARG;
    }

    p4_sf2_free(sf);

    long smpl_offset = -1;
    uint32_t smpl_bytes = 0;
    long shdr_offset = -1;
    uint32_t shdr_bytes = 0;

    /* Scan top-level LIST chunks (`sdta` -> `smpl`, `pdta` -> `shdr`) */
    while (1) {
        char id[4];
        uint32_t sz = 0;
        if (fread(id, 1, 4, fp) != 4 || fread(&sz, 4, 1, fp) != 1) break;
        long chunk_start = ftell(fp);

        if (memcmp(id, "LIST", 4) == 0 && sz >= 4) {
            char list_type[4];
            if (fread(list_type, 1, 4, fp) != 4) break;
            long list_end = chunk_start + (long)sz;

            if (memcmp(list_type, "sdta", 4) == 0 || memcmp(list_type, "pdta", 4) == 0) {
                while (ftell(fp) + 8 <= list_end) {
                    char sid[4];
                    uint32_t ssz = 0;
                    if (fread(sid, 1, 4, fp) != 4 || fread(&ssz, 4, 1, fp) != 1) break;
                    long sdata = ftell(fp);
                    if (memcmp(sid, "smpl", 4) == 0) {
                        smpl_offset = sdata;
                        smpl_bytes = ssz;
                    } else if (memcmp(sid, "shdr", 4) == 0) {
                        shdr_offset = sdata;
                        shdr_bytes = ssz;
                    }
                    fseek(fp, sdata + (long)ssz + (ssz & 1U), SEEK_SET);
                }
            }
            fseek(fp, list_end + (sz & 1U), SEEK_SET);
        } else {
            fseek(fp, chunk_start + (long)sz + (sz & 1U), SEEK_SET);
        }
    }

    if (smpl_offset < 0 || smpl_bytes < 4 || shdr_offset < 0 || shdr_bytes < sizeof(sf2_shdr_t)) {
        fclose(fp);
        return ESP_ERR_INVALID_ARG;
    }

    size_t alloc_bytes = (smpl_bytes < max_pool_bytes) ? (size_t)smpl_bytes : max_pool_bytes;
    alloc_bytes &= ~1U; /* align to int16_t frames */
    sf->smpl_pool = (int16_t *)heap_caps_malloc(alloc_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!sf->smpl_pool) {
        sf->smpl_pool = (int16_t *)heap_caps_malloc(alloc_bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (!sf->smpl_pool) {
        fclose(fp);
        return ESP_ERR_NO_MEM;
    }

    fseek(fp, smpl_offset, SEEK_SET);
    size_t got = fread(sf->smpl_pool, 1, alloc_bytes, fp);
    sf->smpl_frames = (uint32_t)(got / sizeof(int16_t));

    /* Parse sample headers (shdr) into key zones sorted by root_key */
    fseek(fp, shdr_offset, SEEK_SET);
    uint32_t num_shdr = shdr_bytes / sizeof(sf2_shdr_t);
    for (uint32_t i = 0; i < num_shdr && sf->num_zones < P4_SF2_MAX_ZONES; i++) {
        sf2_shdr_t sh;
        if (fread(&sh, sizeof(sh), 1, fp) != 1) break;
        if (memcmp(sh.name, "EOS", 3) == 0) break;
        if (sh.end <= sh.start + 16U || sh.end > sf->smpl_frames) continue;

        p4_sf2_zone_t z;
        memset(&z, 0, sizeof(z));
        memcpy(z.name, sh.name, 20);
        z.name[20] = '\0';
        z.start       = sh.start;
        z.end         = sh.end;
        z.loop_start  = sh.start_loop;
        z.loop_end    = sh.end_loop;
        z.sample_rate = (sh.sample_rate >= 8000U && sh.sample_rate <= 192000U) ? sh.sample_rate : 44100U;
        z.root_key    = (sh.orig_pitch <= 127U) ? sh.orig_pitch : 60U;
        z.pitch_corr  = sh.pitch_corr;
        z.key_lo      = 0;
        z.key_hi      = 127;
        z.vel_lo      = 0;
        z.vel_hi      = 127;
        z.loop_enable = (sh.end_loop > sh.start_loop + 32U && sh.end_loop <= sh.end);
        z.gain        = 1.0f;
        sf->zones[sf->num_zones++] = z;
    }

    fclose(fp);

    /* Auto-partition key ranges cleanly across distinct root_keys */
    if (sf->num_zones > 1) {
        /* Insertion sort zones by root_key */
        for (uint16_t i = 1; i < sf->num_zones; i++) {
            p4_sf2_zone_t tmp = sf->zones[i];
            int j = (int)i - 1;
            while (j >= 0 && sf->zones[j].root_key > tmp.root_key) {
                sf->zones[j + 1] = sf->zones[j];
                j--;
            }
            sf->zones[j + 1] = tmp;
        }
        for (uint16_t i = 0; i < sf->num_zones; i++) {
            sf->zones[i].key_lo = (i == 0) ? 0 : (uint8_t)(((int)sf->zones[i - 1].root_key + (int)sf->zones[i].root_key) / 2 + 1);
            sf->zones[i].key_hi = (i + 1 == sf->num_zones) ? 127 : (uint8_t)(((int)sf->zones[i].root_key + (int)sf->zones[i + 1].root_key) / 2);
        }
    }
    return (sf->num_zones > 0) ? ESP_OK : ESP_ERR_NOT_FOUND;
}

void p4_sf2_note_on(p4_sf2_player_t *sf, uint8_t midi_note, uint8_t velocity)
{
    if (!sf || !sf->smpl_pool || sf->num_zones == 0 || velocity == 0) return;

    for (uint16_t zi = 0; zi < sf->num_zones; zi++) {
        const p4_sf2_zone_t *z = &sf->zones[zi];
        if (midi_note < z->key_lo || midi_note > z->key_hi) continue;
        if (velocity < z->vel_lo || velocity > z->vel_hi) continue;

        /* Find free or oldest voice */
        int slot = -1;
        uint32_t oldest = 0xFFFFFFFFU;
        for (int i = 0; i < P4_SF2_MAX_VOICES; i++) {
            if (!sf->voices[i].active) {
                slot = i;
                break;
            }
            if (sf->voices[i].age < oldest) {
                oldest = sf->voices[i].age;
                slot = i;
            }
        }
        if (slot < 0) return;

        p4_sf2_voice_t *v = &sf->voices[slot];
        double semis = (double)midi_note - (double)z->root_key + (double)z->pitch_corr * 0.01;
        v->active      = true;
        v->releasing   = false;
        v->note        = midi_note;
        v->zone_idx    = zi;
        v->pos         = (double)z->start;
        v->inc         = ((double)z->sample_rate / (double)sf->sample_rate) * pow(2.0, semis / 12.0);
        v->env         = 0.0f;
        v->env_att_inc = 1.0f / (fmaxf(0.001f, sf->attack_s) * sf->sample_rate);
        v->env_rel_dec = 1.0f / (fmaxf(0.005f, sf->release_s) * sf->sample_rate);
        float vel_g    = ((float)velocity * (1.0f / 127.0f)) * z->gain * 0.45f;
        v->gain_l      = vel_g;
        v->gain_r      = vel_g;
        v->age         = ++sf->age_counter;
        break; /* Trigger primary matched zone per note */
    }
}

void p4_sf2_note_off(p4_sf2_player_t *sf, uint8_t midi_note)
{
    if (!sf) return;
    for (int i = 0; i < P4_SF2_MAX_VOICES; i++) {
        if (sf->voices[i].active && sf->voices[i].note == midi_note) {
            sf->voices[i].releasing = true;
        }
    }
}

void p4_sf2_all_notes_off(p4_sf2_player_t *sf)
{
    if (!sf) return;
    memset(sf->voices, 0, sizeof(sf->voices));
}

void p4_sf2_render_add(p4_sf2_player_t *sf, float *out_l, float *out_r, uint32_t frames)
{
    if (!sf || !sf->smpl_pool || !out_l || !out_r) return;
    const float inv_i16 = 1.0f / 32768.0f;

    for (int i = 0; i < P4_SF2_MAX_VOICES; i++) {
        p4_sf2_voice_t *v = &sf->voices[i];
        if (!v->active) continue;
        const p4_sf2_zone_t *z = &sf->zones[v->zone_idx];
        const uint32_t z_start = z->start;
        const uint32_t z_end   = z->end;

        for (uint32_t n = 0; n < frames; n++) {
            uint32_t idx = (uint32_t)v->pos;
            if (idx + 2U >= z_end) {
                v->active = false;
                break;
            }
            float t = (float)(v->pos - (double)idx);
            uint32_t i0 = (idx > z_start) ? (idx - 1U) : idx;
            float y0 = (float)sf->smpl_pool[i0] * inv_i16;
            float y1 = (float)sf->smpl_pool[idx] * inv_i16;
            float y2 = (float)sf->smpl_pool[idx + 1U] * inv_i16;
            float y3 = (float)sf->smpl_pool[idx + 2U] * inv_i16;
            float s = hermite4(y0, y1, y2, y3, t);

            if (!v->releasing) {
                v->env += v->env_att_inc;
                if (v->env > 1.0f) v->env = 1.0f;
            } else {
                v->env -= v->env_rel_dec;
                if (v->env <= 0.0001f) {
                    v->active = false;
                    break;
                }
            }

            float w = s * v->env;
            out_l[n] += w * v->gain_l;
            out_r[n] += w * v->gain_r;

            v->pos += v->inc;
            if (z->loop_enable && v->pos >= (double)z->loop_end) {
                v->pos -= (double)(z->loop_end - z->loop_start);
            }
        }
    }
}
