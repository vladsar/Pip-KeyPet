/* «Найди пару»: cards face down, open two at a time, a pair stays open, the rest turn back. Three sizes (4, 6, 8 pairs),
   moves and time counted, the fewest moves and the best time per size kept (shell_save "pairs"). The faces are Pip's
   foods (doodle_food), a heart and a star, drawn once at the card's size. A menu: the three sizes, start over (asked
   twice). A card turns by shrinking its width to nothing and back (no transform layers: cheap on the board). */
#include "pairs.h"
#include "doodle.h"
#include "pip.h"
#include "shell.h"
#include "theme.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define SCR 466
#define MAX_PAIRS 8
#define MAX_CARDS (MAX_PAIRS * 2)
#define FACES 8
#define FLIP_MS 90       /* each half of a turn */
#define MISS_MS 850      /* two different cards stay open this long */
#define SAVE_VERSION 1
#define BACK_COLOR 0x5E5CE6
#define FACE_COLOR 0xF2EEE6
#define MATCH_COLOR 0x2FBF5A

static const int PAIRS[3] = {4, 6, 8};
static const char *const LEVEL_NAME[3] = {"Легко", "Средне", "Сложно"};
/* the grid of each size: columns, rows, card and gap (px), where its middle is: all corners inside the round glass */
static const int GRID[3][5] = {{4, 2, 84, 10, 256}, {4, 3, 76, 8, 256}, {4, 4, 68, 8, 252}};

typedef struct {
    uint8_t version, pad;
    uint16_t moves[3], tenths[3]; /* 0: never */
} pairs_save_t;

static pairs_save_t sv;
static bool loaded;

enum { SCR_MENU, SCR_CONFIRM, SCR_PLAY, SCR_RESULT };
enum { CARD_DOWN, CARD_UP, CARD_DONE };
static struct {
    lv_obj_t *scr, *box, *card[MAX_CARDS], *pic[MAX_CARDS], *mark[MAX_CARDS], *moves_l, *time_l;
    lv_draw_buf_t *face[FACES];
    int face_px;
    lv_timer_t *tick;
    int screen, level, n, face_of[MAX_CARDS], state[MAX_CARDS], open[2], n_open, moves, found;
    uint32_t miss_until, started, done_at;
    float secs;
    bool rec_moves, rec_time;
    uint32_t rng;
} pg = {.rng = 0x68E31DA4u};

static uint32_t rnd(void) { pg.rng ^= pg.rng << 13, pg.rng ^= pg.rng >> 17, pg.rng ^= pg.rng << 5; return pg.rng; }

static void load(void)
{
    if (loaded) return;
    loaded = true;
    size_t n = sizeof sv;
    if (!shell_load("pairs", &sv, &n) || n != sizeof sv || sv.version != SAVE_VERSION) memset(&sv, 0, sizeof sv);
    sv.version = SAVE_VERSION;
}
static void save(void) { shell_save("pairs", &sv, sizeof sv); }

static void show(int screen);

/* ---------- the faces ---------- */
static void star(uint32_t *px, int s, uint32_t rgb)
{
    for (int y = 0; y < s; y++)
        for (int x = 0; x < s; x++) {
            float fx = x + .5f - s / 2.0f, fy = y + .5f - s / 2.0f, a = atan2f(fy, fx) + 1.5708f, r = hypotf(fx, fy);
            float k = fmodf(a + 6.2832f * 2, 1.2566f) / 1.2566f;
            float edge = s * (0.2f + 0.27f * fabsf(1 - 2 * k));
            float in = fminf(1, fmaxf(0, edge - r + 0.5f));
            px[y * s + x] = (uint32_t)(in * 255) << 24 | (rgb & 0xFFFFFF);
        }
}

static void faces_make(int size)
{
    if (pg.face_px == size && pg.face[0]) return;
    for (int i = 0; i < FACES; i++)
        if (pg.face[i]) lv_draw_buf_destroy(pg.face[i]), pg.face[i] = NULL;
    pg.face_px = size;
    for (int i = 0; i < FACES; i++) {
        lv_draw_buf_t *b = pg.face[i] = lv_draw_buf_create(size, size, LV_COLOR_FORMAT_ARGB8888, size * 4);
        if (!b) continue;
        uint32_t *px = (uint32_t *)b->data;
        if (i < FOOD_COUNT) doodle_food(i, px, size, size, NULL, 0, 1);
        else if (i == FOOD_COUNT) doodle_heart(px, size, size, 0xFF5C8A);
        else star(px, size, 0xFFC531);
    }
}

