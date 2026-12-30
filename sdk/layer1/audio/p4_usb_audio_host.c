#include "p4synth/p4_usb_audio_host.h"

#include <string.h>
#include <stdio.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "usb/usb_host.h"
#include "hal/usb_dwc_ll.h"

static const char *TAG = "p4_uac_host";

#define USB_CLASS_AUDIO           0x01
#define USB_SUBCLASS_AUDIOSTREAM  0x02
#define USB_CS_INTERFACE          0x24
#define UAC_AS_GENERAL            0x01
#define UAC_FORMAT_TYPE           0x02

#define UAC_RING_FRAMES           2048U /* Power of 2: ~42.6 ms @ 48 kHz */
#define UAC_RING_MASK             (UAC_RING_FRAMES - 1U)
#define UAC_NUM_ISO_URBS          4
#define UAC_PKTS_PER_URB          2     /* 2 ms per URB @ bInterval=4 (HS) or 1 (FS) */

typedef struct {
    bool     found;
    uint8_t  uac_ver;        /* 1 or 2 */
    uint8_t  iface_num;
    uint8_t  alt_setting;
    uint8_t  ep_addr;
    uint16_t ep_mps;
    uint8_t  ep_interval;
    uint8_t  channels;
    uint8_t  subslot_bytes;  /* 2, 3, or 4 */
    uint8_t  bit_res;        /* 16, 24, or 32 */
} uac_stream_info_t;

static p4_usb_audio_host_config_t s_cfg;
static p4_usb_audio_host_status_t s_st;
static usb_host_client_handle_t   s_client = NULL;
static usb_device_handle_t        s_dev_hdl = NULL;
static uint8_t                    s_dev_addr = 0;
static uac_stream_info_t          s_stream;
static usb_transfer_t            *s_iso_xfers[UAC_NUM_ISO_URBS];
static usb_transfer_t            *s_ctrl_xfer = NULL;
static volatile bool              s_dev_gone = false;
static volatile uint8_t           s_pending_addr = 0;

/* Lock-free stereo float32 SPSC ring (written by Core 0 USB ISO cb, read by Core 1 DSP) */
static float    *s_ring_l = NULL;
static float    *s_ring_r = NULL;
static volatile uint32_t s_ring_w = 0;
static volatile uint32_t s_ring_r_idx = 0;

/* Core 1 drift-compensating fractional resampler state (single-precision float32:
 * wraps [0, 1) every sample -> 0.06 ppm precision in 1 RV32F hardware cycle, avoiding
 * ~45-cycle libgcc software double emulation on ESP32-P4 rv32imafc) */
static float  s_frac_pos = 0.0f;
static float  s_hist_l[4] = {0};
static float  s_hist_r[4] = {0};
static bool   s_primed = false;
static float  s_pi_integ = 0.0f;

static void copy_usb_str(char *dst, size_t dst_len, const usb_str_desc_t *desc)
{
    if (!desc || dst_len == 0) return;
    size_t n = (desc->bLength > 2) ? (size_t)((desc->bLength - 2) / 2) : 0;
    if (n >= dst_len) n = dst_len - 1;
    for (size_t i = 0; i < n; i++) {
        uint16_t ch = desc->wData[i];
        dst[i] = (ch < 128) ? (char)ch : '?';
    }
    dst[n] = '\0';
}

