#include "p4synth/p4_usb_midi.h"
#include "p4synth/p4_audio.h"

#include <string.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "usb/usb_host.h"
#include "hal/usb_dwc_ll.h"

static const char *TAG = "p4_usb_midi";

#define USB_CLASS_AUDIO          0x01
#define USB_SUBCLASS_MIDISTREAM  0x03

static p4_usb_midi_config_t s_cfg;
static p4_usb_midi_status_t s_status;
static usb_host_client_handle_t s_client_hdl = NULL;
static usb_device_handle_t s_dev_hdl = NULL;
static usb_transfer_t *s_in_xfer = NULL;
static usb_transfer_t *s_out_xfer = NULL;
static uint8_t s_tx_ring[64][4];
static volatile uint8_t s_tx_head = 0;
static volatile uint8_t s_tx_tail = 0;
static volatile bool s_out_busy = false;
static uint8_t s_midi_iface = 0;
static uint8_t s_in_ep = 0;
static uint16_t s_in_mps = 64;
static uint8_t s_out_ep = 0;
static uint16_t s_out_mps = 64;
static volatile uint8_t s_pending_addrs[8];
static volatile uint8_t s_pending_head = 0;
static volatile uint8_t s_pending_tail = 0;
static volatile bool s_dev_gone = false;
static volatile bool s_need_ep_recover = false;

static void copy_usb_str_desc(char *dst, size_t dst_len, const usb_str_desc_t *desc)
{
    if (!desc || dst_len == 0) return;
    size_t nchars = (desc->bLength > 2) ? (size_t)((desc->bLength - 2) / 2) : 0;
    if (nchars >= dst_len) nchars = dst_len - 1;
    for (size_t i = 0; i < nchars; i++) {
        uint16_t ch = desc->wData[i];
        dst[i] = (ch < 128) ? (char)ch : '?';
    }
    dst[nchars] = '\0';
}

static void decode_usb_midi_packet(const uint8_t pkt[4])
{
    uint8_t cin = pkt[0] & 0x0F;
    uint8_t status = pkt[1];
    uint8_t d1 = pkt[2];
    uint8_t d2 = pkt[3];

    p4_event_t ev = {0};
    ev.channel = status & 0x0F;

    switch (cin) {
        case 0x08: /* Note Off */
            ev.type = P4_EVT_NOTE_OFF;
            ev.id = d1 & 0x7F;
            ev.value = (float)(d2 & 0x7F) / 127.0f;
            break;
        case 0x09: /* Note On (vel=0 means Note Off) */
            ev.id = d1 & 0x7F;
            if ((d2 & 0x7F) == 0) {
                ev.type = P4_EVT_NOTE_OFF;
                ev.value = 0.0f;
            } else {
                ev.type = P4_EVT_NOTE_ON;
                ev.value = (float)(d2 & 0x7F) / 127.0f;
            }
            break;
        case 0x0A: /* Poly Aftertouch */
            ev.type = P4_EVT_POLY_AFTERTOUCH;
            ev.id = d1 & 0x7F;
            ev.value = (float)(d2 & 0x7F) / 127.0f;
            break;
        case 0x0B: /* Control Change */
            ev.type = P4_EVT_CC;
            ev.id = d1 & 0x7F;
            ev.value = (float)(d2 & 0x7F) / 127.0f;
            break;
        case 0x0C: /* Program Change */
            ev.type = P4_EVT_PROGRAM_CHANGE;
            ev.id = d1 & 0x7F;
            ev.value = 1.0f;
            break;
        case 0x0D: /* Channel Pressure */
            ev.type = P4_EVT_CHANNEL_PRESSURE;
            ev.id = 0;
            ev.value = (float)(d1 & 0x7F) / 127.0f;
            break;
        case 0x0E: { /* Pitch Bend (14-bit, center 8192) */
            int val14 = ((int)(d2 & 0x7F) << 7) | (int)(d1 & 0x7F);
            ev.type = P4_EVT_PITCH_BEND;
            ev.id = 0;
            ev.value = (float)(val14 - 8192) / 8192.0f;
            break;
        }
        case 0x0F: /* Single-byte realtime */
            if (status == 0xF8) ev.type = P4_EVT_CLOCK;
            else if (status == 0xFA) ev.type = P4_EVT_START;
            else if (status == 0xFB) ev.type = P4_EVT_CONTINUE;
            else if (status == 0xFC) ev.type = P4_EVT_STOP;
            break;
        default:
            return;
    }

    if (ev.type == P4_EVT_NONE) {
        return;
    }

    s_status.rx_packets++;
    if (s_cfg.forward_to_audio) {
        p4_audio_post_event(&ev);
    }
    if (s_cfg.event_cb) {
        s_cfg.event_cb(&ev, pkt, s_cfg.user_ctx);
    }
}

