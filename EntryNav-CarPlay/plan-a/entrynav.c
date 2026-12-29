/* SPDX-License-Identifier: GPL-3.0-only */
#include "entrynav.h"
#include "upstream/cp_annexb.h"
#include <errno.h>
#include <stdint.h>
#include <stdio.h>

int mini_input(enum mini_event event, int value, mini_line_sink send, void *ctx)
{
    char line[32];
    int n;
    if (!send) return EINVAL;
    if (event == MINI_ROTATE) {
        if (value == 0 || value < -127 || value > 127) return EINVAL;
        n = snprintf(line, sizeof(line), "R 65536 %d\n", value);
    } else {
        unsigned key;
        if (value != 0 && value != 1) return EINVAL;
        switch (event) {
        case MINI_SELECT: key = 23; break;
        case MINI_BACK: key = 4; break;
        case MINI_HOME: key = 3; break;
        default: return EINVAL;
        }
        n = snprintf(line, sizeof(line), "K %u %d\n", key, value);
    }
    if (n <= 0 || (unsigned)n >= sizeof(line)) return EIO;
    return send(ctx, line, (unsigned)n);
}

int mini_video(const unsigned char *sample, unsigned size, unsigned char *output,
               unsigned capacity, unsigned *written, int *key)
{
    if (!written || !key) return EINVAL;
    *written = 0;
    *key = 0;
    if (!sample || !output || !size || output == sample) return EINVAL;
    if (size > capacity) return ENOSPC;
    /* Require a complete frame before forwarding it to a decoder. */
    unsigned pos = 0;
    while (pos < size) {
        if (size - pos < 4) return EINVAL;
        uint32_t len = ((uint32_t)sample[pos] << 24) | ((uint32_t)sample[pos+1] << 16)
                     | ((uint32_t)sample[pos+2] << 8) | sample[pos+3];
        pos += 4;
        if (len == 0 || len > size - pos) return EINVAL;
        pos += len;
    }
    unsigned n = annexb_convert(sample, size, 4, output, capacity, key);
    if (n != size) { *key = 0; return EIO; }
    *written = n;
    return 0;
}