/* Parse UAC 1.0 or UAC 2.0 AudioStreaming IN interface from raw config descriptor */
static bool parse_uac_capture_stream(const usb_config_desc_t *cfg, uac_stream_info_t *out)
{
    memset(out, 0, sizeof(*out));
    const uint8_t *p = (const uint8_t *)cfg;
    const uint8_t *end = p + cfg->wTotalLength;

    bool in_as_iface = false;
    uint8_t cur_iface = 0, cur_alt = 0, cur_uac = 1;
    uint8_t cur_ch = 2, cur_subslot = 2, cur_bits = 16;

    while (p + 2 <= end) {
        uint8_t len = p[0];
        uint8_t dtype = p[1];
        if (len < 2 || p + len > end) break;

        if (dtype == USB_B_DESCRIPTOR_TYPE_INTERFACE && len >= 9) {
            const usb_intf_desc_t *intf = (const usb_intf_desc_t *)p;
            if (intf->bInterfaceClass == USB_CLASS_AUDIO &&
                intf->bInterfaceSubClass == USB_SUBCLASS_AUDIOSTREAM &&
                intf->bAlternateSetting > 0 &&
                intf->bNumEndpoints > 0) {
                in_as_iface = true;
                cur_iface = intf->bInterfaceNumber;
                cur_alt = intf->bAlternateSetting;
                cur_uac = (intf->bInterfaceProtocol == 0x20) ? 2 : 1;
                cur_ch = 2;
                cur_subslot = (cur_uac == 2) ? 4 : 2;
                cur_bits = (cur_uac == 2) ? 24 : 16;
            } else {
                in_as_iface = false;
            }
        } else if (in_as_iface && dtype == USB_CS_INTERFACE && len >= 6) {
            uint8_t sub = p[2];
            if (cur_uac == 2 && sub == UAC_AS_GENERAL && len >= 11) {
                /* UAC 2.0 AS_GENERAL: bNrChannels at offset 10 */
                if (p[10] >= 1 && p[10] <= 2) cur_ch = p[10];
            } else if (sub == UAC_FORMAT_TYPE) {
                if (cur_uac == 2 && len >= 6) {
                    /* UAC 2.0 FORMAT_TYPE_I: bFormatType[3]=1, bSubslotSize[4], bBitResolution[5] */
                    if (p[3] == 1) {
                        cur_subslot = p[4];
                        cur_bits = p[5];
                    }
                } else if (cur_uac == 1 && len >= 8) {
                    /* UAC 1.0 FORMAT_TYPE_I: bNrChannels[4], bSubframeSize[5], bBitResolution[6] */
                    if (p[3] == 1) {
                        cur_ch = p[4];
                        cur_subslot = p[5];
                        cur_bits = p[6];
                    }
                }
            }
        } else if (in_as_iface && dtype == USB_B_DESCRIPTOR_TYPE_ENDPOINT && len >= 7) {
            const usb_ep_desc_t *ep = (const usb_ep_desc_t *)p;
            uint8_t xfer_type = ep->bmAttributes & USB_BM_ATTRIBUTES_XFERTYPE_MASK;
            bool is_in = (ep->bEndpointAddress & 0x80) != 0;
            uint16_t mps = USB_EP_DESC_GET_MPS(ep);
            /* Audio data ISO IN endpoint (skip tiny 3-4 byte async feedback endpoints) */
            if (xfer_type == USB_BM_ATTRIBUTES_XFER_ISOC && is_in && mps >= 32) {
                out->found         = true;
                out->uac_ver       = cur_uac;
                out->iface_num     = cur_iface;
                out->alt_setting   = cur_alt;
                out->ep_addr       = ep->bEndpointAddress;
                out->ep_mps        = mps;
                out->ep_interval   = ep->bInterval;
                out->channels      = cur_ch ? cur_ch : 2;
                out->subslot_bytes = cur_subslot;
                out->bit_res       = cur_bits;
                return true;
            }
        }
        p += len;
    }
    return false;
}

static volatile bool              s_ctrl_done = false;

static void ctrl_xfer_cb(usb_transfer_t *xfer)
{
    (void)xfer;
    s_ctrl_done = true;
}

