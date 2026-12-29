CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -std=c11
USB_FLAGS = $(shell pkg-config --cflags libusb-1.0)
USB_LIBS = $(shell pkg-config --libs libusb-1.0)

.PHONY: all backend
all: usb-probe

usb-probe: cp_usb.c cp_usb.h
	$(CC) $(CFLAGS) $(USB_FLAGS) -DUSB_PROBE cp_usb.c -o $@ $(USB_LIBS)

backend: cp_usb.c cp_usb.h
	@test -f "$(CARPLAY_SRC)/cp.h" || { echo "Geef CARPLAY_SRC op met de map src/carplay uit nbt-aacp."; exit 1; }
	$(CC) $(CFLAGS) $(USB_FLAGS) -pthread -I"$(CARPLAY_SRC)" -c cp_usb.c -o cp_usb.o
