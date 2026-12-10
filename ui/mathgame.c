/* «Математика»: 100 levels of sums to do in your head - adding, then taking away, then both, past ten, tens, two
   digits, the times table, dividing, and all of it mixed - five examples a level, four answers to tap. Each level is
   timed: the quicker, the more stars (up to three), and the best time stays. «Блиц»: as many as you can in 60 s, a
   record to beat. A menu: play on, blitz, start over (asked twice). The progress is kept (shell_save "math"). */
#include "mathgame.h"
#include "pip.h"
#include "shell.h"
#include "theme.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define SCR 466
#define LEVELS 100
#define PER_LEVEL 5
#define BLITZ_S 60
#define PENALTY_S 5        /* a wrong answer adds this to the level's time */
#define SAVE_VERSION 1
#define STAR 26            /* px */

typedef struct {
    uint8_t version, passed;     /* levels done, in order: the next one to play is passed + 1 */
    uint8_t stars[LEVELS];       /* best stars per level, 0..3 */
    uint16_t best[LEVELS];       /* best time per level, tenths of a second (0: never) */
    uint16_t blitz;              /* the blitz record */
} math_save_t;

static math_save_t sv;
static bool loaded;

enum { SCR_MENU, SCR_CONFIRM, SCR_PLAY, SCR_RESULT };
static struct {
    lv_obj_t *scr, *box;            /* everything of a screen lives in box, cleaned between screens */
    lv_obj_t *ex, *btn[4], *btn_text[4], *clock, *dots[PER_LEVEL], *score;
    lv_timer_t *tick;
    lv_draw_buf_t *star_on, *star_off;
    int screen, level, answer, opts[4], done, mistakes, score_n;
    bool blitz, locked;
    float t, lock_t;
    uint32_t rng;
} mg = {.rng = 0x9E3779B9u};

static uint32_t rnd(void) { mg.rng ^= mg.rng << 13, mg.rng ^= mg.rng >> 17, mg.rng ^= mg.rng << 5; return mg.rng; }
static int ri(int lo, int hi) { return hi <= lo ? lo : lo + (int)(rnd() % (uint32_t)(hi - lo + 1)); } /* lo..hi */

static void load(void)
{
    if (loaded) return;
    loaded = true;
    size_t n = sizeof sv;
    if (!shell_load("math", &sv, &n) || n != sizeof sv || sv.version != SAVE_VERSION || sv.passed > LEVELS) memset(&sv, 0, sizeof sv);
    sv.version = SAVE_VERSION;
}
static void save(void) { shell_save("math", &sv, sizeof sv); }

static int total_stars(void)
{
    int n = 0;
    for (int i = 0; i < LEVELS; i++) n += sv.stars[i];
    return n;
}

/* ---------- the examples: level 1..100, harder by a step every few levels, all doable in the head ---------- */
#define TIMES "\xC3\x97"  /* × */
#define DIVIDE ":"        /* as at school */
#define MINUS "\xE2\x88\x92" /* − */

