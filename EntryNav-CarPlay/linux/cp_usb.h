/* SPDX-License-Identifier: GPL-3.0-only
 * USB API adapted from valinet/nbt-aacp, Copyright (C) 2026 Valentin Radu.
 * Linux host implementation for bench development, wired mode only.
 */
#ifndef NBT_CARPLAY_USB_H
#define NBT_CARPLAY_USB_H
#include <libusb.h>

struct usb_pipe {
    libusb_device_handle *handle;
    unsigned char endpoint;
    int interrupt;
    unsigned status;
};
struct usb {
    libusb_context *ctx;
    libusb_device_handle *handle;
    struct usb_pipe mux_in, mux_out, ncm_in, ncm_out, ncm_int;
    unsigned cfg, mux_ifc, ncm_ctrl, ncm_data, ncm_alt, ntb_in;
    int have_int;
    unsigned char mac[6];
    int have_mac;
    int claimed[3], nclaimed, alt_set;
};

int usb_open(struct usb *u, unsigned wait_s);
/* Select one control interface in an already active configuration. */
int usb_open_ncm(struct usb *u, unsigned wait_s, unsigned cfg, unsigned ctrl);
int usb_layout(struct usb *u, const struct libusb_config_descriptor *c, int ctrl);
int usb_xfer(struct usb_pipe *p, void *data, unsigned n, unsigned ms, unsigned *actual);
int usb_gone(void);
void usb_close(struct usb *u);
#endif
