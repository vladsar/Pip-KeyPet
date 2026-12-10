/* The aquarium: three fish at three depths in front of a painted scene (assets/art/aqua, ui/art.h).
   Depth without 3D maths: each fish is pre-rendered at its own size, the far ones smaller, slower and faded into the
   water's blue, drawn behind the near ones; bubbles rise between them. Swimming is a tail-wave warp baked into four
   frames per side; a turn squeezes the fish to an edge and opens it the other way. Everything is drawn the first time
   the app opens (about 1.4 MB of PSRAM, kept: the next opening is instant), so a frame only moves images.
   Tap: food flakes, the fish come for them. */
#include "aquarium.h"
#include "art.h"
#include "pip.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SCR 466
#define NF 4          /* swim frames per side */
#define N_FISH 3
#define N_BUBBLES 14
#define N_FLAKES 6
#define TURN_S 0.42f
#define WATER 0x10506E /* what the far fish fade into */

static const struct { int w; float tint, speed, y0, y1; } DEPTH[N_FISH] = {
    {150, 0.00f, 70, 160, 330}, /* near: big, fast, low */
    {112, 0.18f, 52, 120, 300},
    {84, 0.36f, 38, 110, 270},  /* far: small, slow, bluish */
};

typedef struct {
    lv_obj_t *img;
    lv_draw_buf_t *swim[2][NF], *squeeze[2][2]; /* [0] facing right, [1] left; squeeze: 55 %, 20 % wide */
    int w, h, dir;                              /* dir: +1 right, -1 left */
    float x, y, vx, vy, tx, ty, phase, turn, rest, bob;
} fish_t;

typedef struct { lv_obj_t *o; float x, y, v, life; } dot_t;

static struct {
    lv_obj_t *scr, *front;
    lv_image_dsc_t bg_dsc, front_dsc;
    fish_t f[N_FISH];
    dot_t bub[N_BUBBLES], flake[N_FLAKES];
    lv_draw_buf_t *bub_img[3];
    lv_timer_t *timer;
    uint32_t last;
    float spawn;
} aq;

static float frand(float a, float b) { return a + (b - a) * (float)lv_rand(0, 10000) / 10000.0f; }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static bool inside(float x, float y, float r) { return (x - SCR / 2) * (x - SCR / 2) + (y - SCR / 2) * (y - SCR / 2) < r * r; }

/* ---------- drawing the frames, once ---------- */

/* the source fish at (u, v) in its own pixels, bilinear, premultiplied: rgba 0..255 */
static void sample(const uint8_t *src, int sw, int sh, float u, float v, float out[4])
{
    out[0] = out[1] = out[2] = out[3] = 0;
    int x0 = (int)floorf(u), y0 = (int)floorf(v);
    float fx = u - x0, fy = v - y0;
    for (int j = 0; j < 2; j++)
        for (int i = 0; i < 2; i++) {
            int x = x0 + i, y = y0 + j;
            if (x < 0 || y < 0 || x >= sw || y >= sh) continue;
            const uint8_t *p = src + (y * sw + x) * 4; /* B, G, R, A */
            float w = (i ? fx : 1 - fx) * (j ? fy : 1 - fy), a = p[3] * w / 255.0f;
            out[0] += p[2] * a, out[1] += p[1] * a, out[2] += p[0] * a, out[3] += p[3] * w;
        }
}

/* one frame: the fish w x h, its tail (the left part) bent by the wave at phase, squeezed to sq of its width, mirrored
   if left; tint: how far it fades into the water */
