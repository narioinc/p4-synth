#include "p4synth/p4_midi_surface.h"
#include "p4synth/p4_usb_midi.h"
#include "p4synth/p4_controls.h"
#include "p4synth/p4_sdcard.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "esp_log.h"

static const char *TAG = "p4_midi_surface";

typedef struct {
    bool     used;
    uint8_t  channel;
    uint8_t  cc;
    uint16_t ctrl_id;
} learn_entry_t;

static p4_midi_profile_t s_profiles[P4_SURFACE_MAX_PROFILES];
static size_t            s_num_profiles = 0;
static p4_surface_cb_t   s_cb = NULL;
static void             *s_cb_ctx = NULL;

static learn_entry_t     s_learn_map[P4_SURFACE_MAX_LEARN];
static bool              s_learning = false;
static uint16_t          s_learn_target_id = 0;

/* ============================================================================
 * Built-In Profile #1: Akai MPK Mini Mk4 (VID=0x09E8, PID=0x005D)
 *   - 8 Knobs: CC 70..77 (supports absolute 0..127)
 *   - 8 Pads x 2 Banks: Ch 10 (index 9), Notes 36..51
 *   - Transport / Perf CCs: 115=STOP, 116=PLAY, 117=REC, 118=QUANTIZE, 119=LOOP
 * ============================================================================ */
static bool akai_mpk4_translate(const p4_event_t *in_ev, p4_surface_event_t *out_ev)
{
    if (in_ev->type == P4_EVT_CC) {
        if (in_ev->id >= 70 && in_ev->id <= 77) {
            out_ev->type = P4_SURF_EVT_KNOB;
            out_ev->index = (uint8_t)(in_ev->id - 70);
            out_ev->value = in_ev->value;
            out_ev->is_relative = false;
            return true;
        }
        if (in_ev->id >= 115 && in_ev->id <= 119 && in_ev->value > 0.5f) {
            static const uint8_t map[5] = { 1, 0, 2, 3, 4 }; /* STOP, PLAY, REC, QUANT, LOOP */
            out_ev->type = P4_SURF_EVT_TRANSPORT;
            out_ev->index = map[in_ev->id - 115];
            out_ev->value = 1.0f;
            out_ev->is_relative = false;
            return true;
        }
    } else if ((in_ev->type == P4_EVT_NOTE_ON || in_ev->type == P4_EVT_NOTE_OFF) &&
               in_ev->channel == 9 && in_ev->id >= 36 && in_ev->id <= 51) {
        out_ev->type = (in_ev->type == P4_EVT_NOTE_ON) ? P4_SURF_EVT_PAD_DOWN : P4_SURF_EVT_PAD_UP;
        out_ev->index = (uint8_t)(in_ev->id - 36);
        out_ev->value = in_ev->value;
        out_ev->is_relative = false;
        return true;
    }
    return false;
}

static esp_err_t akai_mpk4_set_pad_rgb(uint8_t pad_idx, uint8_t r, uint8_t g, uint8_t b)
{
    if (pad_idx >= 16) return ESP_ERR_INVALID_ARG;
    /* Akai RGB pad feedback SysEx (Manufacturer ID 0x47, Product 0x5D) */
    uint8_t sysex[10] = {
        0xF0, 0x47, 0x00, 0x5D, 0x65,
        pad_idx, (uint8_t)(r >> 1), (uint8_t)(g >> 1), (uint8_t)(b >> 1),
        0xF7
    };
    return p4_usb_midi_send_sysex(sysex, sizeof(sysex));
}

static const p4_midi_profile_t k_profile_akai_mpk4 = {
    .name = "Akai MPK Mini Mk4",
    .vid = 0x09E8,
    .pid = 0x005D,
    .translate = akai_mpk4_translate,
    .set_pad_rgb = akai_mpk4_set_pad_rgb,
    .set_oled_text = NULL,
};

/* ============================================================================
 * Built-In Profile #2: Generic Class-Compliant MIDI Fallback
 * ============================================================================ */
