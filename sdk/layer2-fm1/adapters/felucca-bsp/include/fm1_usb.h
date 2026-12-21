#pragma once
#include <stdint.h>
/* Virtual USB SIE stub for felucca-bsp (MIDI arrives via Layer 1 USB-MIDI Host + fm1_virt) */
static inline int fm1_usb_sie_on(void) { return 0; }
static inline void fm1_usb_sie_wr_start(uint32_t r, uint8_t v) { (void)r; (void)v; }
static inline void fm1_usb_sie_rd_start(uint32_t r) { (void)r; }
static inline int fm1_usb_sie_done(void) { return 1; }
static inline uint8_t fm1_usb_sie_data(void) { return 0; }
static inline void fm1_usb_ep_txbuf(uint32_t ep, void *b) { (void)ep; (void)b; }
static inline void fm1_usb_ep_rxbuf(uint32_t ep, void *b) { (void)ep; (void)b; }
static inline void fm1_usb_ep4_txbuf(void *b) { (void)b; }
static inline void fm1_usb_ep4_rxbuf(void *b) { (void)b; }
static inline void fm1_usb_ep_enable(uint32_t mask) { (void)mask; }
static inline void fm1_usb_ep0_send(const void *b, uint32_t n) { (void)b; (void)n; }
static inline void fm1_usb_ep_send(uint32_t ep, const void *b, uint32_t n) { (void)ep; (void)b; (void)n; }
static inline void fm1_usb_ep4_send(const void *b, uint32_t n) { (void)b; (void)n; }
static inline void fm1_usb_rx_sync(void) { }
static inline int fm1_usb_sof_take(void) { return 0; }
static inline void fm1_usb_hw_init(void) { }
static inline void fm1_usb_hw_detach(void) { }
static inline void fm1_usb_ep0_buf(void *b) { (void)b; }
static inline void fm1_usb_reset(void) { }
static inline void fm1_usb_attach(void *b) { (void)b; }
static inline void fm1_usb_off(void) { }