static int make(int level, char *text, size_t n)
{
    int a, b, c, r, kind = 0; /* kind: 0 +, 1 -, 2 ×, 3 :, 4 a + b - c */
    int L = level;
    if (L > 90) { /* everything, mixed, now and then three numbers */
        int pick = ri(0, 9);
        L = pick < 2 ? ri(36, 60) : pick < 4 ? ri(71, 80) : pick < 6 ? ri(81, 90) : pick < 8 ? ri(41, 60) : -1;
        if (L < 0) {
            a = ri(5, 30), b = ri(2, 20), c = ri(1, a + b - 1);
            snprintf(text, n, "%d + %d " MINUS " %d", a, b, c);
            return a + b - c;
        }
    }
    if (L <= 10) { /* adding within 5, then within 10 */
        int top = L <= 4 ? 5 : 10;
        a = ri(0, top - 1), b = ri(1, top - a), kind = 0;
    } else if (L <= 20) { /* taking away within 10; now and then a sum again */
        if (L % 4 == 0 && ri(0, 2) == 0) a = ri(1, 8), b = ri(1, 10 - a), kind = 0;
        else a = ri(2, 10), b = ri(1, a), kind = 1;
    } else if (L <= 25) { /* both, within 20, not past a ten: 12 + 5, 17 − 4 */
        a = ri(11, 18), b = ri(1, 19 - a), kind = ri(0, 1);
        if (kind == 1) b = ri(1, a - 10);
    } else if (L <= 30) { /* past ten: 8 + 5, 13 − 6 */
        if ((kind = ri(0, 1)) == 0) a = ri(3, 9), b = ri(11 - a, 9);
        else a = ri(11, 18), b = ri(a - 9, 9);
    } else if (L <= 35) { /* whole tens: 30 + 40, 70 − 20 */
        a = ri(1, 9) * 10, kind = ri(0, 1);
        b = kind ? ri(1, a / 10) * 10 : ri(1, 10 - a / 10) * 10;
        if (kind == 0 && a + b > 100) b = 100 - a;
    } else if (L <= 40) { /* two digits and one, no carrying: 34 + 5, 47 − 3 */
        if ((kind = ri(0, 1)) == 0) a = ri(2, 9) * 10 + ri(0, 8), b = ri(1, 9 - a % 10);
        else a = ri(2, 9) * 10 + ri(1, 9), b = ri(1, a % 10);
    } else if (L <= 50) { /* two digits and one, carrying: 38 + 7, 52 − 6 */
        if ((kind = ri(0, 1)) == 0) a = ri(1, 8) * 10 + ri(3, 9), b = ri(10 - a % 10, 9);
        else a = ri(2, 9) * 10 + ri(0, 6), b = ri(a % 10 + 1, 9);
    } else if (L <= 55) { /* two digits each, no carrying: 23 + 14, 58 − 32 */
        if ((kind = ri(0, 1)) == 0) a = ri(1, 7) * 10 + ri(0, 7), b = ri(1, 8 - a / 10) * 10 + ri(0, 9 - a % 10);
        else a = ri(3, 9) * 10 + ri(2, 9), b = ri(1, a / 10 - 1) * 10 + ri(0, a % 10);
    } else if (L <= 60) { /* two digits each, carrying: 27 + 15, 61 − 28 */
        if ((kind = ri(0, 1)) == 0) a = ri(1, 6) * 10 + ri(2, 9), b = ri(1, 8 - a / 10) * 10 + ri(10 - a % 10, 9);
        else a = ri(3, 9) * 10 + ri(0, 7), b = ri(1, a / 10 - 2) * 10 + ri(a % 10 + 1, 9);
    } else if (L <= 65) { /* times 2, 10 and 5 */
        static const int m[] = {2, 10, 5};
        a = m[ri(0, L <= 62 ? 1 : 2)], b = ri(1, 10), kind = 2;
    } else if (L <= 70) { /* times 3 and 4 (and the easy ones) */
        static const int m[] = {3, 4, 2, 5};
        a = m[ri(0, L <= 67 ? 1 : 3)], b = ri(1, 10), kind = 2;
    } else if (L <= 75) { /* times 6 and 7 */
        a = ri(6, 7), b = ri(2, 9), kind = 2;
        if (L >= 74 && ri(0, 1)) a = ri(2, 5);
    } else if (L <= 80) { /* times 8 and 9, then the whole table */
        a = L <= 77 ? ri(8, 9) : ri(2, 9), b = ri(2, 9), kind = 2;
    } else if (L <= 85) { /* dividing by 2..5 */
        b = ri(2, 5), r = ri(1, 10), a = b * r, kind = 3;
    } else { /* dividing by 6..9, and by anything */
        b = L <= 88 ? ri(6, 9) : ri(2, 9), r = ri(2, 9), a = b * r, kind = 3;
    }
    if (kind == 2 && ri(0, 1)) c = a, a = b, b = c; /* 3 × 7 or 7 × 3 */
    switch (kind) {
    case 0: snprintf(text, n, "%d + %d", a, b); return a + b;
    case 1: snprintf(text, n, "%d " MINUS " %d", a, b); return a - b;
    case 2: snprintf(text, n, "%d " TIMES " %d", a, b); return a * b;
    default: snprintf(text, n, "%d " DIVIDE " %d", a, b); return a / b;
    }
}