static bool generic_midi_translate(const p4_event_t *in_ev, p4_surface_event_t *out_ev)
{
    if (in_ev->type == P4_EVT_CC && in_ev->id >= 1 && in_ev->id <= 127) {
        out_ev->type = P4_SURF_EVT_KNOB;
        out_ev->index = (uint8_t)(in_ev->id & 0x0F);
        out_ev->value = in_ev->value;
        out_ev->is_relative = false;
        return true;
    }
    return false;
}

static const p4_midi_profile_t k_profile_generic = {
    .name = "Generic USB-MIDI",
    .vid = 0x0000,
    .pid = 0x0000,
    .translate = generic_midi_translate,
    .set_pad_rgb = NULL,
    .set_oled_text = NULL,
};

static const p4_midi_profile_t *resolve_active_profile(void)
{
    p4_usb_midi_status_t st;
    p4_usb_midi_get_status(&st);
    const p4_midi_profile_t *fallback = NULL;

    for (size_t i = 0; i < s_num_profiles; i++) {
        if (st.connected && s_profiles[i].vid == st.vid && s_profiles[i].pid == st.pid) {
            return &s_profiles[i];
        }
        if (s_profiles[i].vid == 0 && s_profiles[i].pid == 0 && !fallback) {
            fallback = &s_profiles[i];
        }
    }
    return fallback;
}

esp_err_t p4_surface_init(p4_surface_cb_t cb, void *user_ctx)
{
    s_cb = cb;
    s_cb_ctx = user_ctx;
    s_num_profiles = 0;
    memset(s_learn_map, 0, sizeof(s_learn_map));
    s_learning = false;

    p4_surface_register_profile(&k_profile_akai_mpk4);
    p4_surface_register_profile(&k_profile_generic);
    ESP_LOGI(TAG, "MIDI Control Surface initialized (%u profiles registered)", (unsigned)s_num_profiles);
    return ESP_OK;
}

esp_err_t p4_surface_register_profile(const p4_midi_profile_t *profile)
{
    if (!profile || s_num_profiles >= P4_SURFACE_MAX_PROFILES) return ESP_ERR_NO_MEM;
    s_profiles[s_num_profiles++] = *profile;
    return ESP_OK;
}

const char *p4_surface_active_profile_name(void)
{
    const p4_midi_profile_t *p = resolve_active_profile();
    return p ? p->name : "none";
}

void p4_surface_learn_start(uint16_t target_ctrl_id)
{
    s_learn_target_id = target_ctrl_id;
    s_learning = true;
    ESP_LOGI(TAG, "MIDI Learn armed for ctrl_id=%u — move any CC knob...", (unsigned)target_ctrl_id);
}

void p4_surface_learn_cancel(void) { s_learning = false; }

bool p4_surface_is_learning(uint16_t *out_target_ctrl_id)
{
    if (out_target_ctrl_id) *out_target_ctrl_id = s_learn_target_id;
    return s_learning;
}

bool p4_surface_process_midi(const p4_event_t *ev)
{
    if (!ev) return false;

    /* 1. Active MIDI Learn capture */
    if (s_learning && ev->type == P4_EVT_CC) {
        int slot = -1;
        for (int i = 0; i < P4_SURFACE_MAX_LEARN; i++) {
            if (s_learn_map[i].used && s_learn_map[i].cc == (uint8_t)ev->id &&
                s_learn_map[i].channel == ev->channel) {
                slot = i; break;
            }
            if (!s_learn_map[i].used && slot < 0) slot = i;
        }
        if (slot >= 0) {
            s_learn_map[slot] = (learn_entry_t){
                .used = true,
                .channel = ev->channel,
                .cc = (uint8_t)ev->id,
                .ctrl_id = s_learn_target_id,
            };
            ESP_LOGI(TAG, "MIDI Learned: ch=%u CC=%u -> ctrl_id=%u",
                     (unsigned)ev->channel, (unsigned)ev->id, (unsigned)s_learn_target_id);
        }
        s_learning = false;
        p4_ctrl_set_value(s_learn_target_id, ev->value, P4_CTRL_SRC_USB_MIDI);
        return true;
    }

    /* 2. Check user MIDI Learn table first */
    if (ev->type == P4_EVT_CC) {
        for (int i = 0; i < P4_SURFACE_MAX_LEARN; i++) {
            if (s_learn_map[i].used && s_learn_map[i].cc == (uint8_t)ev->id &&
                s_learn_map[i].channel == ev->channel) {
                p4_ctrl_set_value(s_learn_map[i].ctrl_id, ev->value, P4_CTRL_SRC_USB_MIDI);
                return true;
            }
        }
    }

    /* 3. Translate through active VID:PID controller profile */
    const p4_midi_profile_t *prof = resolve_active_profile();
    if (prof && prof->translate) {
        p4_surface_event_t sev = {0};
        if (prof->translate(ev, &sev)) {
            if (s_cb) s_cb(&sev, s_cb_ctx);
            return true;
        }
    }
    return false;
}

