/* SPDX-License-Identifier: GPL-3.0-only
 * Offline tests for cp_usb.c. No libusb library or device I/O. */
#include "../linux/cp_usb.h"
#include "cp.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "USB-fout op regel %d: %s\n", __LINE__, #x); exit(1); } } while (0)
struct cp_options g_opt;
volatile int g_stop;
void say(const char *fmt, ...) { (void)fmt; }
void cp_random(void *out, size_t n) { memset(out, 0, n); }

static const struct libusb_endpoint_descriptor mux[] = {
    {.bEndpointAddress=0x81, .bmAttributes=2}, {.bEndpointAddress=1, .bmAttributes=2}
};
static const struct libusb_endpoint_descriptor net[] = {
    {.bEndpointAddress=0x82, .bmAttributes=2}, {.bEndpointAddress=2, .bmAttributes=2}
};
static const struct libusb_interface_descriptor channels[] = {
    {.bInterfaceNumber=0, .bInterfaceClass=255, .bInterfaceSubClass=254,
     .bInterfaceProtocol=2, .bNumEndpoints=2, .endpoint=mux},
    {.bInterfaceNumber=1, .bInterfaceClass=2, .bInterfaceSubClass=13},
    {.bInterfaceNumber=2, .bInterfaceClass=10},
    {.bInterfaceNumber=2, .bInterfaceClass=10, .bAlternateSetting=1,
     .bNumEndpoints=2, .endpoint=net}
};
static const struct libusb_interface interfaces[] = {
    {channels, 1}, {channels+1, 1}, {channels+2, 2}
};
static struct libusb_config_descriptor config = {
    .bConfigurationValue=1, .bNumInterfaces=3, .interface=interfaces
};
/* Opaque tokens. The transport must never dereference them. */
static int ctx_id, dev_id, handle_id;
static libusb_device *devices[] = {(libusb_device *)&dev_id, NULL};
static int contexts, opened, claimed, alt, busy = -1, transfer_result;

int libusb_init(libusb_context **ctx)
{
    CHECK(!contexts);
    contexts++;
    *ctx = (libusb_context *)&ctx_id;
    return 0;
}
void libusb_exit(libusb_context *ctx)
{
    CHECK(ctx == (libusb_context *)&ctx_id && contexts == 1 && !opened);
    contexts--;
}
ssize_t libusb_get_device_list(libusb_context *ctx, libusb_device ***list)
{
    CHECK(ctx == (libusb_context *)&ctx_id);
    *list = devices;
    return 1;
}
void libusb_free_device_list(libusb_device **list, int unref)
{ CHECK(list == devices && unref); }
int libusb_get_device_descriptor(libusb_device *dev, struct libusb_device_descriptor *d)
{
    CHECK(dev == devices[0]);
    *d = (struct libusb_device_descriptor){.idVendor=0x05ac, .idProduct=0x1201};
    return 0;
}
int libusb_get_active_config_descriptor(libusb_device *dev, struct libusb_config_descriptor **c)
{ CHECK(dev == devices[0]); *c = &config; return 0; }
void libusb_free_config_descriptor(struct libusb_config_descriptor *c) { CHECK(c == &config); }
int libusb_open(libusb_device *dev, libusb_device_handle **h)
{
    CHECK(dev == devices[0] && config.bNumInterfaces == 3 && !opened);
    *h = (libusb_device_handle *)&handle_id;
    opened++;
    return 0;
}
static void check_handle(libusb_device_handle *h)
{ CHECK(opened == 1 && h == (libusb_device_handle *)&handle_id); }
void libusb_close(libusb_device_handle *h)
{ check_handle(h); CHECK(!claimed && !alt); opened--; }
int libusb_get_configuration(libusb_device_handle *h, int *cfg)
{ check_handle(h); *cfg = 1; return 0; }
int libusb_claim_interface(libusb_device_handle *h, int id)
{
    check_handle(h);
    CHECK(id == claimed && id < 3);
    if (busy == id) return LIBUSB_ERROR_BUSY;
    claimed++;
    return 0;
}
int libusb_release_interface(libusb_device_handle *h, int id)
{ check_handle(h); CHECK(!alt && id == claimed-1); claimed--; return 0; }
int libusb_set_interface_alt_setting(libusb_device_handle *h, int id, int value)
{ check_handle(h); CHECK(claimed == 3 && id == 2 && value == !alt); alt = value; return 0; }
int libusb_control_transfer(libusb_device_handle *h, uint8_t type, uint8_t req,
    uint16_t value, uint16_t index, unsigned char *data, uint16_t n, unsigned ms)
{
    check_handle(h);
    CHECK(claimed == 3 && value == 0 && index == 1 && ms);
    if (req == 0x80) {
        CHECK(type == 0xa1 && n == 28);
        memset(data, 0, n);
        data[0] = 28;
        data[2] = 1;
        data[5] = 0x80; /* Advertise a 32 KiB maximum. */
    } else {
        CHECK(type == 0x21 && req == 0x86 && n == 4);
        CHECK(!memcmp(data, "\0\x40\0\0", 4)); /* Host caps at 16 KiB. */
    }
    return n;
}
int libusb_bulk_transfer(libusb_device_handle *h, unsigned char ep,
    unsigned char *buf, int n, int *moved, unsigned ms)
{
    check_handle(h);
    CHECK(alt && ep == 0x82 && n == 1 && ms);
    *moved = transfer_result ? 0 : 1;
    if (*moved) buf[0] = 42;
    return transfer_result;
}
int libusb_interrupt_transfer(libusb_device_handle *h, unsigned char ep,
    unsigned char *buf, int n, int *moved, unsigned ms)
{
    (void)h; (void)ep; (void)buf; (void)n; (void)moved; (void)ms;
    abort(); /* The fixture has no interrupt endpoint. */
}

int main(void)
{
    struct usb session, other = {0};
    unsigned char byte = 0;
    unsigned actual = 0;
    config.bNumInterfaces = 1;
    CHECK(usb_open(&session, 0) == ENOTSUP && !contexts);
    config.bNumInterfaces = 3;
    busy = 2;
    CHECK(usb_open(&session, 0) == EBUSY && !contexts && !claimed);
    busy = -1;
    puts("OK  Simulatie zonder NCM en met een bezet kanaal.");

    CHECK(!usb_open(&session, 0) && alt && session.ntb_in == 16384);
    CHECK(!session.have_int && !usb_gone());
    CHECK(usb_open(&other, 0) == EBUSY);
    usb_close(&other);
    CHECK(!usb_gone());
    CHECK(!usb_xfer(&session.ncm_in, &byte, 1, 0, &actual) && actual == 1 && byte == 42);
    puts("OK  De actieve verbinding blijft bruikbaar na een geweigerde tweede verbinding.");

    transfer_result = LIBUSB_ERROR_TIMEOUT;
    CHECK(usb_xfer(&session.ncm_in, &byte, 1, 1, &actual) == ETIMEDOUT && !actual && !usb_gone());
    transfer_result = LIBUSB_ERROR_NO_DEVICE;
    CHECK(usb_xfer(&session.ncm_in, &byte, 1, 1, &actual) == ENODEV && !actual && usb_gone());
    usb_close(&session);
    CHECK(!contexts && !opened && !claimed && !alt);
    CHECK(!usb_open(&session, 0) && !usb_gone());
    usb_close(&session);
    CHECK(usb_gone() && !contexts && !opened && !claimed && !alt);
    puts("OK  Simulatie van time-out, loskoppelen en opnieuw verbinden.");
    return 0;
}
