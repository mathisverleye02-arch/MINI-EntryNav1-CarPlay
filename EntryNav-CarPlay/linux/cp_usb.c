/* Modified for the EntryNav 1 research lab, 2026-12-29. See NOTICE.md at repository root. */
/* SPDX-License-Identifier: GPL-3.0-only
 * Wired transport prototype. Interface layout and NTB negotiation based
 * on valinet/nbt-aacp, src/carplay/cp_usb.c (C) 2026 Valentin Radu.
 * One receiver per process. No mode switch, config switch or driver detach.
 */
#define _POSIX_C_SOURCE 200809L
#include "cp_usb.h"
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

typedef struct libusb_interface_descriptor Iface;
typedef struct libusb_config_descriptor Config;

static const Iface *find_if(const Config *c, int number, int alt, int cls, int sub, int proto)
{
    for (int i = 0; i < c->bNumInterfaces; ++i) {
        const struct libusb_interface *it = c->interface + i;
        for (int j = 0; j < it->num_altsetting; ++j) {
            const Iface *d = it->altsetting + j;
            if ((number < 0 || number == d->bInterfaceNumber) &&
                d->bAlternateSetting == alt && d->bInterfaceClass == cls &&
                (sub < 0 || sub == d->bInterfaceSubClass) &&
                (proto < 0 || proto == d->bInterfaceProtocol))
                return d;
        }
    }
    return NULL;
}

static unsigned char endpoint(const Iface *d, int type, int dir)
{
    for (int i = 0; i < d->bNumEndpoints; ++i) {
        const struct libusb_endpoint_descriptor *e = d->endpoint + i;
        if ((e->bmAttributes & 3) == type && (e->bEndpointAddress & 128) == dir &&
            (e->bEndpointAddress & 15))
            return e->bEndpointAddress;
    }
    return 0;
}

int usb_layout(struct usb *u, const Config *c, int wanted)
{
    if (!u || !c || wanted < -1 || wanted >= 255) return EINVAL;
    int found = 0;
    const Iface *mux = find_if(c, -1, 0, 255, 254, 2);
    if (!mux) return ENOTSUP;
    u->mux_ifc = mux->bInterfaceNumber;
    u->mux_in.endpoint = endpoint(mux, 2, 128);
    u->mux_out.endpoint = endpoint(mux, 2, 0);
    if (!u->mux_in.endpoint || !u->mux_out.endpoint) return ENOTSUP;
    for (int i = 0; i < 255; ++i) {
        if (wanted >= 0 && wanted != i) continue;
        const Iface *ctrl = find_if(c, i, 0, 2, 13, -1);
        if (!ctrl || !find_if(c, i+1, 0, 10, -1, -1)) continue;
        const Iface *data = find_if(c, i+1, 1, 10, -1, -1);
        if (!data) continue;
        unsigned char in = endpoint(data, 2, 128), out = endpoint(data, 2, 0);
        if (!in || !out) continue;
        if (found) return ENOTUNIQ;
        found = 1;
        u->ncm_in.endpoint = in;
        u->ncm_out.endpoint = out;
        u->cfg = c->bConfigurationValue;
        u->ncm_ctrl = i;
        u->ncm_data = i+1;
        u->ncm_alt = 1;
        u->ncm_int.endpoint = endpoint(ctrl, 3, 128);
        u->ncm_int.interrupt = 1;
        u->have_int = !!u->ncm_int.endpoint;
    }
    return found ? 0 : ENOTSUP;
}

static int apple(libusb_device *dev)
{
    struct libusb_device_descriptor d;
    return !libusb_get_device_descriptor(dev, &d) &&
           d.idVendor == 0x05ac && (d.idProduct & 0xff00) == 0x1200;
}