static esp_err_t send_set_interface(usb_device_handle_t dev, uint8_t iface, uint8_t alt)
{
    if (!s_ctrl_xfer) return ESP_ERR_INVALID_STATE;
    usb_setup_packet_t *setup = (usb_setup_packet_t *)s_ctrl_xfer->data_buffer;
    setup->bmRequestType = 0x01; /* Host-to-Device | Standard | Interface */
    setup->bRequest      = 0x0B; /* SET_INTERFACE */
    setup->wValue        = alt;
    setup->wIndex        = iface;
    setup->wLength       = 0;

    s_ctrl_xfer->device_handle    = dev;
    s_ctrl_xfer->bEndpointAddress = 0;
    s_ctrl_xfer->num_bytes        = sizeof(usb_setup_packet_t);
    s_ctrl_xfer->callback         = ctrl_xfer_cb;
    s_ctrl_xfer->timeout_ms       = 1000;

    s_ctrl_done = false;
    esp_err_t err = usb_host_transfer_submit_control(s_client, s_ctrl_xfer);
    if (err != ESP_OK) return err;
    for (int i = 0; i < 100 && !s_ctrl_done; i++) {
        usb_host_client_handle_events(s_client, pdMS_TO_TICKS(10));
    }
    if (!s_ctrl_done) return ESP_ERR_TIMEOUT;
    return (s_ctrl_xfer->status == USB_TRANSFER_STATUS_COMPLETED) ? ESP_OK : ESP_FAIL;
}

static inline float unpack_sample(const uint8_t *src, uint8_t subslot, uint8_t bit_res, int32_t *raw_peak)
{
    int32_t v = 0;
    float scale = 1.0f / 32768.0f;
    if (subslot == 4) {
        v = (int32_t)((uint32_t)src[0] | ((uint32_t)src[1] << 8) |
                      ((uint32_t)src[2] << 16) | ((uint32_t)src[3] << 24));
        /* Standard UAC 2.0 S32_LE puts 24-bit audio in upper bits [31:8] (full int32 range) */
        scale = 1.0f / 2147483648.0f;
        (void)bit_res;
    } else if (subslot == 3) {
        int32_t s24 = (int32_t)((uint32_t)src[0] | ((uint32_t)src[1] << 8) | ((uint32_t)src[2] << 16));
        if (s24 & 0x800000) s24 |= (int32_t)0xFF000000;
        v = s24;
        scale = 1.0f / 8388608.0f;
    } else {
        int16_t s16 = (int16_t)((uint16_t)src[0] | ((uint16_t)src[1] << 8));
        v = s16;
        scale = 1.0f / 32768.0f;
    }
    int32_t av = (v < 0) ? ((v == INT32_MIN) ? INT32_MAX : -v) : v;
    if (av > *raw_peak) *raw_peak = av;
    return (float)v * scale;
}