static void build_map_path(char *out, size_t len)
{
    p4_usb_midi_status_t st;
    p4_usb_midi_get_status(&st);
    struct stat d;
    if (stat(P4_SD_MOUNT_POINT "/midi_maps", &d) != 0) {
        mkdir(P4_SD_MOUNT_POINT "/midi_maps", 0755);
    }
    snprintf(out, len, P4_SD_MOUNT_POINT "/midi_maps/%04X_%04X.json",
             (unsigned)st.vid, (unsigned)st.pid);
}

esp_err_t p4_surface_save_map(void)
{
    p4_sd_status_t st;
    p4_sd_get_status(&st);
    if (!st.mounted) return ESP_ERR_INVALID_STATE;

    char path[96];
    build_map_path(path, sizeof(path));
    FILE *f = fopen(path, "wb");
    if (!f) return ESP_FAIL;

    fprintf(f, "{\"map\":[");
    int n = 0;
    for (int i = 0; i < P4_SURFACE_MAX_LEARN; i++) {
        if (!s_learn_map[i].used) continue;
        fprintf(f, "%s[%u,%u,%u]", n > 0 ? "," : "",
                (unsigned)s_learn_map[i].channel,
                (unsigned)s_learn_map[i].cc,
                (unsigned)s_learn_map[i].ctrl_id);
        n++;
    }
    fprintf(f, "]}");
    fclose(f);
    ESP_LOGI(TAG, "Saved %d MIDI Learn bindings -> %s", n, path);
    return ESP_OK;
}

esp_err_t p4_surface_load_map(void)
{
    p4_sd_status_t st;
    p4_sd_get_status(&st);
    if (!st.mounted) return ESP_ERR_INVALID_STATE;

    char path[96];
    build_map_path(path, sizeof(path));
    FILE *f = fopen(path, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;

    static char buf[2048];
    size_t rd = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[rd] = '\0';

    memset(s_learn_map, 0, sizeof(s_learn_map));
    const char *p = strstr(buf, "[[");
    int n = 0;
    if (p) {
        p++;
        while (p && *p && n < P4_SURFACE_MAX_LEARN) {
            unsigned ch = 0, cc = 0, cid = 0;
            if (sscanf(p, "[%u,%u,%u]", &ch, &cc, &cid) == 3) {
                s_learn_map[n++] = (learn_entry_t){
                    .used = true, .channel = (uint8_t)ch, .cc = (uint8_t)cc, .ctrl_id = (uint16_t)cid
                };
            }
            p = strchr(p + 1, '[');
        }
    }
    ESP_LOGI(TAG, "Loaded %d MIDI Learn bindings <- %s", n, path);
    return ESP_OK;
}

void p4_surface_clear_map(void)
{
    memset(s_learn_map, 0, sizeof(s_learn_map));
}

esp_err_t p4_surface_set_pad_rgb(uint8_t pad_idx, uint8_t r, uint8_t g, uint8_t b)
{
    const p4_midi_profile_t *p = resolve_active_profile();
    return (p && p->set_pad_rgb) ? p->set_pad_rgb(pad_idx, r, g, b) : ESP_ERR_NOT_SUPPORTED;
}

esp_err_t p4_surface_set_oled_text(const char *line1, const char *line2)
{
    const p4_midi_profile_t *p = resolve_active_profile();
    return (p && p->set_oled_text) ? p->set_oled_text(line1, line2) : ESP_ERR_NOT_SUPPORTED;
}