/* three wrong answers near the right one: off by one or two, by ten, a neighbour in the table */
static void options(int answer, int *o, int *right)
{
    static const int near[] = {1, -1, 2, -2, 10, -10, 3, -3, 5, -5};
    int k = 0;
    o[k++] = answer;
    for (int tries = 0; k < 4 && tries < 60; tries++) {
        int v = answer + near[ri(0, answer >= 15 ? 9 : 7)];
        bool dup = v < 0;
        for (int i = 0; i < k; i++) dup |= o[i] == v;
        if (!dup) o[k++] = v;
    }
    for (int v = answer + 1; k < 4; v++) o[k++] = v;
    for (int i = 3; i > 0; i--) { /* shuffled */
        int j = ri(0, i), t = o[i];
        o[i] = o[j], o[j] = t;
    }
    for (int i = 0; i < 4; i++)
        if (o[i] == answer) *right = i;
}

/* ---------- drawing bits ---------- */
static void star_draw(lv_draw_buf_t *b, uint32_t color)
{
    for (int y = 0; y < STAR; y++)
        for (int x = 0; x < STAR; x++) {
            float px = x + .5f - STAR / 2.0f, py = y + .5f - STAR / 2.0f, a = atan2f(py, px) + 1.5708f, r = hypotf(px, py);
            float k = fmodf(a + 6.2832f * 2, 1.2566f) / 1.2566f;              /* within one of the five points */
            float edge = STAR * (0.22f + 0.26f * fabsf(1 - 2 * k));          /* in at the notches, out at the tips */
            float in = fminf(1, fmaxf(0, edge - r + 0.5f));
            ((uint32_t *)(b->data + y * b->header.stride))[x] = (uint32_t)(in * 255) << 24 | (color & 0xFFFFFF);
        }
}

static lv_obj_t *stars_row(lv_obj_t *parent, int n, int y)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, 3 * (STAR + 8), STAR);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, y);
    for (int i = 0; i < 3; i++) {
        lv_obj_t *s = lv_image_create(row);
        lv_image_set_src(s, i < n ? mg.star_on : mg.star_off);
        lv_obj_set_pos(s, i * (STAR + 8) + 4, 0);
    }
    return row;
}

static void fmt_time(char *out, size_t n, float secs)
{
    int t = (int)(secs * 10 + 0.5f);
    snprintf(out, n, "%d:%02d.%d", t / 600, t / 10 % 60, t % 10);
}

static void show(int screen);
int math_right(void);

/* the stars a level's time earns: three if about (3 + level/25) s an example, two within 1.6 times that */
static int stars_for(int level, float secs)
{
    float good = PER_LEVEL * (3 + level / 25.0f);
    return secs <= good ? 3 : secs <= good * 1.6f ? 2 : 1;
}

/* ---------- playing ---------- */
static void next_example(void)
{
    char text[32];
    int lv = mg.blitz ? (sv.passed < 10 ? ri(1, 10) : ri(sv.passed > 60 ? sv.passed - 40 : 1, sv.passed)) : mg.level;
    mg.answer = make(lv, text, sizeof text);
    int right = 0;
    options(mg.answer, mg.opts, &right);
    lv_label_set_text_fmt(mg.ex, "%s = ?", text);
    for (int i = 0; i < 4; i++) {
        lv_label_set_text_fmt(mg.btn_text[i], "%d", mg.opts[i]);
        lv_obj_set_style_bg_color(mg.btn[i], lv_color_hex(th->panel), 0);
        lv_obj_set_style_bg_opa(mg.btn[i], LV_OPA_COVER, 0);
    }
    mg.locked = false;
}

