/* «Реакция»: a red circle, then - at a moment nobody knows - green: tap as fast as you can. Five rounds, the average
   and the best in milliseconds, records kept (shell_save "react"). A tap before green (or quicker than a person can,
   under 90 ms: that was a guess) is «Рано!» and the round starts over. A menu: play, start over (asked twice). */
#include "reaction.h"
#include "pip.h"
#include "shell.h"
#include "theme.h"
#include <stdio.h>
#include <string.h>

#define SCR 466
#define ROUNDS 5
#define WAIT_MIN 1500   /* ms of red before green, at least */
#define WAIT_MAX 4000
#define GUESS_MS 90     /* quicker than this is not a reaction */
#define SHOW_MS 1100    /* a round's time stays this long */
#define EARLY_MS 1300
#define CIRCLE 340
#define SAVE_VERSION 1

typedef struct {
    uint8_t version, pad;
    uint16_t best, best_avg; /* ms, 0: never */
} react_save_t;

static react_save_t sv;
static bool loaded;

enum { SCR_MENU, SCR_CONFIRM, SCR_PLAY, SCR_RESULT };
static struct {
    lv_obj_t *scr, *box, *circle, *big, *hint, *round;
    lv_timer_t *tick;
    int screen, state, n, ms[ROUNDS];
    uint32_t until, go_at, rng;
    bool new_best, new_avg;
} rg = {.rng = 0x2545F491u};

static uint32_t rnd(void) { rg.rng ^= rg.rng << 13, rg.rng ^= rg.rng >> 17, rg.rng ^= rg.rng << 5; return rg.rng; }

static void load(void)
{
    if (loaded) return;
    loaded = true;
    size_t n = sizeof sv;
    if (!shell_load("react", &sv, &n) || n != sizeof sv || sv.version != SAVE_VERSION) memset(&sv, 0, sizeof sv);
    sv.version = SAVE_VERSION;
}
static void save(void) { shell_save("react", &sv, sizeof sv); }

static void show(int screen);

/* ---------- playing ---------- */
static void paint(uint32_t color, const char *big, const char *hint)
{
    lv_obj_set_style_bg_color(rg.circle, lv_color_hex(color), 0);
    lv_label_set_text(rg.big, big);
    lv_label_set_text(rg.hint, hint);
    lv_label_set_text_fmt(rg.round, "%s %d %s %d", th_label("Раунд"), rg.n + 1 > ROUNDS ? ROUNDS : rg.n + 1, th_label("из"), ROUNDS);
}

static void wait_start(void)
{
    rg.state = REACT_WAIT;
    rg.until = lv_tick_get() + WAIT_MIN + rnd() % (WAIT_MAX - WAIT_MIN);
    paint(0xC0392B, th_label("Жди…"), th_label("Жми, когда\nстанет зелёным"));
}

static void finish(void)
{
    int sum = 0, best = 99999;
    for (int i = 0; i < ROUNDS; i++) sum += rg.ms[i], best = rg.ms[i] < best ? rg.ms[i] : best;
    int avg = (sum + ROUNDS / 2) / ROUNDS;
    rg.new_best = !sv.best || best < sv.best;
    rg.new_avg = !sv.best_avg || avg < sv.best_avg;
    bool had = sv.best_avg != 0;
    if (rg.new_best) sv.best = (uint16_t)best;
    if (rg.new_avg) sv.best_avg = (uint16_t)avg;
    if (rg.new_best || rg.new_avg) save();
    if (had && (rg.new_avg || rg.new_best)) pip_game(PIP_GAME_RECORD); /* he is impressed */
    show(SCR_RESULT);
}

static void press(void)
{
    if (rg.screen != SCR_PLAY) return;
    uint32_t now = lv_tick_get();
    if (rg.state == REACT_WAIT || (rg.state == REACT_GO && now - rg.go_at < GUESS_MS)) { /* too soon */
        rg.state = REACT_EARLY, rg.until = now + EARLY_MS;
        paint(0xF39C12, th_label("Рано!"), th_label("Подожди зелёного"));
        return;
    }
    if (rg.state != REACT_GO) return;
    int ms = (int)(now - rg.go_at);
    rg.ms[rg.n++] = ms;
    rg.state = REACT_SHOWN, rg.until = now + SHOW_MS;
    char t[16];
    snprintf(t, sizeof t, "%d %s", ms, th_label("мс"));
    paint(0x2C3E50, t, ms < 250 ? th_label("Молния!") : ms < 330 ? th_label("Отлично!") : ms < 420 ? th_label("Хорошо") : th_label("Можно быстрее"));
    if (rg.n >= ROUNDS) lv_label_set_text_fmt(rg.round, "%s", th_label("Готово!"));
}
static void press_cb(lv_event_t *e) { (void)e; press(); }

static void tick(lv_timer_t *t)
{
    (void)t;
    if (rg.screen != SCR_PLAY) return;
    uint32_t now = lv_tick_get();
    if ((int32_t)(now - rg.until) < 0) return;
    if (rg.state == REACT_WAIT) {
        rg.state = REACT_GO, rg.go_at = now;
        paint(0x2FBF5A, th_label("Жми!"), "");
    } else if (rg.state == REACT_EARLY) wait_start();
    else if (rg.state == REACT_SHOWN) {
        if (rg.n >= ROUNDS) finish();
        else wait_start();
    }
}