/* ---------- a card ---------- */
static void card_paint(int i)
{
    bool up = pg.state[i] != CARD_DOWN;
    lv_obj_set_style_bg_color(pg.card[i], lv_color_hex(up ? FACE_COLOR : BACK_COLOR), 0);
    lv_obj_set_style_border_width(pg.card[i], pg.state[i] == CARD_DONE ? 4 : 0, 0);
    if (up) lv_obj_remove_flag(pg.pic[i], LV_OBJ_FLAG_HIDDEN), lv_obj_add_flag(pg.mark[i], LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(pg.pic[i], LV_OBJ_FLAG_HIDDEN), lv_obj_remove_flag(pg.mark[i], LV_OBJ_FLAG_HIDDEN);
}

static int card_x(int i, int w) /* its left edge for a width w, keeping its middle */
{
    const int *g = GRID[pg.level];
    int col = i % g[0], span = g[0] * g[2] + (g[0] - 1) * g[3];
    return (SCR - span) / 2 + col * (g[2] + g[3]) + (g[2] - w) / 2;
}

static void flip_width(void *obj, int32_t w)
{
    int i = (int)(intptr_t)lv_obj_get_user_data(obj);
    lv_obj_set_width(obj, w);
    lv_obj_set_x(obj, card_x(i, w));
}
static void flip_half(lv_anim_t *a);
static void flip(int i) /* shrink, show the other side, grow back */
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, pg.card[i]);
    lv_anim_set_exec_cb(&a, flip_width);
    lv_anim_set_values(&a, GRID[pg.level][2], 0);
    lv_anim_set_duration(&a, FLIP_MS);
    lv_anim_set_completed_cb(&a, flip_half);
    lv_anim_start(&a);
}
static void flip_half(lv_anim_t *a)
{
    lv_obj_t *o = a->var;
    card_paint((int)(intptr_t)lv_obj_get_user_data(o));
    lv_anim_t b;
    lv_anim_init(&b);
    lv_anim_set_var(&b, o);
    lv_anim_set_exec_cb(&b, flip_width);
    lv_anim_set_values(&b, 0, GRID[pg.level][2]);
    lv_anim_set_duration(&b, FLIP_MS);
    lv_anim_start(&b);
}

static void labels(void)
{
    lv_label_set_text_fmt(pg.moves_l, "%s: %d", th_label("Ходы"), pg.moves);
    int t = (int)pg.secs;
    lv_label_set_text_fmt(pg.time_l, "%d:%02d", t / 60, t % 60);
}

static void finish(void)
{
    int L = pg.level;
    uint16_t tenths = (uint16_t)fminf(65000, pg.secs * 10 + 0.5f);
    bool had = sv.moves[L] != 0;
    pg.rec_moves = !sv.moves[L] || pg.moves < sv.moves[L];
    pg.rec_time = !sv.tenths[L] || tenths < sv.tenths[L];
    if (pg.rec_moves) sv.moves[L] = (uint16_t)pg.moves;
    if (pg.rec_time) sv.tenths[L] = tenths;
    if (pg.rec_moves || pg.rec_time) save();
    if (had && (pg.rec_moves || pg.rec_time)) pip_game(PIP_GAME_RECORD);
    show(SCR_RESULT);
}

static void tap(int i)
{
    if (pg.screen != SCR_PLAY || i < 0 || i >= pg.n || pg.state[i] != CARD_DOWN || pg.n_open >= 2 || pg.done_at) return;
    if (!pg.started) pg.started = lv_tick_get(); /* the clock starts with the first card */
    pg.state[i] = CARD_UP;
    pg.open[pg.n_open++] = i;
    flip(i);
    if (pg.n_open < 2) return;
    pg.moves++;
    int a = pg.open[0], b = pg.open[1];
    if (pg.face_of[a] == pg.face_of[b]) {
        pg.state[a] = pg.state[b] = CARD_DONE, pg.n_open = 0, pg.found++;
        card_paint(a); /* the green edge at once; b gets it as its turn ends */
        if (pg.found == pg.n / 2) pg.done_at = lv_tick_get() + 700;
    } else pg.miss_until = lv_tick_get() + MISS_MS;
    labels();
}
static void tap_cb(lv_event_t *e) { tap((int)(intptr_t)lv_obj_get_user_data(lv_event_get_current_target(e))); }