static void midi_in_transfer_cb(usb_transfer_t *xfer)
{
    if (xfer->status == USB_TRANSFER_STATUS_COMPLETED) {
        for (size_t off = 0; off + 4 <= xfer->actual_num_bytes; off += 4) {
            const uint8_t *pkt = &xfer->data_buffer[off];
            if (pkt[0] != 0) {
                decode_usb_midi_packet(pkt);
            }
        }
    }

    /* Resubmit immediately while device is attached; recover automatically on STALL/ERROR */
    if (!s_dev_gone && s_dev_hdl != NULL) {
        if (xfer->status == USB_TRANSFER_STATUS_COMPLETED ||
            xfer->status == USB_TRANSFER_STATUS_TIMED_OUT) {
            if (usb_host_transfer_submit(xfer) != ESP_OK) {
                s_need_ep_recover = true;
            }
        } else if (xfer->status == USB_TRANSFER_STATUS_STALL ||
                   xfer->status == USB_TRANSFER_STATUS_ERROR ||
                   xfer->status == USB_TRANSFER_STATUS_OVERFLOW) {
            ESP_LOGW(TAG, "USB-MIDI IN xfer status=%d — scheduling endpoint recovery", (int)xfer->status);
            s_need_ep_recover = true;
        }
    }
}

static void kick_midi_out_tx(void)
{
    if (s_out_busy || !s_dev_hdl || !s_out_xfer || s_dev_gone) return;
    if (s_tx_tail == s_tx_head) return;

    /* Batch up to out_mps bytes (multiple 4-byte USB-MIDI packets) into one Bulk OUT transfer */
    size_t max_pkts = s_out_mps / 4u;
    if (max_pkts == 0) max_pkts = 1;
    size_t count = 0;
    while (count < max_pkts && s_tx_tail != s_tx_head) {
        memcpy(&s_out_xfer->data_buffer[count * 4u], s_tx_ring[s_tx_tail], 4);
        s_tx_tail = (uint8_t)((s_tx_tail + 1u) & 63u);
        count++;
    }
    if (count == 0) return;

    s_out_xfer->num_bytes = (int)(count * 4u);
    s_out_busy = true;
    if (usb_host_transfer_submit(s_out_xfer) != ESP_OK) {
        s_out_busy = false;
    } else {
        s_status.tx_packets += (uint32_t)count;
    }
}

static void midi_out_transfer_cb(usb_transfer_t *xfer)
{
    (void)xfer;
    s_out_busy = false;
    kick_midi_out_tx();
}

static bool find_midi_streaming_endpoints(const usb_config_desc_t *cfg_desc,
                                          uint8_t *out_iface,
                                          uint8_t *out_in_ep,
                                          uint16_t *out_in_mps,
                                          uint8_t *out_out_ep,
                                          uint16_t *out_out_mps)
{
    int offset = 0;
    const usb_standard_desc_t *desc = (const usb_standard_desc_t *)cfg_desc;
    bool in_midi_iface = false;
    uint8_t cur_iface = 0;
    bool found_in = false;
    *out_in_ep = 0;
    *out_out_ep = 0;

    while ((desc = usb_parse_next_descriptor(desc, cfg_desc->wTotalLength, &offset)) != NULL) {
        if (desc->bDescriptorType == USB_B_DESCRIPTOR_TYPE_INTERFACE) {
            const usb_intf_desc_t *intf = (const usb_intf_desc_t *)desc;
            if (found_in) break;
            in_midi_iface = (intf->bInterfaceClass == USB_CLASS_AUDIO &&
                             intf->bInterfaceSubClass == USB_SUBCLASS_MIDISTREAM);
            cur_iface = intf->bInterfaceNumber;
        } else if (in_midi_iface && desc->bDescriptorType == USB_B_DESCRIPTOR_TYPE_ENDPOINT) {
            const usb_ep_desc_t *ep = (const usb_ep_desc_t *)desc;
            bool is_in = (ep->bEndpointAddress & USB_B_ENDPOINT_ADDRESS_EP_DIR_MASK) != 0;
            bool is_bulk = (ep->bmAttributes & USB_BM_ATTRIBUTES_XFERTYPE_MASK) == USB_BM_ATTRIBUTES_XFER_BULK;
            if (is_bulk && is_in && !found_in) {
                *out_iface = cur_iface;
                *out_in_ep = ep->bEndpointAddress;
                *out_in_mps = ep->wMaxPacketSize > 0 ? ep->wMaxPacketSize : 64;
                found_in = true;
            } else if (is_bulk && !is_in && *out_out_ep == 0) {
                *out_out_ep = ep->bEndpointAddress;
                *out_out_mps = ep->wMaxPacketSize > 0 ? ep->wMaxPacketSize : 64;
            }
        }
    }
    return found_in;
}

