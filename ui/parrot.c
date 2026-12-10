#include "parrot.h"
#include "voice.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MAX_S 5      /* the longest phrase */
#define PRE_MS 250   /* kept from just before the voice, so its first sound is not cut */
#define END_MS 700   /* this much quiet ends the phrase */
#define MIN_MS 250   /* shorter: a click, not a word */
#define COOL_MS 350  /* after playing: the room's echo of it is not a new phrase */
#define SPEED 1.55f  /* faster and higher: a squeaky little voice */

static struct {
    volatile int state;
    int16_t *buf;
    int cap, len, quiet, voiced, cool, rate, count;
    int16_t pre[16000 * PRE_MS / 1000];
    int pre_at, pre_n;
    float floor, level;
} pr = {.floor = 200};

void parrot_start(void)
{
    if (!pr.buf) pr.cap = 16000 * MAX_S, pr.buf = malloc(sizeof(int16_t) * pr.cap); /* kept: the audio side may still read it */
    if (!pr.buf) return;
    pr.len = pr.quiet = pr.voiced = pr.pre_n = pr.pre_at = pr.count = 0, pr.cool = 0, pr.level = 0;
    pr.state = PARROT_LISTEN;
}

void parrot_stop(void)
{
    if (pr.state == PARROT_PLAY) voice_pcm_stop();
    pr.state = PARROT_OFF, pr.level = 0;
}

bool parrot_on(void) { return pr.state != PARROT_OFF; }
int parrot_state(void)
{
    if (pr.state == PARROT_PLAY && !voice_pcm_playing()) /* done talking (also with no mic feeding, as in the sims) */
        pr.cool = (pr.rate ? pr.rate : 16000) * COOL_MS / 1000, pr.len = pr.pre_n = 0, pr.state = PARROT_LISTEN;
    return pr.state;
}
float parrot_level(void) { return pr.state == PARROT_PLAY ? voice_pcm_level() : pr.level; }
int parrot_count(void) { return pr.count; }

static void finish(void)
{
    int tail = pr.quiet - pr.rate * 150 / 1000; /* keep a breath of the quiet after it */
    if (tail > 0) pr.len -= tail;
    if (pr.voiced < pr.rate * MIN_MS / 1000 || pr.len <= 0) { pr.state = PARROT_LISTEN, pr.len = 0; return; }
    int peak = 1;
    for (int i = 0; i < pr.len; i++) peak = abs(pr.buf[i]) > peak ? abs(pr.buf[i]) : peak;
    float gain = fminf(12, 22000.0f / peak); /* the mics are quiet: bring it up to a speaking level */
    pr.count++;
    pr.state = PARROT_PLAY;
    voice_play_pcm(pr.buf, pr.len, SPEED, gain);
}

void parrot_feed(const int16_t *s, int n, int rate)
{
    int st = pr.state;
    if (st == PARROT_OFF || !pr.buf || n <= 0) return;
    pr.rate = rate;
    if (st == PARROT_PLAY) { /* its own voice comes back through the mics: not listening meanwhile */
        if (!voice_pcm_playing()) pr.state = PARROT_LISTEN, pr.cool = rate * COOL_MS / 1000, pr.len = 0, pr.pre_n = 0;
        return;
    }
    float e = 0;
    for (int i = 0; i < n; i++) e += (float)s[i] * s[i];
    float rms = sqrtf(e / n);
    pr.level = fminf(1, rms / 2500);
    if (pr.cool > 0) { pr.cool -= n; return; }
    if (st == PARROT_LISTEN) {
        for (int i = 0; i < n; i++) { /* the ring of what came just before */
            pr.pre[pr.pre_at] = s[i];
            pr.pre_at = (pr.pre_at + 1) % (int)(sizeof pr.pre / sizeof pr.pre[0]);
        }
        int cap_pre = sizeof pr.pre / sizeof pr.pre[0];
        pr.pre_n = pr.pre_n + n > cap_pre ? cap_pre : pr.pre_n + n;
        if (rms > fmaxf(pr.floor * 3, 180)) { /* a voice: record, starting with the moment before it */
            pr.len = 0;
            for (int i = 0; i < pr.pre_n; i++) pr.buf[pr.len++] = pr.pre[(pr.pre_at - pr.pre_n + i + cap_pre) % cap_pre];
            pr.quiet = 0, pr.voiced = n;
            pr.state = PARROT_REC;
        } else pr.floor += (rms - pr.floor) * (rms < pr.floor ? 0.2f : 0.02f);
        return;
    }
    /* recording */
    for (int i = 0; i < n && pr.len < pr.cap; i++) pr.buf[pr.len++] = s[i];
    if (rms < fmaxf(pr.floor * 2, 120)) pr.quiet += n;
    else pr.quiet = 0, pr.voiced += n;
    if (pr.quiet >= rate * END_MS / 1000 || pr.len >= pr.cap) finish();
}