#ifdef USB_PROBE
/* Enumeration only. This build never opens a device handle. */
int main(void)
{
    libusb_context *ctx = NULL;
    libusb_device **list = NULL;
    int ok = 0, incomplete = 0;
    if (libusb_init(&ctx)) return 2;
    ssize_t n = libusb_get_device_list(ctx, &list);
    for (ssize_t i = 0; i < n; ++i) {
        Config *c = NULL;
        struct usb u = {0};
        if (!apple(list[i])) continue;
        if (libusb_get_active_config_descriptor(list[i], &c)) {
            incomplete = 1;
            continue;
        }
        int result = usb_layout(&u, c, -1);
        int hit = !result || result == ENOTUNIQ;
        if (result == ENOTUNIQ) puts("Meerdere NCM-kanalen. Geen automatische keuze.");
        printf("Actieve USB-configuratie %u | MUX + NCM met datakanalen: %s\n",
               c->bConfigurationValue, hit ? "ja" : "nee");
        ok |= hit;
        libusb_free_config_descriptor(c);
    }
    if (n >= 0) libusb_free_device_list(list, 1);
    libusb_exit(ctx);
    if (n < 0 || incomplete) return 2;
    return ok ? 0 : 1;
}
#else
#include "cp.h"
static pthread_rwlock_t gate = PTHREAD_RWLOCK_INITIALIZER;
static struct usb *active;
static int gone;

int usb_gone(void) { return __atomic_load_n(&gone, __ATOMIC_RELAXED); }

/* Caller holds the write lock. Reject ambiguous device selection. */
static int select_phone(struct usb *u, unsigned cfg, int ctrl)
{
    libusb_device **list = NULL;
    ssize_t n = libusb_get_device_list(u->ctx, &list);
    libusb_device *candidate = NULL;
    if (n < 0) return EIO;
    int rc = ENODEV;
    for (ssize_t i = 0; i < n; ++i) {
        Config *c = NULL;
        if (!apple(list[i])) continue;
        if (candidate) { rc = EBUSY; break; }
        candidate = list[i];
        if (libusb_get_active_config_descriptor(candidate, &c)) { rc = EIO; break; }
        rc = cfg && c->bConfigurationValue != cfg ? ENOTSUP : usb_layout(u, c, ctrl);
        libusb_free_config_descriptor(c);
    }
    if (!rc) {
        int r = libusb_open(candidate, &u->handle);
        if (r) rc = r == LIBUSB_ERROR_ACCESS ? EACCES : EIO;
    }
    libusb_free_device_list(list, 1);
    return rc;
}

static int start_ncm(struct usb *u)
{
    int ids[] = {(int)u->mux_ifc, (int)u->ncm_ctrl, (int)u->ncm_data};
    unsigned char params[28], size[4] = {0};
    libusb_device_handle *h = u->handle;
    int cfg;
    if (libusb_get_configuration(h, &cfg) || cfg != (int)u->cfg) return EIO;
    for (int k = 0; k < 3; ++k) {
        int rc = libusb_claim_interface(h, ids[k]);
        if (rc) return rc == LIBUSB_ERROR_BUSY ? EBUSY : EIO;
        u->claimed[u->nclaimed++] = ids[k];
    }
    if (libusb_control_transfer(h, 0xa1, 0x80, 0, u->ncm_ctrl, params, 28, 1000) != 28)
        return EIO;
    if (!(params[2] & 1)) return ENOTSUP;
    uint32_t limit = (uint32_t)params[4] | ((uint32_t)params[5] << 8) |
                     ((uint32_t)params[6] << 16) | ((uint32_t)params[7] << 24);
    if (limit < 2048) return ENOTSUP;
    u->ntb_in = limit < 16384 ? limit : 16384;
    size[0] = u->ntb_in & 255;
    size[1] = u->ntb_in >> 8;
    if ((params[2] & 2) &&
        libusb_control_transfer(h, 0x21, 0x84, 0, u->ncm_ctrl, NULL, 0, 1000) != 0)
        return EIO;
    if (libusb_control_transfer(h, 0x21, 0x86, 0, u->ncm_ctrl, size, 4, 1000) != 4)
        return EIO;
    if (libusb_set_interface_alt_setting(h, u->ncm_data, u->ncm_alt)) return EIO;
    u->alt_set = 1;
    u->mux_in.handle = u->mux_out.handle = h;
    u->ncm_in.handle = u->ncm_out.handle = u->ncm_int.handle = h;
    cp_random(u->mac, 6);
    u->mac[0] = (u->mac[0] & 0xfe) | 2;
    return 0;
}