static void iso_in_cb(usb_transfer_t *xfer)
{
    if (!xfer || s_dev_gone || !s_dev_hdl) return;

    const uint8_t ch = s_stream.channels;
    const uint8_t subslot = s_stream.subslot_bytes;
    const uint8_t bit_res = s_stream.bit_res;
    const size_t frame_bytes = (size_t)ch * (size_t)subslot;

    size_t offset = 0;
    uint32_t w = s_ring_w;
    uint32_t r = __atomic_load_n(&s_ring_r_idx, __ATOMIC_ACQUIRE);
    float pk_l = s_st.peak_l;
    float pk_r = s_st.peak_r;
    int32_t raw_pk = s_st.raw_peak_i32;

    for (int i = 0; i < xfer->num_isoc_packets; i++) {
        const usb_isoc_packet_desc_t *pkt = &xfer->isoc_packet_desc[i];
        if (pkt->status == USB_TRANSFER_STATUS_COMPLETED && pkt->actual_num_bytes >= frame_bytes && frame_bytes > 0) {
            s_st.rx_packets++;
            const uint8_t *buf = xfer->data_buffer + offset;
            if (ch == 2 && subslot == 4) {
                /* Fast path: UAC 2.0 stereo S32_LE (8 bytes/frame -> shift instead of divide, zero per-sample branches) */
                const float k_s32 = 1.0f / 2147483648.0f;
                size_t nframes = (size_t)pkt->actual_num_bytes >> 3;
                for (size_t f = 0; f < nframes; f++) {
                    const uint8_t *fp = buf + (f << 3);
                    int32_t vl = (int32_t)((uint32_t)fp[0] | ((uint32_t)fp[1] << 8) |
                                           ((uint32_t)fp[2] << 16) | ((uint32_t)fp[3] << 24));
                    int32_t vr = (int32_t)((uint32_t)fp[4] | ((uint32_t)fp[5] << 8) |
                                           ((uint32_t)fp[6] << 16) | ((uint32_t)fp[7] << 24));
                    int32_t avl = (vl < 0) ? ((vl == INT32_MIN) ? INT32_MAX : -vl) : vl;
                    int32_t avr = (vr < 0) ? ((vr == INT32_MIN) ? INT32_MAX : -vr) : vr;
                    if (avl > raw_pk) raw_pk = avl;
                    if (avr > raw_pk) raw_pk = avr;
                    float fl = (float)vl * k_s32;
                    float fr = (float)vr * k_s32;
                    float al = fabsf(fl), ar = fabsf(fr);
                    if (al > pk_l) pk_l = al;
                    if (ar > pk_r) pk_r = ar;
                    if ((w - r) < UAC_RING_FRAMES) {
                        uint32_t idx = w & UAC_RING_MASK;
                        s_ring_l[idx] = fl;
                        s_ring_r[idx] = fr;
                        w++;
                        s_st.rx_frames++;
                    } else {
                        s_st.overruns++;
                    }
                }
            } else {
                size_t nframes = pkt->actual_num_bytes / frame_bytes;
                for (size_t f = 0; f < nframes; f++) {
                    const uint8_t *fp = buf + f * frame_bytes;
                    float fl = unpack_sample(fp, subslot, bit_res, &raw_pk);
                    float fr = (ch >= 2) ? unpack_sample(fp + subslot, subslot, bit_res, &raw_pk) : fl;

                    float al = fabsf(fl);
                    float ar = fabsf(fr);
                    if (al > pk_l) pk_l = al;
                    if (ar > pk_r) pk_r = ar;

                    if ((w - r) < UAC_RING_FRAMES) {
                        uint32_t idx = w & UAC_RING_MASK;
                        s_ring_l[idx] = fl;
                        s_ring_r[idx] = fr;
                        w++;
                        s_st.rx_frames++;
                    } else {
                        s_st.overruns++;
                    }
                }
            }
        }
        offset += pkt->num_bytes;
    }

    __atomic_store_n(&s_ring_w, w, __ATOMIC_RELEASE);
    s_st.peak_l = pk_l;
    s_st.peak_r = pk_r;
    s_st.raw_peak_i32 = raw_pk;
    s_st.ring_fill = w - r;

    if (!s_dev_gone && s_dev_hdl) {
        esp_err_t err = usb_host_transfer_submit(xfer);
        if (err == ESP_ERR_NOT_FOUND || err == ESP_ERR_INVALID_STATE) {
            s_dev_gone = true;
        }
    }
}

static void detach_uac_device(void)
{
    s_st.streaming = false;
    s_st.connected = false;
    s_dev_gone = true;
    s_primed = false;

    if (s_dev_hdl) {
        if (s_stream.found) {
            usb_host_endpoint_halt(s_dev_hdl, s_stream.ep_addr);
            usb_host_endpoint_flush(s_dev_hdl, s_stream.ep_addr);
            usb_host_interface_release(s_client, s_dev_hdl, s_stream.iface_num);
        }
        usb_host_device_close(s_client, s_dev_hdl);
        s_dev_hdl = NULL;
    }
    for (int i = 0; i < UAC_NUM_ISO_URBS; i++) {
        if (s_iso_xfers[i]) {
            usb_host_transfer_free(s_iso_xfers[i]);
            s_iso_xfers[i] = NULL;
        }
    }
    s_dev_addr = 0;
    memset(&s_stream, 0, sizeof(s_stream));
    s_st.product_name[0] = '\0';
    ESP_LOGI(TAG, "USB Audio device detached");
}