static void build_play(void)
{
    lv_obj_t *b = rg.box;
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE); /* anywhere on the screen counts */
    lv_obj_add_event_cb(b, press_cb, LV_EVENT_PRESSED, NULL);
    rg.circle = th_box(b, (SCR - CIRCLE) / 2, (SCR - CIRCLE) / 2 + 16, CIRCLE, CIRCLE, LV_RADIUS_CIRCLE, 0xC0392B);
    lv_obj_remove_flag(rg.circle, LV_OBJ_FLAG_CLICKABLE);
    rg.round = th_text_at(b, th->small, th->dim, "", -1, 26);
    rg.big = th_text(rg.circle, th->body, 0xFFFFFF, "");
    lv_obj_set_style_transform_scale(rg.big, 400, 0);
    lv_obj_set_style_transform_pivot_x(rg.big, LV_PCT(50), 0);
    lv_obj_set_style_transform_pivot_y(rg.big, LV_PCT(50), 0);
    lv_obj_align(rg.big, LV_ALIGN_CENTER, 0, -18);
    rg.hint = th_text(rg.circle, th->small, 0xFFFFFF, "");
    lv_obj_set_style_text_align(rg.hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(rg.hint, LV_ALIGN_CENTER, 0, 62);
    rg.n = 0;
    wait_start();
}

/* ---------- the menu, the confirmation, the result ---------- */
static void play_cb(lv_event_t *e) { (void)e; show(SCR_PLAY); }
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

static void ms_line(lv_obj_t *b, const char *what, int ms, int y, uint32_t color)
{
    char line[48];
    if (ms) snprintf(line, sizeof line, "%s: %d %s", th_label(what), ms, th_label("мс"));
    else snprintf(line, sizeof line, "%s: -", th_label(what));
    th_text_at(b, th->small, color, line, -1, y);
}

static void build_menu(void)
{
    lv_obj_t *b = rg.box;
    th_text_at(b, th->body, th->text, th_label("Реакция"), -1, 60);
    th_text_at(b, th->small, th->dim, th_label("Круг станет зелёным -\nжми как можно быстрее!"), -1, 108);
    ms_line(b, "Лучшее", sv.best, 172, th->text);
    ms_line(b, "Среднее за 5", sv.best_avg, 202, th->text);
    th_button_at(b, SCR / 2 - 120, 252, 240, th_label("Играть"), true, play_cb);
    th_button_at(b, SCR / 2 - 100, 312, 200, th_label("Обнулить"), false, reset_cb);
}

static void build_confirm(void)
{
    lv_obj_t *b = rg.box;
    th_text_at(b, th->body, th->text, th_label("Обнулить рекорды?"), -1, 140);
    th_button_at(b, SCR / 2 - 150, 230, 140, th_label("Да"), false, yes_cb);
    th_button_at(b, SCR / 2 + 10, 230, 140, th_label("Нет"), true, menu_cb);
}

static void build_result(void)
{
    lv_obj_t *b = rg.box;
    int sum = 0, best = 99999;
    for (int i = 0; i < ROUNDS; i++) sum += rg.ms[i], best = rg.ms[i] < best ? rg.ms[i] : best;
    int avg = (sum + ROUNDS / 2) / ROUNDS;
    th_text_at(b, th->body, th->text, th_label(rg.new_avg ? "Новый рекорд!" : "Готово!"), -1, 74);
    char line[48];
    snprintf(line, sizeof line, "%s: %d %s", th_label("Среднее"), avg, th_label("мс"));
    th_text_at(b, th->body, th->accent, line, -1, 122);
    char all[64] = "";
    for (int i = 0; i < ROUNDS; i++) snprintf(all + strlen(all), sizeof all - strlen(all), i ? " · %d" : "%d", rg.ms[i]);
    th_text_at(b, th->small, th->dim, all, -1, 166);
    snprintf(line, sizeof line, "%s: %d %s%s", th_label("Лучшее"), best, th_label("мс"), rg.new_best ? "!" : "");
    th_text_at(b, th->small, th->text, line, -1, 196);
    ms_line(b, "Рекорд", sv.best_avg, 226, th->dim);
    th_button_at(b, SCR / 2 - 150, 280, 140, th_label("Ещё"), true, play_cb);
    th_button_at(b, SCR / 2 + 10, 280, 140, th_label("Меню"), false, menu_cb);
}

static void show(int screen)
{
    rg.screen = screen;
    lv_obj_clean(rg.box);
    lv_obj_remove_flag(rg.box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_event_cb(rg.box, press_cb);
    switch (screen) {
    case SCR_MENU: build_menu(); break;
    case SCR_CONFIRM: build_confirm(); break;
    case SCR_PLAY: build_play(); break;
    default: build_result(); break;
    }
}

void reaction_open(lv_obj_t *scr)
{
    load();
    th_screen(scr);
    rg.scr = scr;
    rg.rng = lv_tick_get() * 2654435761u | 1;
    rg.box = lv_obj_create(scr);
    lv_obj_remove_style_all(rg.box);
    lv_obj_set_size(rg.box, SCR, SCR);
    lv_obj_remove_flag(rg.box, LV_OBJ_FLAG_SCROLLABLE);
    rg.tick = lv_timer_create(tick, 10, NULL);
    show(SCR_MENU);
}

void reaction_close(void)
{
    if (rg.tick) lv_timer_delete(rg.tick), rg.tick = NULL;
    rg.box = NULL, rg.screen = SCR_MENU;
}

bool reaction_button(int id) /* a side button: from a game or the question back to the menu (the shell's back otherwise) */
{
    (void)id;
    if (rg.screen == SCR_MENU) return false;
    show(SCR_MENU);
    return true;
}

int reaction_screen(void) { return rg.screen; }
int reaction_state(void) { return rg.screen == SCR_PLAY ? rg.state : -1; }
int reaction_round(void) { return rg.n; }
int reaction_best(void) { load(); return sv.best_avg; }
void reaction_press(void) { press(); }