static void close_active_device(void)
{
    if (s_in_xfer) {
        usb_host_transfer_free(s_in_xfer);
        s_in_xfer = NULL;
    }
    if (s_out_xfer) {
        usb_host_transfer_free(s_out_xfer);
        s_out_xfer = NULL;
    }
    if (s_dev_hdl) {
        usb_host_interface_release(s_client_hdl, s_dev_hdl, s_midi_iface);
        usb_host_device_close(s_client_hdl, s_dev_hdl);
        s_dev_hdl = NULL;
    }
    s_status.connected = false;
    s_status.has_out_ep = false;
    s_out_ep = 0;
    s_out_busy = false;
    s_tx_head = 0;
    s_tx_tail = 0;
    s_status.vid = 0;
    s_status.pid = 0;
    s_status.product_name[0] = '\0';
    s_dev_gone = false;
    ESP_LOGI(TAG, "USB-MIDI controller disconnected");
}

static void open_midi_device(uint8_t dev_addr)
{
    if (s_dev_hdl != NULL) {
        return; /* Already bound to a MIDI controller */
    }

    usb_device_handle_t dev = NULL;
    if (usb_host_device_open(s_client_hdl, dev_addr, &dev) != ESP_OK) {
        return;
    }

    const usb_device_desc_t *dev_desc = NULL;
    const usb_config_desc_t *cfg_desc = NULL;
    if (usb_host_get_device_descriptor(dev, &dev_desc) != ESP_OK ||
        usb_host_get_active_config_descriptor(dev, &cfg_desc) != ESP_OK) {
        usb_host_device_close(s_client_hdl, dev);
        return;
    }

    uint8_t iface = 0, ep = 0, out_ep = 0;
    uint16_t mps = 64, out_mps = 64;
    if (!find_midi_streaming_endpoints(cfg_desc, &iface, &ep, &mps, &out_ep, &out_mps)) {
        ESP_LOGD(TAG, "USB device addr=%u (VID=0x%04X PID=0x%04X) has no MIDIStreaming interface",
                 dev_addr, dev_desc->idVendor, dev_desc->idProduct);
        usb_host_device_close(s_client_hdl, dev);
        return;
    }

    if (usb_host_interface_claim(s_client_hdl, dev, iface, 0) != ESP_OK) {
        ESP_LOGW(TAG, "Failed to claim MIDIStreaming interface %u", iface);
        usb_host_device_close(s_client_hdl, dev);
        return;
    }

    usb_device_info_t info;
    memset(&info, 0, sizeof(info));
    usb_host_device_info(dev, &info);

    s_dev_hdl = dev;
    s_midi_iface = iface;
    s_in_ep = ep;
    s_in_mps = mps;
    s_out_ep = out_ep;
    s_out_mps = out_mps;
    s_dev_gone = false;
    s_need_ep_recover = false;

    /* Reset endpoint halt/toggle state cleanly (critical after warm P4 firmware re-flash!) */
    usb_host_endpoint_halt(dev, ep);
    usb_host_endpoint_flush(dev, ep);
    usb_host_endpoint_clear(dev, ep);
    if (out_ep != 0) {
        usb_host_endpoint_halt(dev, out_ep);
        usb_host_endpoint_flush(dev, out_ep);
        usb_host_endpoint_clear(dev, out_ep);
        if (usb_host_transfer_alloc(out_mps, 0, &s_out_xfer) == ESP_OK) {
            s_out_xfer->device_handle = s_dev_hdl;
            s_out_xfer->bEndpointAddress = s_out_ep;
            s_out_xfer->callback = midi_out_transfer_cb;
            s_out_xfer->context = NULL;
        }
    }

    s_status.connected = true;
    s_status.has_out_ep = (s_out_xfer != NULL);
    s_status.vid = dev_desc->idVendor;
    s_status.pid = dev_desc->idProduct;
    if (info.str_desc_product) {
        copy_usb_str_desc(s_status.product_name, sizeof(s_status.product_name), info.str_desc_product);
    } else {
        snprintf(s_status.product_name, sizeof(s_status.product_name),
                 "USB-MIDI %04X:%04X", dev_desc->idVendor, dev_desc->idProduct);
    }

    ESP_LOGI(TAG, "Connected USB-MIDI controller: '%s' (VID=0x%04X PID=0x%04X, if=%u, ep=0x%02X, mps=%u)",
             s_status.product_name, s_status.vid, s_status.pid, iface, ep, mps);

    if (usb_host_transfer_alloc(mps, 0, &s_in_xfer) == ESP_OK) {
        s_in_xfer->device_handle = s_dev_hdl;
        s_in_xfer->bEndpointAddress = s_in_ep;
        s_in_xfer->callback = midi_in_transfer_cb;
        s_in_xfer->context = NULL;
        s_in_xfer->num_bytes = mps;
        if (usb_host_transfer_submit(s_in_xfer) != ESP_OK) {
            s_need_ep_recover = true;
        }
    }
}

