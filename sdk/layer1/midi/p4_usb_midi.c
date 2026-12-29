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

typedef struct {
    bool active;
    uint8_t dev_addr;
    usb_device_handle_t dev_hdl;
    usb_transfer_t *in_xfer;
    usb_transfer_t *out_xfer;
    uint8_t tx_ring[64][4];
    volatile uint8_t tx_head;
    volatile uint8_t tx_tail;
    volatile bool out_busy;
    uint8_t midi_iface;
    uint8_t in_ep;
    uint16_t in_mps;
    uint8_t out_ep;
    uint16_t out_mps;
    uint16_t vid;
    uint16_t pid;
    char product_name[64];
    volatile bool dev_gone;
    volatile bool need_ep_recover;
} usb_midi_dev_t;

static p4_usb_midi_config_t s_cfg;
static p4_usb_midi_status_t s_status;
static usb_host_client_handle_t s_client_hdl = NULL;
static usb_midi_dev_t s_devs[P4_USB_MIDI_MAX_DEVS];
static volatile uint8_t s_pending_addrs[16];
static volatile uint8_t s_pending_head = 0;
static volatile uint8_t s_pending_tail = 0;
static uint32_t s_non_midi_addr_mask = 0; /* Bitmask of non-MIDI USB addresses (e.g. hub) */

static void refresh_aggregate_status(void)
{
    uint8_t cnt = 0;
    bool any_out = false;
    int primary = -1;
    for (int i = 0; i < P4_USB_MIDI_MAX_DEVS; i++) {
        if (s_devs[i].active && s_devs[i].dev_hdl && !s_devs[i].dev_gone) {
            cnt++;
            if (s_devs[i].out_xfer) any_out = true;
            if (primary < 0) primary = i;
        }
    }
    s_status.connected_count = cnt;
    s_status.connected = (cnt > 0);
    s_status.has_out_ep = any_out;
    if (primary >= 0) {
        s_status.vid = s_devs[primary].vid;
        s_status.pid = s_devs[primary].pid;
        if (cnt == 1) {
            snprintf(s_status.product_name, sizeof(s_status.product_name), "%s", s_devs[primary].product_name);
        } else {
            snprintf(s_status.product_name, sizeof(s_status.product_name), "%.50s +%u",
                     s_devs[primary].product_name, (unsigned)((cnt - 1) & 0x0Fu));
        }
    } else {
        s_status.vid = 0;
        s_status.pid = 0;
        s_status.product_name[0] = '\0';
    }
}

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
    usb_midi_dev_t *d = (usb_midi_dev_t *)xfer->context;
    if (!d) return;

    if (xfer->status == USB_TRANSFER_STATUS_COMPLETED) {
        for (size_t off = 0; off + 4 <= xfer->actual_num_bytes; off += 4) {
            const uint8_t *pkt = &xfer->data_buffer[off];
            if (pkt[0] != 0) {
                decode_usb_midi_packet(pkt);
            }
        }
    }

    /* Resubmit immediately while device is attached; mark gone on NO_DEVICE, recover on STALL */
    if (d->active && !d->dev_gone && d->dev_hdl != NULL) {
        if (xfer->status == USB_TRANSFER_STATUS_NO_DEVICE) {
            d->dev_gone = true;
        } else if (xfer->status == USB_TRANSFER_STATUS_COMPLETED ||
                   xfer->status == USB_TRANSFER_STATUS_TIMED_OUT) {
            if (usb_host_transfer_submit(xfer) != ESP_OK) {
                d->need_ep_recover = true;
            }
        } else if (xfer->status != USB_TRANSFER_STATUS_CANCELED) {
            ESP_LOGW(TAG, "USB-MIDI [%s] IN xfer status=%d — scheduling endpoint recovery",
                     d->product_name, (int)xfer->status);
            d->need_ep_recover = true;
        }
    }
}

