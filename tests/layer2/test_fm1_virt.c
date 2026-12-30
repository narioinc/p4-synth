#include <stdio.h>
#include <stdint.h>
#include "p4synth_fm1/fm1_virt.h"
#include "p4_link_proto.h"

static int g_pass = 0, g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); } \
} while (0)

int main(void)
{
    /* Layer 2 FM-1 Virtual Hardware constants */
    CHECK(FM1_VIRT_LCD_WIDTH == 240 && FM1_VIRT_LCD_HEIGHT == 240, "FM-1 virtual LCD is 240x240");
    CHECK(FM1_VIRT_SAMPLE_RATE == 44100, "FM-1 sample rate is 44100 Hz");
    CHECK(FM1_VIRT_NUM_BUTTONS == 14 && FM1_VIRT_NUM_KEYS == 27 && FM1_VIRT_NUM_ENCODERS == 7,
          "FM-1 faceplate counts match hardware");
    CHECK(FM1_VIRT_FLASH_SIZE == 1024 * 1024, "FM-1 virtual NOR flash is 1 MB");
    CHECK(FM1_CTRL_BTN_BASE + FM1_VIRT_NUM_BUTTONS <= FM1_CTRL_ENC_BASE,
          "FM-1 button and encoder control ID ranges do not overlap");

    /* P4 <-> C6 SDIO link protocol invariants */
    CHECK(sizeof(p4_link_hdr_t) == 6, "p4_link_hdr_t is packed to 6 bytes");
    CHECK(P4_SDIO_BUF_SIZE == 4096, "P4_SDIO_BUF_SIZE is 4096 bytes");
    CHECK(P4_LINK_FLAG_CHUNK_CONT == 0x01 && P4_LINK_FLAG_CHUNK_MORE == 0x02,
          "SDIO chunking flags match protocol spec");
    CHECK(P4_LINK_MSG_SD_FW_LIST == 0x12, "P4_LINK_MSG_SD_FW_LIST opcode == 0x12");

    printf("test_fm1_virt: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