static void tick(lv_timer_t *t)
{
    (void)t;
    if (pg.screen != SCR_PLAY) return;
    uint32_t now = lv_tick_get();
    if (pg.started && !pg.done_at) pg.secs = (now - pg.started) / 1000.0f, labels();
    if (pg.n_open == 2 && (int32_t)(now - pg.miss_until) >= 0) { /* not a pair: both turn back */
        for (int k = 0; k < 2; k++) pg.state[pg.open[k]] = CARD_DOWN, flip(pg.open[k]);
        pg.n_open = 0;
    }
    if (pg.done_at && (int32_t)(now - pg.done_at) >= 0) finish();
}

static void build_play(void)
{
    lv_obj_t *b = pg.box;
    const int *g = GRID[pg.level];
    pg.n = PAIRS[pg.level] * 2;
    faces_make(g[2] - 14);
    for (int i = 0; i < pg.n; i++) pg.face_of[i] = i / 2;
    if (pg.n / 2 < FACES) { /* a different choice of faces each game */
        int pick[FACES];
        for (int i = 0; i < FACES; i++) pick[i] = i;
        for (int i = FACES - 1; i > 0; i--) { int j = rnd() % (i + 1), t = pick[i]; pick[i] = pick[j], pick[j] = t; }
        for (int i = 0; i < pg.n; i++) pg.face_of[i] = pick[i / 2];
    }
    for (int i = pg.n - 1; i > 0; i--) { int j = rnd() % (i + 1), t = pg.face_of[i]; pg.face_of[i] = pg.face_of[j], pg.face_of[j] = t; }
    int span_h = g[1] * g[2] + (g[1] - 1) * g[3], top = g[4] - span_h / 2;
    for (int i = 0; i < pg.n; i++) {
        int y = top + (i / g[0]) * (g[2] + g[3]);
        lv_obj_t *c = pg.card[i] = th_box(b, 0, y, g[2], g[2], 14, BACK_COLOR);
        lv_obj_set_user_data(c, (void *)(intptr_t)i);
        lv_obj_set_x(c, card_x(i, g[2]));
        lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_border_color(c, lv_color_hex(MATCH_COLOR), 0);
        lv_obj_add_event_cb(c, tap_cb, LV_EVENT_PRESSED, NULL);
        pg.pic[i] = lv_image_create(c);
        lv_image_set_src(pg.pic[i], pg.face[pg.face_of[i]]);
        lv_obj_center(pg.pic[i]);
        pg.mark[i] = th_text(c, th->body, 0xFFFFFF, "?");
        lv_obj_center(pg.mark[i]);
        pg.state[i] = CARD_DOWN;
        card_paint(i);
    }
    pg.moves_l = th_text_at(b, th->small, th->text, "", SCR / 2 - 110, top - 50);
    pg.time_l = th_text_at(b, th->small, th->accent, "", SCR / 2 + 50, top - 50);
    pg.moves = pg.found = pg.n_open = 0, pg.started = pg.done_at = 0, pg.secs = 0;
    labels();
}

/* ---------- the menu, the confirmation, the result ---------- */
static void level_cb(lv_event_t *e)
{
    pg.level = (int)(intptr_t)lv_obj_get_user_data(lv_event_get_current_target(e));
    show(SCR_PLAY);
}
static void again_cb(lv_event_t *e) { (void)e; show(SCR_PLAY); }
static void reset_cb(lv_event_t *e) { (void)e; show(SCR_CONFIRM); }
static void menu_cb(lv_event_t *e) { (void)e; show(SCR_MENU); }
static void yes_cb(lv_event_t *e)
{
    (void)e;
    memset(&sv, 0, sizeof sv);
    sv.version = SAVE_VERSION;
    save();
    show(SCR_MENU);
}

static void build_menu(void)
{
    lv_obj_t *b = pg.box;
    th_text_at(b, th->body, th->text, th_label("Найди пару"), -1, 52);
    for (int L = 0; L < 3; L++) {
        char label[48];
        if (sv.moves[L]) snprintf(label, sizeof label, "%s · %s %d", th_label(LEVEL_NAME[L]), th_label("рекорд"), sv.moves[L]);
        else snprintf(label, sizeof label, "%s · %d %s", th_label(LEVEL_NAME[L]), PAIRS[L], th_label(PAIRS[L] < 5 ? "пары" : "пар"));
        lv_obj_t *btn = th_button_at(b, SCR / 2 - 140, 104 + L * 58, 280, label, L == 0, level_cb);
        lv_obj_set_user_data(btn, (void *)(intptr_t)L);
    }
    th_text_at(b, th->small, th->dim, th_label("Рекорд - меньше ходов"), -1, 286);
    th_button_at(b, SCR / 2 - 100, 324, 200, th_label("Обнулить"), false, reset_cb);
}