static void try_attach_uac_device(uint8_t dev_addr)
{
    if (s_dev_hdl) return;
    usb_device_handle_t dev = NULL;
    if (usb_host_device_open(s_client, dev_addr, &dev) != ESP_OK) return;

    const usb_device_desc_t *ddesc = NULL;
    const usb_config_desc_t *cdesc = NULL;
    if (usb_host_get_device_descriptor(dev, &ddesc) != ESP_OK ||
        usb_host_get_active_config_descriptor(dev, &cdesc) != ESP_OK) {
        usb_host_device_close(s_client, dev);
        return;
    }

    uac_stream_info_t info;
    if (!parse_uac_capture_stream(cdesc, &info)) {
        usb_host_device_close(s_client, dev);
        return;
    }

    usb_device_info_t dinfo;
    char pname[64] = "USB Audio";
    if (usb_host_device_info(dev, &dinfo) == ESP_OK && dinfo.str_desc_product) {
        copy_usb_str(pname, sizeof(pname), dinfo.str_desc_product);
    }

    ESP_LOGI(TAG, "Found UAC %u.0 capture [%04X:%04X %s]: iface=%u alt=%u ep=0x%02X mps=%u ch=%u %u-bit (%uB)",
             info.uac_ver, ddesc->idVendor, ddesc->idProduct, pname,
             info.iface_num, info.alt_setting, info.ep_addr, info.ep_mps,
             info.channels, info.bit_res, info.subslot_bytes);

    if (usb_host_interface_claim(s_client, dev, info.iface_num, info.alt_setting) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to claim UAC iface=%u alt=%u", info.iface_num, info.alt_setting);
        usb_host_device_close(s_client, dev);
        return;
    }

    /* Send SET_INTERFACE(iface, alt) so device activates ISO IN streaming */
    esp_err_t serr = send_set_interface(dev, info.iface_num, info.alt_setting);
    if (serr != ESP_OK) {
        ESP_LOGW(TAG, "SET_INTERFACE(%u, %u) returned %s",
                 info.iface_num, info.alt_setting, esp_err_to_name(serr));
    }

    s_dev_hdl  = dev;
    s_dev_addr = dev_addr;
    s_stream   = info;
    s_dev_gone = false;
    s_ring_w = 0;
    s_ring_r_idx = 0;
    s_primed = false;
    s_pi_integ = 0.0f;

    s_st.connected     = true;
    s_st.vid           = ddesc->idVendor;
    s_st.pid           = ddesc->idProduct;
    s_st.uac_version   = info.uac_ver;
    s_st.channels      = info.channels;
    s_st.subslot_bytes = info.subslot_bytes;
    s_st.bit_depth     = info.bit_res;
    s_st.ep_mps        = info.ep_mps;
    s_st.rx_packets    = 0;
    s_st.rx_frames     = 0;
    s_st.overruns      = 0;
    s_st.underruns     = 0;
    s_st.raw_peak_i32  = 0;
    snprintf(s_st.product_name, sizeof(s_st.product_name), "%s", pname);

    size_t total_bytes = (size_t)info.ep_mps * UAC_PKTS_PER_URB;
    int submitted = 0;
    for (int i = 0; i < UAC_NUM_ISO_URBS; i++) {
        if (usb_host_transfer_alloc(total_bytes, UAC_PKTS_PER_URB, &s_iso_xfers[i]) == ESP_OK) {
            usb_transfer_t *x = s_iso_xfers[i];
            x->device_handle    = dev;
            x->bEndpointAddress = info.ep_addr;
            x->num_bytes        = total_bytes;
            x->callback         = iso_in_cb;
            x->context          = NULL;
            for (int p = 0; p < UAC_PKTS_PER_URB; p++) {
                x->isoc_packet_desc[p].num_bytes = info.ep_mps;
            }
            if (usb_host_transfer_submit(x) == ESP_OK) {
                submitted++;
            }
        }
    }

    if (submitted > 0) {
        s_st.streaming = true;
        ESP_LOGI(TAG, "USB Audio Host streaming active (%d ISO URBs x %d pkts = %u B/URB)",
                 submitted, UAC_PKTS_PER_URB, (unsigned)total_bytes);
    } else {
        ESP_LOGE(TAG, "Failed to submit ISO IN transfers!");
        detach_uac_device();
    }
}

