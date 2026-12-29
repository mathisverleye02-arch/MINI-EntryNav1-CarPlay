/* SPDX-License-Identifier: GPL-3.0-only
 * Exercise the original nbt-aacp parser against normalized input.
 * No physical inputs or outputs and no authentication or USB operations. */
#define _DEFAULT_SOURCE 1
#include "entrynav.h"
#include "upstream/cp_input.c"

struct cp_options g_opt;
volatile int g_stop, g_call_status, audio_playing;
volatile long long audio_key_ms;
static unsigned char reports[16][4];
static unsigned count;

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "Fout op regel %d: %s\n", __LINE__, #x); exit(1); } } while (0)
void airplay_hid(unsigned uid, const unsigned char *report, unsigned n)
{
    CHECK(uid == HID_KNOB && n == 4 && count < 16);
    memcpy(reports[count++], report, n);
}

/* No hidden device interactions. A call outside the input path fails the test. */
int airplay_connected(void) { abort(); }
void airplay_siri(void) { abort(); }
void airplay_request_ui(const char *url) { (void)url; abort(); }
void audio_media_pause(void) { abort(); }
void audio_media_resume(void) { abort(); }
void audio_media_skip(void) { abort(); }
long long ms_now(void) { abort(); }
void say(const char *fmt, ...) { (void)fmt; abort(); }
int file_read(const char *path, void *buf, unsigned n)
{ (void)path; (void)buf; (void)n; abort(); }

static int parse(void *ctx, const char *s, unsigned n)
{
    (void)ctx;
    CHECK(n > 0 && n == strlen(s) && s[n-1] == '\n');
    line(s);
    return 0;
}

static void test_input(void)
{
    const unsigned char expected[][4] = {
        {0,0,0,2}, {0}, {0,0,0,255}, {0},
        {1,0,0,0}, {0}, {4,0,0,0}, {0}, {2,0,0,0}, {0}
    };
    CHECK(!mini_input(MINI_ROTATE, 2, parse, NULL));
    CHECK(!mini_input(MINI_ROTATE, -1, parse, NULL));
    const enum mini_event buttons[] = {MINI_SELECT, MINI_BACK, MINI_HOME};
    for (unsigned i = 0; i < 3; i++) {
        CHECK(!mini_input(buttons[i], 1, parse, NULL));
        CHECK(!mini_input(buttons[i], 0, parse, NULL));
    }
    CHECK(mini_input(MINI_ROTATE, 0, parse, NULL) == EINVAL);
    CHECK(mini_input(MINI_ROTATE, 128, parse, NULL) == EINVAL);
    CHECK(mini_input(MINI_BACK, 2, parse, NULL) == EINVAL);
    CHECK(count == 10 && !memcmp(reports, expected, sizeof(expected)));
    puts("OK  Draaien, kiezen, terug en home in de originele invoercode.");
}

static void test_video(void)
{
    /* Byte format test only, not a decodable movie. */
    const unsigned char src[] = {0,0,0,2,0x67,1, 0,0,0,3,0x65,2,3};
    const unsigned char expected[] = {0,0,0,1,0x67,1, 0,0,0,1,0x65,2,3};
    unsigned char out[sizeof(src)];
    unsigned written;
    int key;
    CHECK(!mini_video(src,sizeof(src),out,sizeof(out),&written,&key));
    CHECK(key == 1 && written == sizeof(expected) && !memcmp(expected,out,written));
    CHECK(!mini_video(src,6,out,sizeof(out),&written,&key) && !key && written == 6);
    CHECK(mini_video(src,sizeof(src)-1,out,sizeof(out),&written,&key) == EINVAL);
    CHECK(!written && !key);
    CHECK(mini_video(src,sizeof(src),out,1,&written,&key) == ENOSPC);
    CHECK(!written && !key);
    puts("OK  Omzetting van H.264-gegevens naar Annex B.");
}

int main(void)
{
    test_input();
    test_video();
    return 0;
}