static void release_usb(struct usb *u)
{
    if (u->alt_set) libusb_set_interface_alt_setting(u->handle, u->ncm_data, 0);
    while (u->nclaimed) libusb_release_interface(u->handle, u->claimed[--u->nclaimed]);
    if (u->handle) libusb_close(u->handle);
    if (u->ctx) libusb_exit(u->ctx);
    u->ctx = NULL;
    u->handle = NULL;
}

static int open_selected(struct usb *u, unsigned wait_s, unsigned cfg, int ctrl)
{
    if (!u || g_opt.wireless) return ENOTSUP;
    pthread_rwlock_wrlock(&gate);
    if (active) { pthread_rwlock_unlock(&gate); return EBUSY; }
    memset(u, 0, sizeof(*u));
    int rc = libusb_init(&u->ctx) ? EIO : 0;
    if (!rc) {
        for (;;) {
            if (g_stop) { rc = ECANCELED; break; }
            rc = select_phone(u, cfg, ctrl);
            if (rc != ENODEV || !wait_s) break;
            --wait_s;
            const struct timespec delay = {1, 0};
            nanosleep(&delay, NULL);
        }
        if (!rc) rc = start_ncm(u);
        if (rc) release_usb(u);
        else {
            __atomic_store_n(&gone, 0, __ATOMIC_RELAXED);
            active = u;
        }
    }
    pthread_rwlock_unlock(&gate);
    if (rc) say("Linux USB: %s", strerror(rc));
    return rc;
}

int usb_open(struct usb *u, unsigned wait_s)
{
    return open_selected(u, wait_s, 0, -1);
}
int usb_open_ncm(struct usb *u, unsigned wait_s, unsigned cfg, unsigned ctrl)
{
    if (!cfg || cfg > 255 || ctrl >= 255) return EINVAL;
    return open_selected(u, wait_s, cfg, (int)ctrl);
}

int usb_xfer(struct usb_pipe *p, void *data, unsigned n, unsigned ms, unsigned *actual)
{
    if (!actual) return EINVAL;
    *actual = 0;
    if (!p || !data || n > INT_MAX) return EINVAL;
    pthread_rwlock_rdlock(&gate);
    if (!active || usb_gone() || p->handle != active->handle || !p->endpoint) {
        pthread_rwlock_unlock(&gate);
        return ENODEV;
    }
    int moved = 0;
    unsigned timeout = ms ? ms : 1;
    int rc = p->interrupt ?
        libusb_interrupt_transfer(p->handle, p->endpoint, data, (int)n, &moved, timeout) :
        libusb_bulk_transfer(p->handle, p->endpoint, data, (int)n, &moved, timeout);
    p->status = (unsigned)(-rc);
    if (rc == LIBUSB_ERROR_NO_DEVICE) __atomic_store_n(&gone, 1, __ATOMIC_RELAXED);
    if (!rc || rc == LIBUSB_ERROR_TIMEOUT) *actual = (unsigned)moved;
    int result = 0;
    if (rc == LIBUSB_ERROR_NO_DEVICE) result = ENODEV;
    else if (rc == LIBUSB_ERROR_TIMEOUT && !moved) result = ETIMEDOUT;
    else if (rc && rc != LIBUSB_ERROR_TIMEOUT) result = EIO;
    else if (!(p->endpoint & 128) && *actual != n) result = EIO;
    pthread_rwlock_unlock(&gate);
    return result;
}

void usb_close(struct usb *u)
{
    pthread_rwlock_wrlock(&gate);
    if (u && u == active) {
        /* Closing a rejected or stale session must not disconnect the owner. */
        __atomic_store_n(&gone, 1, __ATOMIC_RELAXED);
        active = NULL;
        release_usb(u);
    }
    pthread_rwlock_unlock(&gate);
}
#endif