static void client_event_cb(const usb_host_client_event_msg_t *msg, void *arg)
{
    (void)arg;
    if (msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV) {
        s_pending_addr = msg->new_dev.address;
    } else if (msg->event == USB_HOST_CLIENT_EVENT_DEV_GONE) {
        if (msg->dev_gone.dev_hdl == s_dev_hdl) {
            s_dev_gone = true;
        }
    }
}

static void usb_host_daemon_task(void *arg)
{
    (void)arg;
    while (1) {
        uint32_t flags = 0;
        usb_host_lib_handle_events(portMAX_DELAY, &flags);
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) {
            usb_host_device_free_all();
        }
    }
}

static void uac_client_task(void *arg)
{
    (void)arg;
    usb_host_client_config_t ccfg = {
        .is_synchronous = false,
        .max_num_event_msg = 8,
        .async = {
            .client_event_callback = client_event_cb,
            .callback_arg = NULL,
        },
    };
    ESP_ERROR_CHECK(usb_host_client_register(&ccfg, &s_client));
    ESP_ERROR_CHECK(usb_host_transfer_alloc(64, 0, &s_ctrl_xfer));

    uint32_t scan_ticks = 0;
    while (1) {
        usb_host_client_handle_events(s_client, pdMS_TO_TICKS(20));

        if (s_dev_gone && s_dev_hdl) {
            detach_uac_device();
        }

        uint8_t addr = s_pending_addr;
        if (addr != 0) {
            s_pending_addr = 0;
            vTaskDelay(pdMS_TO_TICKS(60));
            try_attach_uac_device(addr);
        }

        /* Periodic bus scan for already-attached devices on boot */
        if (!s_dev_hdl && (++scan_ticks % 25) == 0) {
            uint8_t addrs[8];
            int num = 0;
            if (usb_host_device_addr_list_fill(8, addrs, &num) == ESP_OK) {
                for (int i = 0; i < num && !s_dev_hdl; i++) {
                    try_attach_uac_device(addrs[i]);
                }
            }
        }
    }
}

