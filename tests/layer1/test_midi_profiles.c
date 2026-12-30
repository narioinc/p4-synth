#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "p4synth/p4_midi_surface.h"
#include "p4synth/p4_usb_midi.h"

/* ---- Mock USB-MIDI TX Spy ---- */
static uint8_t g_last_pkt[4] = {0};
static int     g_tx_count    = 0;

esp_err_t p4_usb_midi_send_packet(const uint8_t pkt[4])
{
    memcpy(g_last_pkt, pkt, 4);
    g_tx_count++;
    return ESP_OK;
}

esp_err_t p4_usb_midi_send_note_on_cable(uint8_t cable, uint8_t ch, uint8_t note, uint8_t vel)
{
    uint8_t pkt[4] = { (uint8_t)(((cable & 0x0F) << 4) | 0x09),
                       (uint8_t)(0x90 | (ch & 0x0F)),
                       (uint8_t)(note & 0x7F),
                       (uint8_t)(vel & 0x7F) };
    return p4_usb_midi_send_packet(pkt);
}

esp_err_t p4_usb_midi_send_note_on(uint8_t ch, uint8_t note, uint8_t vel)
{
    return p4_usb_midi_send_note_on_cable(0, ch, note, vel);
}

esp_err_t p4_usb_midi_send_note_off(uint8_t ch, uint8_t note, uint8_t vel)
{
    uint8_t pkt[4] = { 0x08, (uint8_t)(0x80 | (ch & 0x0F)), (uint8_t)(note & 0x7F), (uint8_t)(vel & 0x7F) };
    return p4_usb_midi_send_packet(pkt);
}

esp_err_t p4_usb_midi_send_cc(uint8_t ch, uint8_t cc, uint8_t val)
{
    uint8_t pkt[4] = { 0x0B, (uint8_t)(0xB0 | (ch & 0x0F)), (uint8_t)(cc & 0x7F), (uint8_t)(val & 0x7F) };
    return p4_usb_midi_send_packet(pkt);
}

esp_err_t p4_usb_midi_send_sysex(const uint8_t *data, size_t len)
{
    (void)data; (void)len;
    g_tx_count++;
    return ESP_OK;
}

static int g_pass = 0, g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); } \
} while (0)

static void test_mvave_smc_pad(void)
{
    const p4_midi_profile_t *p = &p4_profile_mvave_smc_pad;
    CHECK(p->vid == 0x4353 && p->pid == 0x4B4D, "SMC-PAD VID:PID == 4353:4B4D");

    /* Plain-MIDI Pad 0 (Note 36, Ch 10) */
    p4_event_t ev = { .type = P4_EVT_NOTE_ON, .channel = 9, .id = 36, .value = 0.75f };
    p4_surface_event_t out = {0};
    CHECK(p->translate(&ev, &out), "Plain MIDI pad 36 translates");
    CHECK(out.type == P4_SURF_EVT_PAD_DOWN && out.index == 0 && out.value > 0.74f,
          "Plain MIDI pad 36 preserves velocity");

    /* Encoder CC 30..37 */
    p4_event_t enc = { .type = P4_EVT_CC, .channel = 0, .id = 33, .value = 0.5f };
    CHECK(p->translate(&enc, &out) && out.type == P4_SURF_EVT_KNOB && out.index == 3,
          "SMC-PAD encoder CC 33 -> knob 3");

    /* MCU Transport PLAY (Ch 1, Note 94) */
    p4_event_t play = { .type = P4_EVT_NOTE_ON, .channel = 0, .id = 94, .value = 1.0f };
    CHECK(p->translate(&play, &out) && out.type == P4_SURF_EVT_TRANSPORT && out.index == 0,
          "SMC-PAD MCU Note 94 -> PLAY");

    /* DAW/MCP Pad (Ch 1, Note 5) + Cable 2 LED feedback */
    p4_event_t mcp_pad = { .type = P4_EVT_NOTE_ON, .channel = 0, .id = 5, .value = 1.0f };
    CHECK(p->translate(&mcp_pad, &out) && out.type == P4_SURF_EVT_PAD_DOWN && out.index == 4,
          "SMC-PAD MCP Note 5 -> pad index 4");

    g_tx_count = 0;
    CHECK(p->set_pad_rgb(4, 251, 191, 36) == ESP_OK, "set_pad_rgb amber succeeds");
    CHECK(g_tx_count == 1 && g_last_pkt[0] == 0x29 && g_last_pkt[1] == 0x90 &&
          g_last_pkt[2] == 5 && g_last_pkt[3] == 15,
          "SMC-PAD amber LED emits Cable 2 (0x29), Ch 1 (0x90), Note 5, vel=15");

    CHECK(p->set_pad_rgb(4, 0, 0, 0) == ESP_OK, "set_pad_rgb off succeeds");
    CHECK(g_last_pkt[0] == 0x29 && g_last_pkt[1] == 0x90 &&
          g_last_pkt[2] == 5 && g_last_pkt[3] == 0,
          "SMC-PAD LED off emits Cable 2 Note-On vel=0 (not 0x80)");
}

static void test_akai_mpk_mini_mk4(void)
{
    const p4_midi_profile_t *p = &p4_profile_akai_mpk_mini_mk4;
    p4_event_t pad = { .type = P4_EVT_NOTE_ON, .channel = 9, .id = 36, .value = 0.8f };
    p4_surface_event_t out = {0};
    CHECK(p->translate(&pad, &out) && out.type == P4_SURF_EVT_PAD_DOWN && out.index == 0,
          "Akai MPK Mini Mk4 pad 36 -> pad 0");
}

int main(void)
{
    test_mvave_smc_pad();
    test_akai_mpk_mini_mk4();
    printf("test_midi_profiles: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