static void client_event_cb(const usb_host_client_event_msg_t *event_msg, void *arg)
{
    (void)arg;
    if (event_msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV) {
        uint8_t next = (uint8_t)((s_pending_head + 1u) & 7u);
        if (next != s_pending_tail) {
            s_pending_addrs[s_pending_head] = event_msg->new_dev.address;
            s_pending_head = next;
        }
    } else if (event_msg->event == USB_HOST_CLIENT_EVENT_DEV_GONE) {
        if (event_msg->dev_gone.dev_hdl == s_dev_hdl) {
            s_dev_gone = true;
        }
    }
}

static void usb_host_daemon_task(void *arg)
{
    (void)arg;
    while (1) {
        uint32_t event_flags = 0;
        usb_host_lib_handle_events(portMAX_DELAY, &event_flags);
        if (event_flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) {
            usb_host_device_free_all();
        }
    }
}

static void usb_midi_client_task(void *arg)
{
    (void)arg;
    usb_host_client_config_t client_cfg = {
        .is_synchronous = false,
        .max_num_event_msg = 16,
        .async = {
            .client_event_callback = client_event_cb,
            .callback_arg = NULL,
        },
    };
    ESP_ERROR_CHECK(usb_host_client_register(&client_cfg, &s_client_hdl));
    ESP_LOGI(TAG, "USB-MIDI 1.0 Host ready (waiting for class-compliant controller...)");

    /* Probe any USB devices that already enumerated before client registration */
    uint8_t existing[8] = {0};
    int num_existing = 0;
    if (usb_host_device_addr_list_fill(8, existing, &num_existing) == ESP_OK) {
        for (int i = 0; i < num_existing; i++) {
            open_midi_device(existing[i]);
        }
    }

    while (1) {
        usb_host_client_handle_events(s_client_hdl, pdMS_TO_TICKS(4));

        while (s_pending_tail != s_pending_head) {
            uint8_t addr = s_pending_addrs[s_pending_tail];
            s_pending_tail = (uint8_t)((s_pending_tail + 1u) & 7u);
            open_midi_device(addr);
        }
        if (s_need_ep_recover && s_dev_hdl && s_in_xfer && !s_dev_gone) {
            s_need_ep_recover = false;
            vTaskDelay(pdMS_TO_TICKS(20));
            usb_host_endpoint_halt(s_dev_hdl, s_in_ep);
            usb_host_endpoint_flush(s_dev_hdl, s_in_ep);
            usb_host_endpoint_clear(s_dev_hdl, s_in_ep);
            if (usb_host_transfer_submit(s_in_xfer) == ESP_OK) {
                ESP_LOGI(TAG, "USB-MIDI IN endpoint recovered and resubmitted");
            }
        }
        if (s_dev_gone) {
            close_active_device();
        } else {
            kick_midi_out_tx();
        }
    }
}