static void build_confirm(void)
{
    lv_obj_t *b = pg.box;
    th_text_at(b, th->body, th->text, th_label("Обнулить рекорды?"), -1, 140);
    th_button_at(b, SCR / 2 - 150, 230, 140, th_label("Да"), false, yes_cb);
    th_button_at(b, SCR / 2 + 10, 230, 140, th_label("Нет"), true, menu_cb);
}

static void build_result(void)
{
    lv_obj_t *b = pg.box;
    int L = pg.level, t = (int)pg.secs, bt = sv.tenths[L] / 10;
    char line[64];
    th_text_at(b, th->body, th->text, th_label(pg.rec_moves || pg.rec_time ? "Новый рекорд!" : "Все пары найдены!"), -1, 86);
    snprintf(line, sizeof line, "%s: %d", th_label("Ходы"), pg.moves);
    th_text_at(b, th->body, th->accent, line, -1, 134);
    snprintf(line, sizeof line, "%s %d:%02d", th_label("Время"), t / 60, t % 60);
    th_text_at(b, th->small, th->text, line, -1, 178);
    snprintf(line, sizeof line, "%s: %d %s, %d:%02d", th_label("Рекорд"), sv.moves[L], th_label("ходов"), bt / 60, bt % 60);
    th_text_at(b, th->small, th->dim, line, -1, 208);
    th_button_at(b, SCR / 2 - 150, 262, 140, th_label("Ещё"), true, again_cb);
    th_button_at(b, SCR / 2 + 10, 262, 140, th_label("Меню"), false, menu_cb);
}

static void show(int screen)
{
    for (int i = 0; i < MAX_CARDS; i++)
        if (pg.card[i]) lv_anim_delete(pg.card[i], flip_width), pg.card[i] = NULL;
    pg.screen = screen;
    lv_obj_clean(pg.box);
    switch (screen) {
    case SCR_MENU: build_menu(); break;
    case SCR_CONFIRM: build_confirm(); break;
    case SCR_PLAY: build_play(); break;
    default: build_result(); break;
    }
}

void pairs_open(lv_obj_t *scr)
{
    load();
    th_screen(scr);
    pg.scr = scr;
    pg.rng = lv_tick_get() * 2654435761u | 1;
    pg.box = lv_obj_create(scr);
    lv_obj_remove_style_all(pg.box);
    lv_obj_set_size(pg.box, SCR, SCR);
    lv_obj_remove_flag(pg.box, LV_OBJ_FLAG_SCROLLABLE);
    pg.tick = lv_timer_create(tick, 50, NULL);
    show(SCR_MENU);
}

void pairs_close(void)
{
    for (int i = 0; i < MAX_CARDS; i++)
        if (pg.card[i]) lv_anim_delete(pg.card[i], flip_width), pg.card[i] = NULL;
    if (pg.tick) lv_timer_delete(pg.tick), pg.tick = NULL;
    for (int i = 0; i < FACES; i++) /* the pictures go: PSRAM back for «Привет» */
        if (pg.face[i]) lv_draw_buf_destroy(pg.face[i]), pg.face[i] = NULL;
    pg.face_px = 0;
    pg.box = NULL, pg.screen = SCR_MENU;
}

bool pairs_button(int id)
{
    (void)id;
    if (pg.screen == SCR_MENU) return false;
    show(SCR_MENU);
    return true;
}

int pairs_screen(void) { return pg.screen; }
int pairs_found(void) { return pg.found; }
int pairs_moves(void) { return pg.moves; }
int pairs_best(int level) { load(); return level >= 0 && level < 3 ? sv.moves[level] : 0; }
void pairs_tap(int i) { tap(i); }
int pairs_twin(int i) /* the other card with the same face (the sims' cheat) */
{
    for (int k = 0; k < pg.n; k++)
        if (k != i && pg.face_of[k] == pg.face_of[i]) return k;
    return -1;
}