static lv_draw_buf_t *frame(int k, int w, int h, float phase, float sq, bool left, float tint)
{
    const uint8_t *src = aqua_fish[k];
    int sw = aqua_fish_w, sh = aqua_fish_h[k];
    lv_draw_buf_t *b = lv_draw_buf_create(w, h, LV_COLOR_FORMAT_ARGB8888, 0);
    if (!b) return NULL;
    lv_draw_buf_clear(b, NULL);
    float wr = (WATER >> 16 & 255), wg = (WATER >> 8 & 255), wb = (WATER & 255), dark = 1 - tint * 0.35f;
    float amp = h * 0.10f, half = w * sq / 2, w1 = amp * sinf(phase), w2 = amp * 0.25f * sinf(phase - 1.2f);
    for (int y = 0; y < h; y++) {
        uint8_t *row = b->data + y * b->header.stride;
        for (int x = 0; x < w; x++) {
            float fx = (x - w / 2.0f) / (half > 0.5f ? half : 0.5f); /* -1..1 across the squeezed fish */
            if (fx < -1 || fx > 1) continue;
            if (left) fx = -fx;
            float u = (fx + 1) / 2 * (sw - 1);            /* along the source fish, 0 = the tail end */
            float t = 1 - u / (sw * 0.6f);                 /* how much of the wave reaches here: the tail, most */
            float dy = t > 0 ? w1 * t * t + w2 * t : 0;
            float v = (y - dy) * (sh - 1) / (float)(h - 1);
            float c[4];
            sample(src, sw, sh, u, v, c);
            if (c[3] < 2) continue;
            float a = c[3] / 255.0f, r = c[0] / a, g = c[1] / a, bl = c[2] / a; /* back to straight colour */
            r = (r * (1 - tint) + wr * tint) * dark, g = (g * (1 - tint) + wg * tint) * dark, bl = (bl * (1 - tint) + wb * tint) * dark;
            uint8_t *p = row + x * 4;
            p[0] = (uint8_t)clampf(bl, 0, 255), p[1] = (uint8_t)clampf(g, 0, 255), p[2] = (uint8_t)clampf(r, 0, 255), p[3] = (uint8_t)clampf(c[3], 0, 255);
        }
    }
    return b;
}

static lv_draw_buf_t *bubble_img(int d) /* a thin bright rim, a glint, almost clear inside */
{
    lv_draw_buf_t *b = lv_draw_buf_create(d, d, LV_COLOR_FORMAT_ARGB8888, 0);
    if (!b) return NULL;
    float r = d / 2.0f - 0.5f;
    for (int y = 0; y < d; y++)
        for (int x = 0; x < d; x++) {
            float dx = x + 0.5f - d / 2.0f, dy = y + 0.5f - d / 2.0f, dist = sqrtf(dx * dx + dy * dy);
            float rim = clampf(1.2f - fabsf(dist - r + 1), 0, 1), fill = dist < r ? 0.12f : 0;
            float glint = clampf(1 - sqrtf((dx + r * 0.35f) * (dx + r * 0.35f) + (dy + r * 0.35f) * (dy + r * 0.35f)) / (r * 0.3f), 0, 1);
            float a = clampf(rim * 0.75f + fill + glint, 0, 1) * clampf(r + 0.5f - dist, 0, 1);
            uint8_t *p = b->data + y * b->header.stride + x * 4;
            p[0] = 255, p[1] = 245, p[2] = 225, p[3] = (uint8_t)(a * 255);
        }
    return b;
}

/* ---------- swimming ---------- */

static void new_target(fish_t *f, int i)
{
    for (int tries = 0; tries < 20; tries++) {
        f->tx = frand(70, SCR - 70), f->ty = frand(DEPTH[i].y0, DEPTH[i].y1);
        if (inside(f->tx, f->ty, 175) && fabsf(f->tx - f->x) > 60) break;
    }
    f->rest = lv_rand(0, 3) == 0 ? frand(0.5f, 2.0f) : 0; /* now and then it hangs about first */
}

static lv_draw_buf_t *pick(fish_t *f)
{
    int side = f->dir > 0 ? 0 : 1;
    if (f->turn > 0) { /* squeeze to an edge, flip, open: the half before the flip shows the old side */
        float p = 1 - f->turn / TURN_S;
        int s = p < 0.5f ? side ^ 1 : side;
        float q = p < 0.5f ? p * 2 : (1 - p) * 2; /* 0 open .. 1 edge-on */
        return q > 0.66f ? f->squeeze[s][1] : q > 0.25f ? f->squeeze[s][0] : f->swim[s][0];
    }
    return f->swim[side][((int)f->phase % NF + NF) % NF];
}

static void flakes_drop(float x, float y)
{
    for (int n = 0, i = 0; i < N_FLAKES && n < 3; i++) {
        dot_t *d = &aq.flake[i];
        if (d->life > 0) continue;
        d->x = x + frand(-18, 18), d->y = y + frand(-8, 8), d->v = frand(18, 30), d->life = 12, n++;
        lv_obj_remove_flag(d->o, LV_OBJ_FLAG_HIDDEN);
    }
}

