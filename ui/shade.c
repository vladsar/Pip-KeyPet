/* The pull from the top edge and the shade it opens. See shade.h. Everything here lives on LVGL's top layer, so it is
   over Pip, the apps and the phone's screens alike; the menu has its own battery and does without it. */
#include "shade.h"
#include "doodle.h"
#include "pip.h"
#include "shell.h"
#include "theme.h"
#include "voice.h"
#include <math.h>
#include <string.h>

#define SCR 466
#define EDGE_W 300      /* the strip along the top rim a pull starts in */
#define EDGE_H 34
#define PULL 34         /* px down from where the finger landed: a pull */
#define PEEK_HOLD 1000  /* ms held after one pull: the battery */
#define SHADE_HOLD 450  /* ms held after the second pull: the shade */
#define TWICE_MS 1200   /* the second pull starts within this of the first one's release */
#define BACK_MS 420     /* a lone quick pull in an app is "back" once no second one came */
#define PEEK_LINGER 1600
#define IDLE_MS 10000   /* the shade rolls up by itself */
#define PEEK_W 176
#define PEEK_H 54
#define PEEK_Y 26
#define BAR_W 340
#define BAR_H 58
#define BAR_Y 128
#define TOG_D 78
#define TOG_Y 228       /* the switches' top */
#define TOG_STEP 92
#define GLYPH 40

typedef struct { const char *name; int glyph, glyph_off; } toggle_t;
static const toggle_t TOGGLES[] = {
    {"Звук", GLYPH_SPEAKER, GLYPH_MUTE}, /* his voice and the clicks */
    {"Слух", GLYPH_MIC, GLYPH_MIC},       /* the mic: breath and bangs, the room's noise */
    {"Тряска", GLYPH_SHAKE, GLYPH_SHAKE}, /* he gets dizzy when shaken */
    {"Эко", GLYPH_LEAF, GLYPH_LEAF},      /* energy saving */
};
#define N_TOG (int)(sizeof TOGGLES / sizeof TOGGLES[0])

static struct {
    lv_obj_t *edge, *peek, *shade, *bar_fill, *bar_txt, *tog[N_TOG], *tog_icon[N_TOG];
    lv_draw_buf_t *glyph[GLYPH_COUNT];
    /* the pull */
    int y0;
    bool pulled, used, second, last_pull;
    uint32_t t_pulled, last_up;
    lv_timer_t *back;
    /* what shows */
    bool peek_held, shade_open;
    uint32_t peek_until, touched, last_tick;
    float peek_y, shade_y;
    /* the host's brightness and keeping; the simulator has none */
    int (*bright_get)(void);
    void (*bright_set)(int pct);
    void (*save)(void);
    int bright;
} sd = {.bright = 80};

void shell_on_settings(int (*get)(void), void (*set)(int pct), void (*save)(void))
{
    sd.bright_get = get, sd.bright_set = set, sd.save = save;
}
int shade_brightness(void) { return sd.bright_get ? sd.bright_get() : sd.bright; }
static void bright_set(int pct)
{
    pct = pct < 10 ? 10 : pct > 100 ? 100 : pct;
    if (sd.bright_set) sd.bright_set(pct);
    else sd.bright = pct;
}
static void keep(void)
{
    if (sd.save) sd.save();
}
int shade_state(void) { return sd.shade_open ? 2 : sd.peek && (sd.peek_held || sd.peek_until) ? 1 : 0; }

/* ---------- bits ---------- */

static lv_obj_t *plain(lv_obj_t *parent, int w, int h, int radius, uint32_t bg)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_CHAIN);
    return o;
}

static lv_draw_buf_t *glyph(int g) /* drawn once, tinted where used */
{
    if (!sd.glyph[g]) {
        lv_draw_buf_t *b = lv_draw_buf_create(GLYPH, GLYPH, LV_COLOR_FORMAT_A8, 0);
        LV_ASSERT_MALLOC(b);
        doodle_glyph(g, b->data, (int)b->header.stride, GLYPH);
        sd.glyph[g] = b;
    }
    return sd.glyph[g];
}