esp_err_t p4_usb_midi_start(const p4_usb_midi_config_t *config)
{
    s_cfg = config ? *config : (p4_usb_midi_config_t)P4_USB_MIDI_CONFIG_DEFAULT();
    memset(&s_status, 0, sizeof(s_status));
    s_tx_head = 0;
    s_tx_tail = 0;
    s_out_busy = false;

    usb_host_config_t host_cfg = {
        .skip_phy_setup = false,
        .root_port_unpowered = true,
        .intr_flags = ESP_INTR_FLAG_LOWMED,
    };
    ESP_ERROR_CHECK(usb_host_install(&host_cfg));

    /* Force DWC2 HS controller to Full/Low-Speed before powering root port so the
     * Waveshare Rev 1.2 CH334 hub enumerates as Full-Speed and Full-Speed USB-MIDI
     * controllers (e.g. Akai MPK Mini Mk4) work on all hub ports without TT!
     * Hold root port briefly unpowered (80 ms) so warm P4 firmware flashes always
     * trigger a clean USB bus reset on the hub & attached MIDI controller. */
    usb_dwc_ll_hcfg_set_fsls_supp_only(USB_DWC_LL_GET_HW(0));
    vTaskDelay(pdMS_TO_TICKS(80));
    ESP_ERROR_CHECK(usb_host_lib_set_root_port_power(true));

    xTaskCreatePinnedToCore(usb_host_daemon_task, "usb_host_lib", 4096, NULL, 10, NULL, 0);
    xTaskCreatePinnedToCore(usb_midi_client_task, "usb_midi_cli", 4096, NULL, 9, NULL, 0);
    return ESP_OK;
}

void p4_usb_midi_get_status(p4_usb_midi_status_t *out)
{
    if (out) {
        *out = s_status;
    }
}

esp_err_t p4_usb_midi_send_packet(const uint8_t pkt[4])
{
    if (!pkt || !s_dev_hdl || !s_out_xfer || s_dev_gone) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t next = (uint8_t)((s_tx_head + 1u) & 63u);
    if (next == s_tx_tail) {
        return ESP_ERR_NO_MEM; /* Non-blocking drop if TX queue is full */
    }
    memcpy(s_tx_ring[s_tx_head], pkt, 4);
    s_tx_head = next;
    return ESP_OK;
}

esp_err_t p4_usb_midi_send_note_on(uint8_t ch, uint8_t note, uint8_t vel)
{
    uint8_t pkt[4] = { 0x09, (uint8_t)(0x90 | (ch & 0x0F)), (uint8_t)(note & 0x7F), (uint8_t)(vel & 0x7F) };
    return p4_usb_midi_send_packet(pkt);
}

esp_err_t p4_usb_midi_send_note_off(uint8_t ch, uint8_t note, uint8_t vel)
{
    uint8_t pkt[4] = { 0x08, (uint8_t)(0x80 | (ch & 0x0F)), (uint8_t)(note & 0x7F), (uint8_t)(vel & 0x7F) };
    return p4_usb_midi_send_packet(pkt);
}

esp_err_t p4_usb_midi_send_cc(uint8_t ch, uint8_t cc, uint8_t value)
{
    uint8_t pkt[4] = { 0x0B, (uint8_t)(0xB0 | (ch & 0x0F)), (uint8_t)(cc & 0x7F), (uint8_t)(value & 0x7F) };
    return p4_usb_midi_send_packet(pkt);
}

esp_err_t p4_usb_midi_send_realtime(uint8_t status_byte)
{
    uint8_t pkt[4] = { 0x0F, status_byte, 0, 0 };
    return p4_usb_midi_send_packet(pkt);
}

esp_err_t p4_usb_midi_send_sysex(const uint8_t *data, size_t len)
{
    if (!data || len == 0) return ESP_ERR_INVALID_ARG;
    size_t off = 0;
    while (off < len) {
        size_t rem = len - off;
        uint8_t pkt[4] = {0};
        if (rem > 3) {
            pkt[0] = 0x04; /* SysEx starts or continues (3 bytes) */
            pkt[1] = data[off]; pkt[2] = data[off + 1]; pkt[3] = data[off + 2];
            off += 3;
        } else if (rem == 3) {
            pkt[0] = 0x07; /* SysEx ends with 3 bytes */
            pkt[1] = data[off]; pkt[2] = data[off + 1]; pkt[3] = data[off + 2];
            off += 3;
        } else if (rem == 2) {
            pkt[0] = 0x06; /* SysEx ends with 2 bytes */
            pkt[1] = data[off]; pkt[2] = data[off + 1];
            off += 2;
        } else {
            pkt[0] = 0x05; /* SysEx ends with 1 byte */
            pkt[1] = data[off];
            off += 1;
        }
        esp_err_t err = p4_usb_midi_send_packet(pkt);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}