static void tick(lv_timer_t *t)
{
    (void)t;
    uint32_t now = lv_tick_get();
    float dt = fminf(lv_tick_diff(now, aq.last) / 1000.0f, 0.1f);
    aq.last = now;
    if (!pip_display_on()) return;
    for (int i = 0; i < N_FLAKES; i++) { /* flakes sink, swaying, and go soggy at the bottom */
        dot_t *d = &aq.flake[i];
        if (d->life <= 0) continue;
        d->life -= dt, d->y += d->v * dt, d->x += sinf(d->life * 3 + i) * 10 * dt;
        if (d->y > 380) d->v = 0;
        if (d->life <= 0) lv_obj_add_flag(d->o, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_set_pos(d->o, (int32_t)d->x - 3, (int32_t)d->y - 2);
    }
    for (int i = 0; i < N_FISH; i++) {
        fish_t *f = &aq.f[i];
        /* food first: the nearest flake, if any */
        dot_t *food = NULL;
        float best = 1e9f;
        for (int k = 0; k < N_FLAKES; k++)
            if (aq.flake[k].life > 0) {
                float dd = fabsf(aq.flake[k].x - f->x) + fabsf(aq.flake[k].y - f->y);
                if (dd < best) best = dd, food = &aq.flake[k];
            }
        float tx = food ? food->x - f->dir * f->w * 0.42f : f->tx, ty = food ? food->y : f->ty;
        float dx = tx - f->x, dy = ty - f->y, dist = sqrtf(dx * dx + dy * dy), sp = DEPTH[i].speed * (food ? 1.6f : 1);
        if (f->rest > 0 && !food) f->rest -= dt, sp *= 0.15f;
        float want_x = dist > 1 ? dx / dist * sp * fminf(1, dist / 40) : 0, want_y = dist > 1 ? dy / dist * sp * 0.6f * fminf(1, dist / 40) : 0;
        f->vx += (want_x - f->vx) * fminf(1, dt * 1.6f), f->vy += (want_y - f->vy) * fminf(1, dt * 1.6f);
        if (f->turn > 0) f->turn -= dt, f->vx *= 1 - fminf(1, dt * 4);
        else if (f->vx * f->dir < -6) f->turn = TURN_S, f->dir = -f->dir; /* heading the other way: turn round */
        f->x += f->vx * dt, f->y += f->vy * dt;
        f->bob += dt;
        float speed = sqrtf(f->vx * f->vx + f->vy * f->vy);
        f->phase += dt * (2.2f + speed * 0.09f); /* the tail beats faster when it hurries */
        if (!food && dist < 14 && f->rest <= 0) new_target(f, i);
        if (food && fabsf(food->x - (f->x + f->dir * f->w * 0.42f)) < 14 && fabsf(food->y - f->y) < 12) { /* gulp */
            food->life = 0;
            lv_obj_add_flag(food->o, LV_OBJ_FLAG_HIDDEN);
        }
        lv_image_set_src(f->img, pick(f));
        lv_obj_set_pos(f->img, (int32_t)(f->x - f->w / 2.0f), (int32_t)(f->y - f->h / 2.0f + sinf(f->bob * 1.3f + i) * 2.5f));
    }
    if ((aq.spawn -= dt) <= 0) { /* the airstone, bottom right */
        for (int i = 0; i < N_BUBBLES; i++)
            if (aq.bub[i].life <= 0) {
                dot_t *d = &aq.bub[i];
                int sz = (int)lv_rand(0, 2);
                lv_image_set_src(d->o, aq.bub_img[sz]);
                d->x = 352 + frand(-6, 6), d->y = 392, d->v = frand(55, 85) + sz * 10, d->life = 8;
                lv_obj_remove_flag(d->o, LV_OBJ_FLAG_HIDDEN);
                break;
            }
        aq.spawn = frand(0.12f, 0.45f);
    }
    for (int i = 0; i < N_BUBBLES; i++) {
        dot_t *d = &aq.bub[i];
        if (d->life <= 0) continue;
        d->life -= dt, d->y -= d->v * dt, d->x += sinf(d->y * 0.08f + i) * 14 * dt;
        if (d->y < 30 || !inside(d->x, d->y, 222)) d->life = 0;
        if (d->life <= 0) lv_obj_add_flag(d->o, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_set_pos(d->o, (int32_t)d->x - 7, (int32_t)d->y - 7);
    }
}

static void tapped(lv_event_t *e)
{
    (void)e;
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    flakes_drop(p.x, p.y);
}

static lv_obj_t *plain_image(lv_obj_t *scr)
{
    lv_obj_t *o = lv_image_create(scr);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

/* the fish frames (~1.4 MB of PSRAM): drawn at every opening and freed on closing, since «Привет»'s speech model
   needs that memory back when Pip is on screen */
static lv_draw_buf_t *frames[N_FISH][2][NF + 2];

void aquarium_open(lv_obj_t *scr)
{
    memset(&aq, 0, sizeof aq);
    aq.scr = scr;
    aq.bg_dsc = (lv_image_dsc_t){.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = SCR, .h = SCR, .stride = SCR * 2},
                                 .data_size = SCR * SCR * 2, .data = aqua_bg};
    lv_obj_t *bg = plain_image(scr);
    lv_image_set_src(bg, &aq.bg_dsc);
    lv_obj_set_pos(bg, 0, 0);
    static lv_draw_buf_t *bubbles[3]; /* drawn once, kept (small) */
    for (int s = 0; s < 3; s++) aq.bub_img[s] = bubbles[s] ? bubbles[s] : (bubbles[s] = bubble_img(8 + s * 4));
    for (int i = N_FISH - 1; i >= 0; i--) { /* far first: drawn behind */
        fish_t *f = &aq.f[i];
        f->w = DEPTH[i].w, f->h = aqua_fish_h[i] * f->w / aqua_fish_w;
        for (int side = 0; side < 2; side++) {
            lv_draw_buf_t **fr = frames[i][side];
            for (int k = 0; k < NF; k++) f->swim[side][k] = fr[k] ? fr[k] : (fr[k] = frame(i, f->w, f->h, k * 6.2832f / NF, 1, side, DEPTH[i].tint));
            f->squeeze[side][0] = fr[NF] ? fr[NF] : (fr[NF] = frame(i, f->w, f->h, 0, 0.55f, side, DEPTH[i].tint));
            f->squeeze[side][1] = fr[NF + 1] ? fr[NF + 1] : (fr[NF + 1] = frame(i, f->w, f->h, 0, 0.2f, side, DEPTH[i].tint));
        }
        f->img = plain_image(scr);
        f->dir = lv_rand(0, 1) ? 1 : -1;
        f->x = frand(120, SCR - 120), f->y = frand(DEPTH[i].y0, DEPTH[i].y1), f->phase = frand(0, NF);
        new_target(f, i);
        if (i == 1) /* the flakes and the bubbles between the middle fish and the near one */
            for (int k = 0; k < N_FLAKES; k++) {
                lv_obj_t *o = aq.flake[k].o = lv_obj_create(scr);
                lv_obj_remove_style_all(o);
                lv_obj_set_size(o, 6, 4);
                lv_obj_set_style_radius(o, 2, 0);
                lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
                lv_obj_set_style_bg_color(o, lv_color_hex(k % 2 ? 0xE0904A : 0xC8603A), 0);
                lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
                lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
            }
        if (i == 1)
            for (int k = 0; k < N_BUBBLES; k++) {
                aq.bub[k].o = plain_image(scr);
                lv_obj_add_flag(aq.bub[k].o, LV_OBJ_FLAG_HIDDEN);
            }
    }
    if (aqua_front) { /* plants in front of everything */
        aq.front_dsc = (lv_image_dsc_t){.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565A8, .w = SCR, .h = SCR, .stride = SCR * 2},
                                        .data_size = SCR * SCR * 3, .data = aqua_front};
        aq.front = plain_image(scr);
        lv_image_set_src(aq.front, &aq.front_dsc);
    }
    lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(scr, tapped, LV_EVENT_CLICKED, NULL);
    aq.last = lv_tick_get();
    tick(NULL);
    aq.timer = lv_timer_create(tick, 33, NULL);
}

void aquarium_close(void)
{
    if (aq.timer) lv_timer_delete(aq.timer), aq.timer = NULL; /* the screen and its images go with the app */
    for (int i = 0; i < N_FISH; i++) /* the screen may still be drawn while it slides away: no fish on it, then free */
        if (aq.f[i].img) lv_image_set_src(aq.f[i].img, NULL);
    for (int i = 0; i < N_FISH; i++)
        for (int side = 0; side < 2; side++)
            for (int k = 0; k < NF + 2; k++)
                if (frames[i][side][k]) lv_draw_buf_destroy(frames[i][side][k]), frames[i][side][k] = NULL;
}