static void finish_level(void)
{
    float secs = mg.t + mg.mistakes * PENALTY_S;
    int lv = mg.level - 1, st = stars_for(mg.level, secs), was = sv.stars[lv];
    uint16_t tenths = (uint16_t)fminf(65000, secs * 10 + 0.5f);
    bool record = sv.best[lv] && tenths < sv.best[lv];
    if (!sv.best[lv] || tenths < sv.best[lv]) sv.best[lv] = tenths;
    if (st > sv.stars[lv]) sv.stars[lv] = (uint8_t)st;
    if (mg.level > sv.passed) sv.passed = (uint8_t)mg.level;
    save();
    if (st == 3 && (was < 3 || record)) pip_game(PIP_GAME_RECORD); /* he is impressed */
    mg.t = secs, mg.score_n = st;
    show(SCR_RESULT);
}

static void finish_blitz(void)
{
    if (mg.score_n > sv.blitz) sv.blitz = (uint16_t)mg.score_n, save(), pip_game(PIP_GAME_RECORD);
    show(SCR_RESULT);
}

static void answer(int i)
{
    if (mg.screen != SCR_PLAY || mg.locked || i < 0 || i > 3) return;
    bool ok = mg.opts[i] == mg.answer;
    lv_obj_set_style_bg_color(mg.btn[i], lv_color_hex(ok ? 0x2FBF5A : 0xE5484D), 0);
    if (ok) {
        mg.locked = true, mg.lock_t = 0.35f; /* green a moment, then the next */
        if (mg.blitz) mg.score_n++, lv_label_set_text_fmt(mg.score, "%d", mg.score_n);
        else {
            lv_obj_set_style_bg_color(mg.dots[mg.done], lv_color_hex(0x2FBF5A), 0);
            mg.done++;
        }
    } else {
        mg.mistakes++;
        if (mg.blitz) mg.t += 2; /* blitz: a wrong answer costs two seconds */
    }
}
static void answer_cb(lv_event_t *e) { answer((int)(intptr_t)lv_obj_get_user_data(lv_event_get_current_target(e))); }
void math_tap(bool right) /* the sims: tap the right answer, or a wrong one */
{
    int r = math_right();
    answer(right ? r : (r + 1) % 4);
}

static void tick(lv_timer_t *t)
{
    (void)t;
    if (mg.screen != SCR_PLAY) return;
    float dt = 0.1f;
    mg.t += dt;
    if (mg.locked && (mg.lock_t -= dt) <= 0) {
        if (!mg.blitz && mg.done >= PER_LEVEL) { finish_level(); return; }
        next_example();
    }
    char buf[16];
    if (mg.blitz) {
        float left = BLITZ_S - mg.t;
        if (left <= 0) { finish_blitz(); return; }
        snprintf(buf, sizeof buf, "%d", (int)ceilf(left));
    } else fmt_time(buf, sizeof buf, mg.t + mg.mistakes * PENALTY_S);
    lv_label_set_text(mg.clock, buf);
}

static void build_play(void)
{
    lv_obj_t *b = mg.box;
    char head[32];
    if (mg.blitz) snprintf(head, sizeof head, "%s", th_label("Блиц"));
    else snprintf(head, sizeof head, "%s %d", th_label("Уровень"), mg.level);
    th_text_at(b, th->small, th->dim, head, -1, 40);
    mg.clock = th_text_at(b, th->small, th->accent, "", -1, 68);
    if (mg.blitz) mg.score = th_text_at(b, th->body, th->text, "0", -1, 100);
    else
        for (int i = 0; i < PER_LEVEL; i++) { /* five dots: done in green */
            mg.dots[i] = th_box(b, SCR / 2 - (PER_LEVEL * 22) / 2 + i * 22 + 4, 104, 14, 14, LV_RADIUS_CIRCLE, th->faint);
        }
    mg.ex = th_text_at(b, th->body, th->text, "", -1, 158);
    lv_obj_set_style_transform_scale(mg.ex, 410, 0); /* big: the example is the point */
    lv_obj_set_style_transform_pivot_x(mg.ex, LV_PCT(50), 0);
    lv_obj_set_style_transform_pivot_y(mg.ex, LV_PCT(50), 0);
    for (int i = 0; i < 4; i++) { /* the answers, two by two */
        int x = SCR / 2 + (i % 2 ? 8 : -8 - 132), y = 262 + (i / 2) * 82;
        lv_obj_t *o = mg.btn[i] = th_box(b, x, y, 132, 70, th->radius == LV_RADIUS_CIRCLE ? 35 : th->radius, th->panel);
        lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_user_data(o, (void *)(intptr_t)i);
        lv_obj_add_event_cb(o, answer_cb, LV_EVENT_PRESSED, NULL);
        mg.btn_text[i] = th_text(o, th->body, th->text, "");
        lv_obj_center(mg.btn_text[i]);
    }
    mg.t = 0, mg.done = 0, mg.mistakes = 0, mg.score_n = 0;
    next_example();
}

