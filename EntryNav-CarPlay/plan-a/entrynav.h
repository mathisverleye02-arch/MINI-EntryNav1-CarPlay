/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MINI_ENTRYNAV_H
#define MINI_ENTRYNAV_H

/* Logical actions, not hardware codes. Call on one UI thread with CarPlay focus.
 * Only normalized events are accepted. The caller owns focus and device I/O. */
enum mini_event { MINI_ROTATE, MINI_SELECT, MINI_BACK, MINI_HOME };
typedef int (*mini_line_sink)(void *ctx, const char *line, unsigned size);
int mini_input(enum mini_event event, int value, mini_line_sink send, void *ctx);

/* One decrypted AVCC sample with 4-byte NAL lengths. The caller supplies
 * distinct input and output buffers. Returns errno values, 0 on success. */
int mini_video(const unsigned char *sample, unsigned size, unsigned char *output,
               unsigned capacity, unsigned *written, int *key);
#endif