esp_err_t p4_usb_audio_host_start(const p4_usb_audio_host_config_t *cfg)
{
    s_cfg = cfg ? *cfg : (p4_usb_audio_host_config_t)P4_USB_AUDIO_HOST_CONFIG_DEFAULT();
    memset(&s_st, 0, sizeof(s_st));

    s_ring_l = (float *)heap_caps_calloc(UAC_RING_FRAMES, sizeof(float), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    s_ring_r = (float *)heap_caps_calloc(UAC_RING_FRAMES, sizeof(float), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!s_ring_l || !s_ring_r) {
        return ESP_ERR_NO_MEM;
    }

    if (s_cfg.install_usb_host) {
        usb_host_config_t hcfg = {
            .skip_phy_setup = false,
            .root_port_unpowered = true,
            .intr_flags = ESP_INTR_FLAG_LOWMED,
        };
        esp_err_t err = usb_host_install(&hcfg);
        if (err == ESP_OK) {
            if (s_cfg.force_full_speed) {
                usb_dwc_ll_hcfg_set_fsls_supp_only(USB_DWC_LL_GET_HW(0));
            }
            vTaskDelay(pdMS_TO_TICKS(80));
            ESP_ERROR_CHECK(usb_host_lib_set_root_port_power(true));
            xTaskCreatePinnedToCore(usb_host_daemon_task, "uac_usb_lib", 4096, NULL, 10, NULL, 0);
        } else if (err != ESP_ERR_INVALID_STATE) {
            return err;
        }
    }

    xTaskCreatePinnedToCore(uac_client_task, "uac_host_cli", 4096, NULL, 9, NULL, 0);
    return ESP_OK;
}

void p4_usb_audio_host_get_status(p4_usb_audio_host_status_t *out)
{
    if (!out) return;
    *out = s_st;
    /* Decay peak meters softly so UI reads fresh peaks */
    s_st.peak_l *= 0.65f;
    s_st.peak_r *= 0.65f;
}

static inline float IRAM_ATTR hermite4(float y0, float y1, float y2, float y3, float t)
{
    float c0 = y1;
    float c1 = 0.5f * (y2 - y0);
    float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

size_t IRAM_ATTR p4_usb_audio_host_read(float *left, float *right, size_t num_frames)
{
    if (!left || !right || num_frames == 0) return 0;
    if (!s_st.streaming || !s_ring_l || !s_ring_r) {
        memset(left, 0, num_frames * sizeof(float));
        memset(right, 0, num_frames * sizeof(float));
        return 0;
    }

    uint32_t w = __atomic_load_n(&s_ring_w, __ATOMIC_ACQUIRE);
    uint32_t r = s_ring_r_idx;
    uint32_t avail = w - r;
    const uint32_t target = s_cfg.target_fill_frames ? s_cfg.target_fill_frames : 192U;

    if (!s_primed) {
        if (avail < target) {
            memset(left, 0, num_frames * sizeof(float));
            memset(right, 0, num_frames * sizeof(float));
            return 0;
        }
        /* Prime 4-sample Hermite history */
        for (int k = 0; k < 4; k++) {
            uint32_t idx = (r++) & UAC_RING_MASK;
            s_hist_l[k] = s_ring_l[idx];
            s_hist_r[k] = s_ring_r[idx];
        }
        __atomic_store_n(&s_ring_r_idx, r, __ATOMIC_RELEASE);
        s_frac_pos = 0.0f;
        s_pi_integ = 0.0f;
        s_primed = true;
        avail = w - r;
    }

    /* PI controller nudges resampling step by +-0.25% to lock ring fill to target (single-precision RV32F) */
    float err = (float)((int32_t)avail - (int32_t)target);
    s_pi_integ += err * 1.5e-8f;
    if (s_pi_integ > 0.002f) s_pi_integ = 0.002f;
    if (s_pi_integ < -0.002f) s_pi_integ = -0.002f;
    float step = 1.0f + (err * 6.0e-6f + s_pi_integ);
    if (step < 0.996f) step = 0.996f;
    if (step > 1.004f) step = 1.004f;

    for (size_t i = 0; i < num_frames; i++) {
        while (s_frac_pos >= 1.0f) {
            s_frac_pos -= 1.0f;
            if (r != w) {
                uint32_t idx = (r++) & UAC_RING_MASK;
                s_hist_l[0] = s_hist_l[1]; s_hist_l[1] = s_hist_l[2]; s_hist_l[2] = s_hist_l[3];
                s_hist_r[0] = s_hist_r[1]; s_hist_r[1] = s_hist_r[2]; s_hist_r[2] = s_hist_r[3];
                s_hist_l[3] = s_ring_l[idx];
                s_hist_r[3] = s_ring_r[idx];
            } else {
                s_st.underruns++;
                s_hist_l[0] = s_hist_l[1]; s_hist_l[1] = s_hist_l[2]; s_hist_l[2] = s_hist_l[3];
                s_hist_r[0] = s_hist_r[1]; s_hist_r[1] = s_hist_r[2]; s_hist_r[2] = s_hist_r[3];
                s_hist_l[3] = 0.0f;
                s_hist_r[3] = 0.0f;
            }
        }
        float t = s_frac_pos;
        left[i]  = hermite4(s_hist_l[0], s_hist_l[1], s_hist_l[2], s_hist_l[3], t);
        right[i] = hermite4(s_hist_r[0], s_hist_r[1], s_hist_r[2], s_hist_r[3], t);
        s_frac_pos += step;
    }

    __atomic_store_n(&s_ring_r_idx, r, __ATOMIC_RELEASE);
    return num_frames;
}