/* ---------- the menu, the confirmation, the result ---------- */
static void play_cb(lv_event_t *e)
{
    (void)e;
    mg.blitz = false;
    mg.level = sv.passed < LEVELS ? sv.passed + 1 : LEVELS;
    show(SCR_PLAY);
}
static void blitz_cb(lv_event_t *e) { (void)e; mg.blitz = true; show(SCR_PLAY); }
static void reset_cb(lv_event_t *e) { (void)e; show(SCR_CONFIRM); }
static void yes_cb(lv_event_t *e)
{
    (void)e;
    memset(&sv, 0, sizeof sv);
    sv.version = SAVE_VERSION;
    save();
    show(SCR_MENU);
}
static void menu_cb(lv_event_t *e) { (void)e; show(SCR_MENU); }
static void again_cb(lv_event_t *e) { (void)e; show(SCR_PLAY); }
static void next_cb(lv_event_t *e)
{
    (void)e;
    if (mg.level < LEVELS) mg.level++;
    show(SCR_PLAY);
}

static void build_menu(void)
{
    lv_obj_t *b = mg.box;
    char line[48];
    th_text_at(b, th->body, th->text, th_label("Математика"), -1, 52);
    snprintf(line, sizeof line, "%s %d %s 100", th_label("Пройдено"), sv.passed, th_label("из"));
    th_text_at(b, th->small, th->dim, line, -1, 98);
    lv_obj_t *row = lv_obj_create(b); /* a star and the count: the score to beat */
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_SIZE_CONTENT, STAR);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 6, 0);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 128);
    lv_image_set_src(lv_image_create(row), mg.star_on);
    snprintf(line, sizeof line, "%d / 300", total_stars());
    th_text(row, th->small, th->text, line);
    snprintf(line, sizeof line, "%s: %d", th_label("Рекорд блица"), sv.blitz);
    th_text_at(b, th->small, th->dim, line, -1, 162);
    const char *go = sv.passed == 0 ? "Играть" : sv.passed >= LEVELS ? "Ещё раз 100-й" : "Дальше";
    char label[40];
    if (sv.passed > 0 && sv.passed < LEVELS) snprintf(label, sizeof label, "%s %d", th_label("Уровень"), sv.passed + 1);
    else snprintf(label, sizeof label, "%s", th_label(go));
    th_button_at(b, SCR / 2 - 120, 206, 240, label, true, play_cb);
    th_button_at(b, SCR / 2 - 120, 262, 240, th_label("Блиц 60 с"), false, blitz_cb);
    th_button_at(b, SCR / 2 - 100, 318, 200, th_label("Обнулить"), false, reset_cb);
}

static void build_confirm(void)
{
    lv_obj_t *b = mg.box;
    th_text_at(b, th->body, th->text, th_label("Обнулить всё?"), -1, 130);
    th_text_at(b, th->small, th->dim, th_label("Уровни, звёзды и рекорд"), -1, 176);
    th_button_at(b, SCR / 2 - 150, 240, 140, th_label("Да"), false, yes_cb);
    th_button_at(b, SCR / 2 + 10, 240, 140, th_label("Нет"), true, menu_cb);
}