static void kick_midi_out_tx_dev(usb_midi_dev_t *d)
{
    if (!d || !d->active || d->out_busy || !d->dev_hdl || !d->out_xfer || d->dev_gone) return;
    if (d->tx_tail == d->tx_head) return;

    size_t max_pkts = d->out_mps / 4u;
    if (max_pkts == 0) max_pkts = 1;
    size_t count = 0;
    while (count < max_pkts && d->tx_tail != d->tx_head) {
        memcpy(&d->out_xfer->data_buffer[count * 4u], d->tx_ring[d->tx_tail], 4);
        d->tx_tail = (uint8_t)((d->tx_tail + 1u) & 63u);
        count++;
    }
    if (count == 0) return;

    d->out_xfer->num_bytes = (int)(count * 4u);
    d->out_busy = true;
    if (usb_host_transfer_submit(d->out_xfer) != ESP_OK) {
        d->out_busy = false;
    } else {
        s_status.tx_packets += (uint32_t)count;
    }
}

static void midi_out_transfer_cb(usb_transfer_t *xfer)
{
    usb_midi_dev_t *d = (usb_midi_dev_t *)xfer->context;
    if (!d) return;
    d->out_busy = false;
    kick_midi_out_tx_dev(d);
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

static void close_device_slot(usb_midi_dev_t *d)
{
    if (!d) return;
    ESP_LOGI(TAG, "USB-MIDI controller disconnected: '%s' (addr=%u)", d->product_name, d->dev_addr);
    if (d->dev_addr > 0 && d->dev_addr < 32) {
        s_non_midi_addr_mask &= ~(1UL << d->dev_addr);
    }
    if (d->dev_hdl) {
        /* Halt & flush endpoints first so any in-flight URBs complete before interface release */
        if (d->in_ep) {
            usb_host_endpoint_halt(d->dev_hdl, d->in_ep);
            usb_host_endpoint_flush(d->dev_hdl, d->in_ep);
        }
        if (d->out_ep) {
            usb_host_endpoint_halt(d->dev_hdl, d->out_ep);
            usb_host_endpoint_flush(d->dev_hdl, d->out_ep);
        }
        usb_host_client_handle_events(s_client_hdl, pdMS_TO_TICKS(15));
    }
    if (d->in_xfer) {
        usb_host_transfer_free(d->in_xfer);
        d->in_xfer = NULL;
    }
    if (d->out_xfer) {
        usb_host_transfer_free(d->out_xfer);
        d->out_xfer = NULL;
    }
    if (d->dev_hdl) {
        usb_host_interface_release(s_client_hdl, d->dev_hdl, d->midi_iface);
        usb_host_device_close(s_client_hdl, d->dev_hdl);
        d->dev_hdl = NULL;
    }
    memset(d, 0, sizeof(*d));
    refresh_aggregate_status();
}

static void open_midi_device(uint8_t dev_addr)
{
    /* Avoid opening an already-bound address and find a free hub slot */
    int free_idx = -1;
    for (int i = 0; i < P4_USB_MIDI_MAX_DEVS; i++) {
        if (s_devs[i].active && s_devs[i].dev_addr == dev_addr) {
            if (!s_devs[i].dev_gone) return;
            close_device_slot(&s_devs[i]);
        }
        if (!s_devs[i].active && free_idx < 0) free_idx = i;
    }
    if (free_idx < 0) {
        ESP_LOGW(TAG, "All %d USB-MIDI hub slots occupied; ignoring addr=%u",
                 P4_USB_MIDI_MAX_DEVS, dev_addr);
        return;
    }

    usb_device_handle_t dev = NULL;
    esp_err_t err = usb_host_device_open(s_client_hdl, dev_addr, &dev);
    if (err != ESP_OK) {
        /* Brief retry for newly hot-plugged devices still finishing hub enumeration */
        vTaskDelay(pdMS_TO_TICKS(40));
        err = usb_host_device_open(s_client_hdl, dev_addr, &dev);
        if (err != ESP_OK) return;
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
        if (dev_addr > 0 && dev_addr < 32) {
            s_non_midi_addr_mask |= (1UL << dev_addr);
        }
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

    usb_midi_dev_t *d = &s_devs[free_idx];
    memset(d, 0, sizeof(*d));
    d->active = true;
    d->dev_addr = dev_addr;
    d->dev_hdl = dev;
    d->midi_iface = iface;
    d->in_ep = ep;
    d->in_mps = mps;
    d->out_ep = out_ep;
    d->out_mps = out_mps;
    d->vid = dev_desc->idVendor;
    d->pid = dev_desc->idProduct;

    if (info.str_desc_product) {
        copy_usb_str_desc(d->product_name, sizeof(d->product_name), info.str_desc_product);
    } else {
        snprintf(d->product_name, sizeof(d->product_name),
                 "USB-MIDI %04X:%04X", dev_desc->idVendor, dev_desc->idProduct);
    }

    /* Reset endpoint halt/toggle state cleanly (critical after warm P4 firmware re-flash!) */
    usb_host_endpoint_halt(dev, ep);
    usb_host_endpoint_flush(dev, ep);
    usb_host_endpoint_clear(dev, ep);
    if (out_ep != 0) {
        usb_host_endpoint_halt(dev, out_ep);
        usb_host_endpoint_flush(dev, out_ep);
        usb_host_endpoint_clear(dev, out_ep);
        if (usb_host_transfer_alloc(out_mps, 0, &d->out_xfer) == ESP_OK) {
            d->out_xfer->device_handle = d->dev_hdl;
            d->out_xfer->bEndpointAddress = d->out_ep;
            d->out_xfer->callback = midi_out_transfer_cb;
            d->out_xfer->context = d;
        }
    }

    refresh_aggregate_status();
    ESP_LOGI(TAG, "Connected USB-MIDI [%d/%d]: '%s' (VID=0x%04X PID=0x%04X, if=%u, ep=0x%02X, mps=%u)",
             free_idx + 1, P4_USB_MIDI_MAX_DEVS, d->product_name, d->vid, d->pid, iface, ep, mps);

    if (usb_host_transfer_alloc(mps, 0, &d->in_xfer) == ESP_OK) {
        d->in_xfer->device_handle = d->dev_hdl;
        d->in_xfer->bEndpointAddress = d->in_ep;
        d->in_xfer->callback = midi_in_transfer_cb;
        d->in_xfer->context = d;
        d->in_xfer->num_bytes = mps;
        if (usb_host_transfer_submit(d->in_xfer) != ESP_OK) {
            d->need_ep_recover = true;
        }
    }
}

static void client_event_cb(const usb_host_client_event_msg_t *event_msg, void *arg)
{
    (void)arg;
    if (event_msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV) {
        uint8_t next = (uint8_t)((s_pending_head + 1u) & 15u);
        if (next != s_pending_tail) {
            s_pending_addrs[s_pending_head] = event_msg->new_dev.address;
            s_pending_head = next;
        }
    } else if (event_msg->event == USB_HOST_CLIENT_EVENT_DEV_GONE) {
        for (int i = 0; i < P4_USB_MIDI_MAX_DEVS; i++) {
            if (s_devs[i].active && event_msg->dev_gone.dev_hdl == s_devs[i].dev_hdl) {
                s_devs[i].dev_gone = true;
            }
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
    ESP_LOGI(TAG, "USB-MIDI 1.0 Multi-Device Host ready (up to %d hub controllers)", P4_USB_MIDI_MAX_DEVS);

    /* Probe any USB devices that already enumerated before client registration */
    uint8_t existing[16] = {0};
    int num_existing = 0;
    if (usb_host_device_addr_list_fill(16, existing, &num_existing) == ESP_OK) {
        for (int i = 0; i < num_existing; i++) {
            open_midi_device(existing[i]);
        }
    }

    uint32_t rescan_ticks = 0;
    while (1) {
        usb_host_client_handle_events(s_client_hdl, pdMS_TO_TICKS(4));

        while (s_pending_tail != s_pending_head) {
            uint8_t addr = s_pending_addrs[s_pending_tail];
            s_pending_tail = (uint8_t)((s_pending_tail + 1u) & 15u);
            if (addr > 0 && addr < 32) s_non_midi_addr_mask &= ~(1UL << addr);
            open_midi_device(addr);
        }

        /* Periodic hot-plug reconciliation every ~400 ms (handles hub port swaps & missed NEW_DEV) */
        if (++rescan_ticks >= 100U) {
            rescan_ticks = 0;
            uint8_t addrs[16] = {0};
            int num_addrs = 0;
            if (usb_host_device_addr_list_fill(16, addrs, &num_addrs) == ESP_OK) {
                uint32_t present_mask = 0;
                for (int k = 0; k < num_addrs; k++) {
                    if (addrs[k] > 0 && addrs[k] < 32) {
                        present_mask |= (1UL << addrs[k]);
                    }
                }
                /* Clear cached non-MIDI bits for unplugged addresses so reused addresses are re-probed */
                s_non_midi_addr_mask &= present_mask;

                /* Detect any silently disconnected active MIDI device */
                for (int i = 0; i < P4_USB_MIDI_MAX_DEVS; i++) {
                    if (s_devs[i].active && s_devs[i].dev_addr > 0 && s_devs[i].dev_addr < 32 &&
                        !(present_mask & (1UL << s_devs[i].dev_addr))) {
                        s_devs[i].dev_gone = true;
                    }
                }

                /* Probe any newly enumerated device not yet bound or classified */
                for (int k = 0; k < num_addrs; k++) {
                    uint8_t a = addrs[k];
                    if (a == 0 || a >= 32) continue;
                    if (s_non_midi_addr_mask & (1UL << a)) continue;
                    bool already = false;
                    for (int i = 0; i < P4_USB_MIDI_MAX_DEVS; i++) {
                        if (s_devs[i].active && s_devs[i].dev_addr == a && !s_devs[i].dev_gone) {
                            already = true;
                            break;
                        }
                    }
                    if (!already) {
                        open_midi_device(a);
                    }
                }
            }
        }

        for (int i = 0; i < P4_USB_MIDI_MAX_DEVS; i++) {
            usb_midi_dev_t *d = &s_devs[i];
            if (!d->active) continue;
            if (d->dev_gone) {
                close_device_slot(d);
                continue;
            }
            if (d->need_ep_recover && d->dev_hdl && d->in_xfer) {
                d->need_ep_recover = false;
                vTaskDelay(pdMS_TO_TICKS(20));
                usb_host_endpoint_halt(d->dev_hdl, d->in_ep);
                usb_host_endpoint_flush(d->dev_hdl, d->in_ep);
                usb_host_endpoint_clear(d->dev_hdl, d->in_ep);
                if (usb_host_transfer_submit(d->in_xfer) == ESP_OK) {
                    ESP_LOGI(TAG, "USB-MIDI [%s] IN endpoint recovered", d->product_name);
                }
            }
            kick_midi_out_tx_dev(d);
        }
    }
}

esp_err_t p4_usb_midi_start(const p4_usb_midi_config_t *config)
{
    s_cfg = config ? *config : (p4_usb_midi_config_t)P4_USB_MIDI_CONFIG_DEFAULT();
    memset(&s_status, 0, sizeof(s_status));
    memset(s_devs, 0, sizeof(s_devs));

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
    if (!pkt) return ESP_ERR_INVALID_ARG;
    bool sent_any = false;
    for (int i = 0; i < P4_USB_MIDI_MAX_DEVS; i++) {
        usb_midi_dev_t *d = &s_devs[i];
        if (!d->active || !d->dev_hdl || !d->out_xfer || d->dev_gone) continue;
        uint8_t next = (uint8_t)((d->tx_head + 1u) & 63u);
        if (next == d->tx_tail) continue;
        memcpy(d->tx_ring[d->tx_head], pkt, 4);
        d->tx_head = next;
        sent_any = true;
    }
    return sent_any ? ESP_OK : ESP_ERR_INVALID_STATE;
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
            pkt[0] = 0x04;
            pkt[1] = data[off]; pkt[2] = data[off + 1]; pkt[3] = data[off + 2];
            off += 3;
        } else if (rem == 3) {
            pkt[0] = 0x07;
            pkt[1] = data[off]; pkt[2] = data[off + 1]; pkt[3] = data[off + 2];
            off += 3;
        } else if (rem == 2) {
            pkt[0] = 0x06;
            pkt[1] = data[off]; pkt[2] = data[off + 1];
            off += 2;
        } else {
            pkt[0] = 0x05;
            pkt[1] = data[off];
            off += 1;
        }
        esp_err_t err = p4_usb_midi_send_packet(pkt);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}