static lv_obj_t *glyph_image(lv_obj_t *parent, int g, uint32_t color)
{
    lv_obj_t *o = lv_image_create(parent);
    lv_image_set_src(o, glyph(g));
    lv_obj_set_style_image_recolor_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_image_recolor(o, lv_color_hex(color), 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

static uint32_t q5(uint32_t c) { return c & 0xF8F8F8; } /* dark greys tint green in RGB565 unless each channel is a multiple of 8 */
static int round_r(int h) { return th->radius == LV_RADIUS_CIRCLE ? h / 2 : th->radius; }

/* a battery and its percent, side by side */
static lv_obj_t *battery_row(lv_obj_t *parent)
{
    bool charging;
    int pct = shell_battery_level(&charging);
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 12, 0);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_t *cell = lv_obj_create(row); /* the body with its fill, the nub on the right */
    lv_obj_remove_style_all(cell);
    lv_obj_set_size(cell, 44, 22);
    lv_obj_remove_flag(cell, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_t *body = plain(cell, 40, 22, TH_TERMINAL ? 0 : 5, th->bg);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(body, 2, 0);
    lv_obj_set_style_border_color(body, lv_color_hex(th->text), 0);
    if (pct >= 0) {
        lv_obj_t *fill = plain(body, 4 + 28 * pct / 100, 14, TH_TERMINAL ? 0 : 2,
                               pct < 20 ? 0xFF453A : pct < 50 ? 0xFF9F0A : 0x34C759);
        lv_obj_set_pos(fill, 4, 4);
    }
    lv_obj_t *nub = plain(cell, 4, 10, TH_TERMINAL ? 0 : 1, th->text);
    lv_obj_set_pos(nub, 40, 6);
    char t[24];
    if (pct < 0) lv_snprintf(t, sizeof t, "--");
    else lv_snprintf(t, sizeof t, "%s%d%%", charging ? LV_SYMBOL_CHARGE " " : "", pct);
    th_text(row, th->body, th->text, t);
    return row;
}

/* ---------- the battery peek ---------- */

static void peek_show(void)
{
    if (!sd.peek) {
        sd.peek = plain(lv_layer_top(), PEEK_W, PEEK_H, round_r(PEEK_H), q5(th->panel));
        lv_obj_set_style_border_width(sd.peek, 1, 0);
        lv_obj_set_style_border_color(sd.peek, lv_color_hex(q5(th->faint)), 0);
        lv_obj_center(battery_row(sd.peek));
        sd.peek_y = -PEEK_H - 12;
        lv_obj_set_pos(sd.peek, (SCR - PEEK_W) / 2, (int32_t)sd.peek_y);
    }
    lv_obj_move_foreground(sd.peek);
    sd.peek_held = true;
    pip_wake();
}

/* ---------- the shade ---------- */

static bool tog_on(int i)
{
    switch (i) {
    case 0: return pip_feature_on(PIP_F_VOICE);
    case 1: return pip_feature_on(PIP_F_BLOW) || pip_feature_on(PIP_F_NOISE);
    case 2: return pip_feature_on(PIP_F_SHAKE);
    default: return pip_eco_on();
    }
}

static void tog_set(int i, bool on)
{
    switch (i) {
    case 0: pip_feature(PIP_F_VOICE, on); break;
    case 1: pip_feature(PIP_F_BLOW, on), pip_feature(PIP_F_NOISE, on); break;
    case 2: pip_feature(PIP_F_SHAKE, on); break;
    default: pip_eco(on); break;
    }
}

static void tog_show(int i)
{
    bool on = tog_on(i);
    lv_obj_set_style_bg_color(sd.tog[i], lv_color_hex(on ? th->accent : q5(th->panel)), 0);
    lv_image_set_src(sd.tog_icon[i], glyph(on ? TOGGLES[i].glyph : TOGGLES[i].glyph_off));
    lv_obj_set_style_image_recolor(sd.tog_icon[i], lv_color_hex(on ? th->bg : th->dim), 0);
}

static void bar_show(void)
{
    int pct = shade_brightness();
    int w = BAR_H + (BAR_W - BAR_H) * (pct - 10) / 90;
    bool inside = w >= 170; /* the percent rides the fill's end: in it, dark, when there is room, else just past it */
    lv_obj_set_width(sd.bar_fill, w);
    lv_label_set_text_fmt(sd.bar_txt, "%d%%", pct);
    lv_obj_set_style_text_color(sd.bar_txt, lv_color_hex(inside ? th->bg : th->text), 0);
    lv_obj_update_layout(sd.bar_fill);
    lv_obj_align_to(sd.bar_txt, sd.bar_fill, inside ? LV_ALIGN_RIGHT_MID : LV_ALIGN_OUT_RIGHT_MID, inside ? -18 : 14, 0);
}

static void touched(void)
{
    sd.touched = lv_tick_get();
    pip_wake();
}

static void bar_event(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    if (!sd.shade_open) return;
    if (c == LV_EVENT_PRESSED || c == LV_EVENT_PRESSING) {
        lv_point_t p;
        lv_area_t a;
        lv_indev_get_point(lv_indev_active(), &p);
        lv_obj_get_coords(lv_event_get_target_obj(e), &a);
        bright_set(10 + 90 * (p.x - a.x1 - BAR_H / 2) / (BAR_W - BAR_H));
        bar_show();
        touched();
    } else if (c == LV_EVENT_RELEASED) keep();
}

static void tog_event(lv_event_t *e)
{
    if (!sd.shade_open) return;
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    tog_set(i, !tog_on(i));
    tog_show(i);
    keep();
    touched();
    if (pip_feature_on(PIP_F_VOICE)) voice_say(VOICE_TICK);
}

static void shade_event(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_PRESSED) touched();
    else if (c == LV_EVENT_GESTURE && lv_indev_get_gesture_dir(lv_indev_active()) == LV_DIR_TOP) shade_close(); /* rolled up */
}

static void handle_event(lv_event_t *e)
{
    (void)e;
    shade_close();
}

static void shade_build(void)
{
    lv_obj_t *o = sd.shade = plain(lv_layer_top(), SCR, SCR, 0, th->bg);
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE); /* takes every touch while it is down */
    lv_obj_add_event_cb(o, shade_event, LV_EVENT_ALL, NULL);
    lv_obj_align(battery_row(o), LV_ALIGN_TOP_MID, 0, 62);

    lv_obj_t *bar = plain(o, BAR_W, BAR_H, round_r(BAR_H), q5(th->panel)); /* brightness: drag along it */
    lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, BAR_Y);
    lv_obj_add_flag(bar, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(bar, bar_event, LV_EVENT_ALL, NULL);
    sd.bar_fill = plain(bar, BAR_H, BAR_H, round_r(BAR_H), th->text);
    lv_obj_align(glyph_image(bar, GLYPH_SUN, th->bg), LV_ALIGN_LEFT_MID, (BAR_H - GLYPH) / 2, 0);
    sd.bar_txt = th_text(bar, th->body, th->text, "");
    bar_show();

    for (int i = 0; i < N_TOG; i++) {
        int cx = SCR / 2 + (int)((i - (N_TOG - 1) / 2.0f) * TOG_STEP);
        lv_obj_t *t = sd.tog[i] = plain(o, TOG_D, TOG_D, TH_TERMINAL ? 0 : LV_RADIUS_CIRCLE, q5(th->panel));
        lv_obj_set_pos(t, cx - TOG_D / 2, TOG_Y);
        lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(t, tog_event, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        sd.tog_icon[i] = glyph_image(t, TOGGLES[i].glyph, th->dim);
        lv_obj_center(sd.tog_icon[i]);
        tog_show(i);
        lv_obj_t *cap = th_text(o, th->small, th->dim, th_label(TOGGLES[i].name));
        lv_obj_align_to(cap, t, LV_ALIGN_OUT_BOTTOM_MID, 0, 8);
    }

    lv_obj_t *h = plain(o, 150, 60, 0, 0); /* the handle: tap it to roll the shade up */
    lv_obj_set_style_bg_opa(h, LV_OPA_TRANSP, 0);
    lv_obj_align(h, LV_ALIGN_BOTTOM_MID, 0, -34);
    lv_obj_add_flag(h, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(h, handle_event, LV_EVENT_CLICKED, NULL);
    lv_obj_center(plain(h, 56, 6, TH_TERMINAL ? 0 : 3, th->dim));

    sd.shade_y = -SCR;
    lv_obj_set_y(o, (int32_t)sd.shade_y);
}

static void shade_show(void)
{
    if (!sd.shade) shade_build();
    sd.shade_open = true;
    sd.peek_held = false, sd.peek_until = 0; /* the shade has the battery too */
    lv_obj_move_foreground(sd.shade);
    touched();
}

bool shade_close(void)
{
    if (!sd.shade_open) return false;
    sd.shade_open = false;
    return true;
}

/* ---------- the pull ---------- */

static void back_cb(lv_timer_t *t)
{
    (void)t;
    sd.back = NULL; /* a one-shot: LVGL deletes it */
    shell_back();
}

static void edge_event(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    lv_point_t p;
    uint32_t now = lv_tick_get();
    lv_indev_get_point(lv_indev_active(), &p);
    if (c == LV_EVENT_PRESSED) {
        sd.y0 = p.y, sd.pulled = sd.used = false;
        sd.second = sd.last_pull && lv_tick_diff(now, sd.last_up) < TWICE_MS;
        sd.last_pull = false;
        if (sd.back) lv_timer_delete(sd.back), sd.back = NULL; /* a second pull is coming: not "back" */
    } else if (c == LV_EVENT_PRESSING) {
        if (!sd.pulled && p.y - sd.y0 >= PULL) sd.pulled = true, sd.t_pulled = now;
        if (sd.pulled && !sd.used) {
            uint32_t held = lv_tick_diff(now, sd.t_pulled);
            if (sd.second && held >= SHADE_HOLD) sd.used = true, shade_show();
            else if (!sd.second && held >= PEEK_HOLD) sd.used = true, peek_show();
        }
    } else if (c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) {
        if (sd.peek_held) sd.peek_held = false, sd.peek_until = now + PEEK_LINGER;
        if (sd.pulled && !sd.used) {
            sd.last_pull = true, sd.last_up = now;
            if (!sd.second) {
                sd.back = lv_timer_create(back_cb, BACK_MS, NULL);
                lv_timer_set_repeat_count(sd.back, 1);
            }
        }
    }
}

/* slides, the shade's idle timeout, and the edge only where it belongs */
static void tick(lv_timer_t *t)
{
    (void)t;
    uint32_t now = lv_tick_get();
    float dt = fminf(lv_tick_diff(now, sd.last_tick) / 1000.0f, 0.1f), k = 1 - expf(-dt * 14);
    sd.last_tick = now;
    bool lit = pip_display_on();
    lv_obj_set_flag(sd.edge, LV_OBJ_FLAG_HIDDEN, sd.shade_open || !lit || !strcmp(shell_where(), "menu"));
    if (sd.peek) {
        bool want = lit && (sd.peek_held || (sd.peek_until && (int32_t)(sd.peek_until - now) > 0));
        if (!want) sd.peek_until = 0, sd.peek_held = false;
        float to = want ? PEEK_Y : -PEEK_H - 12;
        sd.peek_y = fabsf(to - sd.peek_y) < 1 ? to : sd.peek_y + (to - sd.peek_y) * k;
        if (!want && sd.peek_y <= -PEEK_H - 11) lv_obj_delete(sd.peek), sd.peek = NULL;
        else lv_obj_set_y(sd.peek, (int32_t)sd.peek_y);
    }
    if (sd.shade) {
        if (sd.shade_open && (!lit || lv_tick_diff(now, sd.touched) > IDLE_MS)) sd.shade_open = false;
        float to = sd.shade_open ? 0 : -SCR - 10;
        sd.shade_y = fabsf(to - sd.shade_y) < 1 ? to : sd.shade_y + (to - sd.shade_y) * k;
        if (!sd.shade_open && (sd.shade_y <= -SCR || !lit)) lv_obj_delete(sd.shade), sd.shade = NULL; /* built afresh next time: the theme may change */
        else lv_obj_set_y(sd.shade, (int32_t)sd.shade_y);
    }
}

void shade_create(void)
{
    lv_obj_remove_flag(lv_layer_top(), LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *o = sd.edge = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, EDGE_W, EDGE_H);
    lv_obj_align(o, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_CHAIN | LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(o, edge_event, LV_EVENT_ALL, NULL);
    sd.last_tick = lv_tick_get();
    lv_timer_create(tick, 33, NULL);
}