static void build_result(void)
{
    lv_obj_t *b = mg.box;
    char line[48], tm[16];
    if (mg.blitz) {
        bool rec = mg.score_n >= sv.blitz && mg.score_n > 0;
        th_text_at(b, th->body, th->text, th_label(rec ? "Новый рекорд!" : "Время вышло!"), -1, 110);
        snprintf(line, sizeof line, "%s: %d", th_label("Решено"), mg.score_n);
        th_text_at(b, th->body, th->accent, line, -1, 160);
        snprintf(line, sizeof line, "%s: %d", th_label("Рекорд"), sv.blitz);
        th_text_at(b, th->small, th->dim, line, -1, 206);
        th_button_at(b, SCR / 2 - 150, 262, 140, th_label("Ещё"), true, again_cb);
    } else {
        snprintf(line, sizeof line, "%s %d %s", th_label("Уровень"), mg.level, th_label("пройден!"));
        th_text_at(b, th->body, th->text, line, -1, 96);
        stars_row(b, mg.score_n, 144);
        fmt_time(tm, sizeof tm, mg.t);
        snprintf(line, sizeof line, "%s %s", th_label("Время"), tm);
        th_text_at(b, th->small, th->text, line, -1, 186);
        fmt_time(tm, sizeof tm, sv.best[mg.level - 1] / 10.0f);
        snprintf(line, sizeof line, mg.mistakes ? "%s %s, %s: %d" : "%s %s", th_label("Лучшее"), tm, th_label("ошибок"), mg.mistakes);
        th_text_at(b, th->small, th->dim, line, -1, 214);
        th_button_at(b, SCR / 2 - 150, 262, 140, th_label(mg.level < LEVELS ? "Дальше" : "Ещё раз"), true, mg.level < LEVELS ? next_cb : again_cb);
    }
    th_button_at(b, SCR / 2 + 10, 262, 140, th_label("Меню"), false, menu_cb);
}

static void show(int screen)
{
    mg.screen = screen;
    lv_obj_clean(mg.box);
    switch (screen) {
    case SCR_MENU: build_menu(); break;
    case SCR_CONFIRM: build_confirm(); break;
    case SCR_PLAY: build_play(); break;
    default: build_result(); break;
    }
}

void math_open(lv_obj_t *scr)
{
    load();
    th_screen(scr);
    mg.scr = scr;
    mg.rng = lv_tick_get() * 2654435761u | 1;
    if (!mg.star_on) {
        mg.star_on = lv_draw_buf_create(STAR, STAR, LV_COLOR_FORMAT_ARGB8888, 0);
        mg.star_off = lv_draw_buf_create(STAR, STAR, LV_COLOR_FORMAT_ARGB8888, 0);
        if (mg.star_on) star_draw(mg.star_on, 0xFFC531);
        if (mg.star_off) star_draw(mg.star_off, 0x3A3A3A);
    }
    mg.box = lv_obj_create(scr);
    lv_obj_remove_style_all(mg.box);
    lv_obj_set_size(mg.box, SCR, SCR);
    lv_obj_remove_flag(mg.box, LV_OBJ_FLAG_SCROLLABLE);
    mg.tick = lv_timer_create(tick, 100, NULL);
    show(SCR_MENU);
}

void math_close(void)
{
    if (mg.tick) lv_timer_delete(mg.tick), mg.tick = NULL;
    mg.box = NULL, mg.screen = SCR_MENU;
}

/* a side button: in a level or the confirmation, back to the menu (the shell's back otherwise) */
bool math_button(int id)
{
    (void)id;
    if (mg.screen == SCR_MENU) return false;
    show(SCR_MENU);
    return true;
}

/* for the sims' checks */
int math_passed(void) { load(); return sv.passed; }
int math_screen(void) { return mg.screen; }
int math_right(void) { /* which answer button is right now */
    for (int i = 0; i < 4; i++)
        if (mg.opts[i] == mg.answer) return i;
    return -1;
}
int math_example(int level, char *text, size_t n) { return make(level, text, n); }
