/* «Жидкость»: a round LED matrix with a very runny liquid in it, poured by the accelerometer. Each cell is a round
   dot: lit where there is liquid, a faint dot where there is none. A tap opens the picker: 16 colours (some of them
   gradients, the liquid shaded from its surface to the bottom) and three sizes of dots. The choice is kept
   (shell_save "fluid").

   The liquid is particles: a drop is a ball one cell across with a velocity; gravity is the accelerometer's, the
   balls push each other apart (a cell hash, a soft inelastic contact) and bounce softly off the round wall, with
   little friction, so it sloshes and runs. Each frame every drop lights the dot it is over, or the nearest free one
   if two meet. Drawn into an RGB565 canvas in the display's byte order, only the dots that changed. */
#include "fluid.h"
#include "shell.h"
#include "theme.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SCR 466
#define FILL 0.42f   /* of the round's cells */
#define STEPS 3      /* physics steps a frame */
#define H 1.9f       /* how far a drop feels its neighbours, in cells */
#define RHO0 1.25f   /* the density it keeps: drops about a cell apart (a hex packing at 1 cell gives 1.39) */
#define KP 0.35f     /* pressure (a displacement per step) */
#define KN 0.6f      /* near pressure: drops never pile on one place */
#define GRAV 2.2f    /* cells/s^2 at 1 g per cell of the grid width: as quick at every size */
#define FRAME_MS 33
#define SAVE_VERSION 1
#define N_COLORS 16
#define N_SIZES 3

static const int CELL[N_SIZES] = {11, 16, 24}; /* px a dot's cell */
/* the colours: top (the surface) and bottom; the same twice is a plain colour; RAINBOW goes round the hues */
#define RAINBOW 0xFFFFFFFFu
static const uint32_t COLORS[N_COLORS][2] = {
    {0x2E7BFF, 0x2E7BFF}, {0x00D7C8, 0x00D7C8}, {0x2ED573, 0x2ED573}, {0xB8F03A, 0xB8F03A},
    {0xFFD32A, 0xFFD32A}, {0xFF8A1F, 0xFF8A1F}, {0xFF4757, 0xFF4757}, {0xFF6BCB, 0xFF6BCB},
    {0x9D5CFF, 0x9D5CFF}, {0xEEF0FF, 0xEEF0FF}, {0xFFC94A, 0xFF3B6B}, {0x7FF0FF, 0x1446D6},
    {0x3CFFB0, 0x8A3DFF}, {0xFFE45C, 0xE8170F}, {0xFFB3D9, 0x7A5CFF}, {RAINBOW, RAINBOW},
};
#define BG 0x000000  /* between the dots: the AMOLED off, as on an LED matrix */
#define OFF 0x181C28 /* an empty dot, faint (channels on the RGB565 steps: dark greys must not tint green) */

typedef struct {
    uint8_t version, color, size, pad;
} fluid_save_t;

static const int DIRS[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}}; /* by angle, y down */

static struct {
    lv_obj_t *scr, *canvas, *picker;
    lv_draw_buf_t *buf, *swatch[N_COLORS];
    lv_timer_t *tick;
    bool swapped;
    fluid_save_t sv;
    int n, cell, inside;     /* grid n x n, px a cell, cells in the round */
    uint8_t *wall, *full, *tone; /* full: the drop's tone (odd) lit there, 0 none; tone: per drop */
    uint16_t *shown;         /* the colour each dot was drawn with */
    uint8_t *mask;           /* a dot's coverage, cell x cell */
    int np;                  /* drops */
    float *px, *py, *vx, *vy, *ox, *oy; /* in cells; ox, oy: where a drop was before the step */
    int16_t *head, *next;    /* the hash: first drop in each cell, the next in the same cell */
    float gx, gy, sx, sy;    /* gravity on the screen (g), and its smoothed direction for the shading */
    uint32_t rng;
    bool force;              /* redraw every dot */
} fl = {.rng = 0x9E3779B9u};

static uint32_t rnd(void) { fl.rng ^= fl.rng << 13, fl.rng ^= fl.rng >> 17, fl.rng ^= fl.rng << 5; return fl.rng; }
static float frnd(void) { return (rnd() & 0xFFFFFF) / 16777216.0f; }

/* ---------- colour ---------- */
static uint32_t mix(uint32_t a, uint32_t b, int t) /* t 0..256 */
{
    int r = ((a >> 16 & 255) * (256 - t) + (b >> 16 & 255) * t) >> 8, g = ((a >> 8 & 255) * (256 - t) + (b >> 8 & 255) * t) >> 8,
        bl = ((a & 255) * (256 - t) + (b & 255) * t) >> 8;
    return (uint32_t)(r << 16 | g << 8 | bl);
}
static uint32_t hue(float h) /* 0..1 round the wheel, full and bright */
{
    float r = fabsf(h * 6 - 3) - 1, g = 2 - fabsf(h * 6 - 2), b = 2 - fabsf(h * 6 - 4);
    r = fminf(1, fmaxf(0, r)), g = fminf(1, fmaxf(0, g)), b = fminf(1, fmaxf(0, b));
    return (uint32_t)((int)(r * 255) << 16 | (int)(g * 255) << 8 | (int)(b * 255));
}
static uint16_t px565(uint32_t c)
{
    uint16_t v = (uint16_t)((c >> 8 & 0xF800) | (c >> 5 & 0x07E0) | (c >> 3 & 0x001F));
    return fl.swapped ? (uint16_t)(v << 8 | v >> 8) : v;
}

/* the colour of a drop: along the gravity from the surface (0) to the bottom (256), its own small tone, lighter on
   the surface */
static uint32_t drop_color(int x, int y, bool surface)
{
    const uint32_t *c = COLORS[fl.sv.color];
    float len = hypotf(fl.sx, fl.sy), ux = len > 0.01f ? fl.sx / len : 0, uy = len > 0.01f ? fl.sy / len : 1;
    float half = fl.n / 2.0f, d = ((x + .5f - half) * ux + (y + .5f - half) * uy) / half; /* -1 top .. 1 bottom */
    int t = (int)fminf(256, fmaxf(0, (d + 0.75f) / 1.6f * 256));
    uint32_t col = c[0] == RAINBOW ? hue(t / 256.0f * 0.85f) : mix(c[0], c[1], t);
    int tone = fl.full[y * fl.n + x];                     /* each drop a little lighter or darker */
    col = tone < 128 ? mix(col, 0, (128 - tone) / 5) : mix(col, 0xFFFFFF, (tone - 128) / 6);
    if (surface) col = mix(col, 0xFFFFFF, 70);
    return col;
}

/* ---------- the grid ---------- */
static void grid_free(void)
{
    free(fl.wall), free(fl.full), free(fl.tone), free(fl.shown), free(fl.mask);
    free(fl.px), free(fl.py), free(fl.vx), free(fl.vy), free(fl.ox), free(fl.oy), free(fl.head), free(fl.next);
    fl.wall = fl.full = fl.tone = fl.mask = NULL, fl.shown = NULL;
    fl.px = fl.py = fl.vx = fl.vy = fl.ox = fl.oy = NULL, fl.head = fl.next = NULL, fl.np = 0;
}

static float wall_r; /* the wall's radius, in cells, from the middle */

static bool grid_make(void)
{
    grid_free();
    fl.cell = CELL[fl.sv.size];
    int n = fl.n = (SCR + fl.cell - 1) / fl.cell, nn = n * n;
    fl.wall = malloc(nn), fl.full = calloc(nn, 1);
    fl.shown = malloc(nn * 2), fl.mask = malloc(fl.cell * fl.cell), fl.head = malloc(nn * 2);
    if (!fl.wall || !fl.full || !fl.shown || !fl.mask || !fl.head) return false;
    float c = SCR / 2.0f, r = SCR / 2.0f - fl.cell * 0.55f, off = (n * fl.cell - SCR) / 2.0f;
    fl.inside = 0;
    for (int i = 0; i < nn; i++) {
        float x = (i % n + .5f) * fl.cell - off, y = (i / n + .5f) * fl.cell - off;
        fl.wall[i] = hypotf(x - c, y - c) > r;
        fl.inside += !fl.wall[i];
        fl.shown[i] = 0x1234;
    }
    wall_r = r / fl.cell + 0.05f;
    int want = (int)(fl.inside * FILL);
    fl.px = malloc(want * 4), fl.py = malloc(want * 4), fl.vx = calloc(want, 4), fl.vy = calloc(want, 4), fl.ox = malloc(want * 4), fl.oy = malloc(want * 4);
    fl.next = malloc(want * 2), fl.tone = malloc(want), fl.np = 0;
    if (!fl.px || !fl.py || !fl.vx || !fl.vy || !fl.ox || !fl.oy || !fl.next || !fl.tone) return false;
    for (int i = nn - 1; i >= 0 && fl.np < want; i--) /* poured in from the bottom */
        if (!fl.wall[i]) fl.px[fl.np] = i % n + .5f, fl.py[fl.np] = i / n + .5f, fl.tone[fl.np] = (uint8_t)(rnd() | 1), fl.np++;
    float rad = fl.cell * 0.36f, mid = fl.cell / 2.0f; /* a round dot with a gap round it, antialiased */
    for (int y = 0; y < fl.cell; y++)
        for (int x = 0; x < fl.cell; x++) {
            float d = hypotf(x + .5f - mid, y + .5f - mid);
            fl.mask[y * fl.cell + x] = (uint8_t)(fminf(1, fmaxf(0, rad - d + 0.5f)) * 255);
        }
    fl.force = true;
    return true;
}

/* ---------- the liquid ---------- */
static inline bool open_at(int x, int y) /* a free dot (after the drops took theirs) */
{
    if (x < 0 || y < 0 || x >= fl.n || y >= fl.n) return false;
    int i = y * fl.n + x;
    return !fl.wall[i] && !fl.full[i];
}

static void hash(void)
{
    int n = fl.n;
    for (int i = 0; i < n * n; i++) fl.head[i] = -1;
    for (int p = 0; p < fl.np; p++) {
        int cx = (int)fl.px[p], cy = (int)fl.py[p];
        cx = cx < 0 ? 0 : cx >= n ? n - 1 : cx, cy = cy < 0 ? 0 : cy >= n ? n - 1 : cy;
        fl.next[p] = fl.head[cy * n + cx], fl.head[cy * n + cx] = (int16_t)p;
    }
}

/* one step of "double density relaxation" (Clavet, Beaudoin, Poulin 2005): predict the drops' places, push each pair
   of neighbours closer than H apart by the pressure of both their neighbourhoods (and a near pressure that keeps them
   from piling), keep them inside the round, and take the velocity from how far each moved. A liquid: it levels out,
   sloshes and runs, where hard balls lock into a slope like sand. */
static void physics(float dt)
{
    int n = fl.n;
    float g = GRAV * n, mid = n / 2.0f, lim = wall_r - 0.5f;
    for (int p = 0; p < fl.np; p++) {
        fl.vx[p] = (fl.vx[p] + fl.gx * g * dt) * 0.999f, fl.vy[p] = (fl.vy[p] + fl.gy * g * dt) * 0.999f;
        fl.ox[p] = fl.px[p], fl.oy[p] = fl.py[p];
        fl.px[p] += fl.vx[p] * dt, fl.py[p] += fl.vy[p] * dt;
    }
    hash();
    for (int p = 0; p < fl.np; p++) {
        int cx = (int)fl.px[p], cy = (int)fl.py[p], m = 0;
        int16_t nb[48];
        float q1[48], rho = 0, near = 0;
        for (int yy = cy - 2; yy <= cy + 2; yy++) /* neighbours within H */
            for (int xx = cx - 2; xx <= cx + 2; xx++) {
                if (xx < 0 || yy < 0 || xx >= n || yy >= n) continue;
                for (int q = fl.head[yy * n + xx]; q >= 0 && m < 48; q = fl.next[q]) {
                    if (q == p) continue;
                    float dx = fl.px[q] - fl.px[p], dy = fl.py[q] - fl.py[p], d2 = dx * dx + dy * dy;
                    if (d2 >= H * H) continue;
                    float u = 1 - sqrtf(d2) / H;
                    rho += u * u, near += u * u * u;
                    nb[m] = (int16_t)q, q1[m] = u, m++;
                }
            }
        float pr = KP * (rho - RHO0), pn = KN * near, ddx = 0, ddy = 0;
        for (int k = 0; k < m; k++) {
            int q = nb[k];
            float dx = fl.px[q] - fl.px[p], dy = fl.py[q] - fl.py[p], d = sqrtf(dx * dx + dy * dy);
            if (d < 1e-4f) { dx = frnd() - .5f, dy = frnd() - .5f, d = sqrtf(dx * dx + dy * dy) + 1e-4f; }
            float u = q1[k], D = (pr * u + pn * u * u) * 0.5f;
            float mx = dx / d * D, my = dy / d * D;
            fl.px[q] += mx, fl.py[q] += my, ddx -= mx, ddy -= my;
        }
        fl.px[p] += ddx, fl.py[p] += ddy;
    }
    for (int p = 0; p < fl.np; p++) { /* the round wall, then the velocity from the move */
        float dx = fl.px[p] - mid, dy = fl.py[p] - mid, d2 = dx * dx + dy * dy;
        if (d2 > lim * lim) {
            float d = sqrtf(d2);
            fl.px[p] = mid + dx / d * lim, fl.py[p] = mid + dy / d * lim;
        }
        fl.vx[p] = (fl.px[p] - fl.ox[p]) / dt, fl.vy[p] = (fl.py[p] - fl.oy[p]) / dt;
    }
}

/* each drop lights its dot, or the nearest free one (the bottom ones first: a squeezed pool spreads upward) */
static int8_t spiral[200][2];
static int n_spiral;
static void spiral_make(void)
{
    if (n_spiral) return;
    for (int r2 = 0; r2 <= 36 && n_spiral < 200; r2++) /* by distance, out to 6 cells */
        for (int y = -6; y <= 6; y++)
            for (int x = -6; x <= 6; x++)
                if (x * x + y * y == r2 && n_spiral < 200) spiral[n_spiral][0] = (int8_t)x, spiral[n_spiral][1] = (int8_t)y, n_spiral++;
}

static void place(void)
{
    int n = fl.n;
    spiral_make();
    memset(fl.full, 0, n * n);
    float len = hypotf(fl.gx, fl.gy), ux = len > 0.05f ? fl.gx / len : 0, uy = len > 0.05f ? fl.gy / len : 1;
    for (int pass = 0; pass < 2; pass++) /* first the lower half of the pool (along gravity), then the rest */
        for (int p = 0; p < fl.np; p++) {
            float dep = (fl.px[p] - n / 2.0f) * ux + (fl.py[p] - n / 2.0f) * uy;
            if ((pass == 0) != (dep > 0)) continue;
            int cx = (int)floorf(fl.px[p]), cy = (int)floorf(fl.py[p]);
            for (int r = 0; r < n_spiral; r++)
                if (open_at(cx + spiral[r][0], cy + spiral[r][1])) {
                    fl.full[(cy + spiral[r][1]) * n + cx + spiral[r][0]] = fl.tone[p];
                    break;
                }
        }
}

/* ---------- drawing ---------- */
static void paint_dot(uint16_t *px, int stride, int gx, int gy, uint32_t col)
{
    int off = (fl.n * fl.cell - SCR) / 2, x0 = gx * fl.cell - off, y0 = gy * fl.cell - off;
    uint16_t full = px565(col), bg = px565(BG);
    for (int y = 0; y < fl.cell; y++) {
        int sy = y0 + y;
        if (sy < 0 || sy >= SCR) continue;
        uint16_t *row = (uint16_t *)((uint8_t *)px + sy * stride);
        const uint8_t *m = &fl.mask[y * fl.cell];
        for (int x = 0; x < fl.cell; x++) {
            int sx = x0 + x;
            if (sx < 0 || sx >= SCR) continue;
            row[sx] = m[x] == 255 ? full : m[x] == 0 ? bg : px565(mix(BG, col, m[x] + 1)); /* only the rim is blended */
        }
    }
}

static void draw(void)
{
    uint16_t *px = (uint16_t *)fl.buf->data;
    int stride = fl.buf->header.stride, n = fl.n;
    int x0 = n, y0 = n, x1 = -1, y1 = -1;
    if (fl.force) {
        lv_draw_buf_clear(fl.buf, NULL);
        uint16_t bg = px565(BG);
        for (int y = 0; y < SCR; y++) {
            uint16_t *row = (uint16_t *)((uint8_t *)px + y * stride);
            for (int x = 0; x < SCR; x++) row[x] = bg;
        }
    }
    float len = hypotf(fl.sx, fl.sy), ux = len > 0.01f ? fl.sx / len : 0, uy = len > 0.01f ? fl.sy / len : 1;
    int up = 6; /* the direction against gravity, for the surface */
    float best = 2;
    for (int k = 0; k < 8; k++) {
        float l = hypotf(DIRS[k][0], DIRS[k][1]), dot = (DIRS[k][0] * ux + DIRS[k][1] * uy) / l;
        if (dot < best) best = dot, up = k;
    }
    for (int i = 0; i < n * n; i++) {
        if (fl.wall[i]) continue;
        int x = i % n, y = i / n;
        uint32_t col = OFF;
        if (fl.full[i]) col = drop_color(x, y, open_at(x + DIRS[up][0], y + DIRS[up][1]));
        uint16_t c = px565(col);
        if (c == fl.shown[i] && !fl.force) continue;
        fl.shown[i] = c;
        paint_dot(px, stride, x, y, col);
        x0 = x < x0 ? x : x0, y0 = y < y0 ? y : y0, x1 = x > x1 ? x : x1, y1 = y > y1 ? y : y1;
    }
    if (fl.force) lv_obj_invalidate(fl.canvas);
    else if (x1 >= 0) {
        int off = (n * fl.cell - SCR) / 2;
        lv_area_t a = {x0 * fl.cell - off, y0 * fl.cell - off, (x1 + 1) * fl.cell - off - 1, (y1 + 1) * fl.cell - off - 1};
        lv_obj_invalidate_area(fl.canvas, &a);
    }
    fl.force = false;
}

static void tick(lv_timer_t *t)
{
    (void)t;
    if (fl.picker || !fl.full) return;
    float k = 0.15f; /* the shading turns slowly with the tilt */
    if (hypotf(fl.gx, fl.gy) > 0.15f) fl.sx += (fl.gx - fl.sx) * k, fl.sy += (fl.gy - fl.sy) * k;
    for (int s = 0; s < STEPS; s++) physics(FRAME_MS / 1000.0f / STEPS);
    place();
    draw();
}

/* ---------- the picker ---------- */
static void picker_close(void)
{
    if (fl.picker) lv_obj_delete(fl.picker), fl.picker = NULL;
    fl.force = true;
}

static void save(void) { shell_save("fluid", &fl.sv, sizeof fl.sv); }

static void color_cb(lv_event_t *e)
{
    fl.sv.color = (uint8_t)(intptr_t)lv_obj_get_user_data(lv_event_get_current_target(e));
    save();
    picker_close();
}
static void size_cb(lv_event_t *e)
{
    int s = (int)(intptr_t)lv_obj_get_user_data(lv_event_get_current_target(e));
    if (s != fl.sv.size) fl.sv.size = (uint8_t)s, save(), grid_make(), place();
    picker_close();
}
static void outside_cb(lv_event_t *e)
{
    if (lv_event_get_target(e) == lv_event_get_current_target(e)) picker_close(); /* not on a button */
}

static lv_draw_buf_t *swatch(int i, int d) /* a colour's round sample: its gradient from top to bottom */
{
    if (fl.swatch[i]) return fl.swatch[i];
    lv_draw_buf_t *b = fl.swatch[i] = lv_draw_buf_create(d, d, LV_COLOR_FORMAT_ARGB8888, d * 4);
    if (!b) return NULL;
    const uint32_t *c = COLORS[i];
    for (int y = 0; y < d; y++)
        for (int x = 0; x < d; x++) {
            float r = hypotf(x + .5f - d / 2.0f, y + .5f - d / 2.0f), a = fminf(1, fmaxf(0, d / 2.0f - r));
            int t = y * 256 / d;
            uint32_t col = c[0] == RAINBOW ? hue((float)y / d * 0.85f) : mix(c[0], c[1], t);
            if (r < d * 0.3f && y < d / 2) col = mix(col, 0xFFFFFF, (int)(40 * (1 - r / (d * 0.3f)))); /* a gloss */
            ((uint32_t *)b->data)[y * d + x] = (uint32_t)(a * 255) << 24 | col;
        }
    return b;
}

static void picker_open(void)
{
    if (fl.picker) return;
    lv_obj_t *p = fl.picker = lv_obj_create(fl.scr);
    lv_obj_remove_style_all(p);
    lv_obj_set_size(p, SCR, SCR);
    lv_obj_set_style_bg_color(p, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(p, LV_RADIUS_CIRCLE, 0);
    lv_obj_add_flag(p, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(p, outside_cb, LV_EVENT_CLICKED, NULL);
    th_text_at(p, th->small, 0xB0B4C8, th_label("Цвет"), -1, 40);
    const int D = 54, G = 12, span = 4 * D + 3 * G, top = 74;
    for (int i = 0; i < N_COLORS; i++) {
        int x = (SCR - span) / 2 + (i % 4) * (D + G), y = top + (i / 4) * (D + G);
        lv_obj_t *ring = lv_obj_create(p); /* the chosen one ringed */
        lv_obj_remove_style_all(ring);
        lv_obj_set_pos(ring, x - 5, y - 5);
        lv_obj_set_size(ring, D + 10, D + 10);
        lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_color(ring, lv_color_white(), 0);
        lv_obj_set_style_border_width(ring, i == fl.sv.color ? 3 : 0, 0);
        lv_obj_add_flag(ring, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_user_data(ring, (void *)(intptr_t)i);
        lv_obj_add_event_cb(ring, color_cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *img = lv_image_create(ring);
        lv_image_set_src(img, swatch(i, D));
        lv_obj_center(img);
        lv_obj_remove_flag(img, LV_OBJ_FLAG_CLICKABLE);
    }
    th_text_at(p, th->small, 0xB0B4C8, th_label("Размер"), -1, top + span + 14);
    const int BW = 88, BH = 52, BG_ = 12, bspan = 3 * BW + 2 * BG_, by = top + span + 44;
    for (int s = 0; s < N_SIZES; s++) {
        lv_obj_t *b = lv_obj_create(p);
        lv_obj_remove_style_all(b);
        lv_obj_set_pos(b, (SCR - bspan) / 2 + s * (BW + BG_), by);
        lv_obj_set_size(b, BW, BH);
        lv_obj_set_style_radius(b, BH / 2, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(s == fl.sv.size ? 0x3A3F5C : 0x1C2033), 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(b, lv_color_white(), 0);
        lv_obj_set_style_border_width(b, s == fl.sv.size ? 2 : 0, 0);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_user_data(b, (void *)(intptr_t)s);
        lv_obj_add_event_cb(b, size_cb, LV_EVENT_CLICKED, NULL);
        int dot = 6 + s * 5, cnt = 3 - s / 2, gap = 4; /* little dots of that size */
        int w = cnt * dot + (cnt - 1) * gap;
        for (int j = 0; j < cnt; j++) {
            lv_obj_t *d = lv_obj_create(b);
            lv_obj_remove_style_all(d);
            lv_obj_set_size(d, dot, dot);
            lv_obj_set_pos(d, (BW - w) / 2 + j * (dot + gap), (BH - dot) / 2);
            lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(d, lv_color_hex(COLORS[fl.sv.color][0] == RAINBOW ? 0x6FD3FF : COLORS[fl.sv.color][0]), 0);
            lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
            lv_obj_remove_flag(d, LV_OBJ_FLAG_CLICKABLE);
        }
    }
}

static void tap_cb(lv_event_t *e) { (void)e; picker_open(); }

/* ---------- the app ---------- */
void fluid_open(lv_obj_t *scr)
{
    fl.scr = scr;
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    size_t sz = sizeof fl.sv;
    if (!shell_load("fluid", &fl.sv, &sz) || sz != sizeof fl.sv || fl.sv.version != SAVE_VERSION || fl.sv.color >= N_COLORS ||
        fl.sv.size >= N_SIZES)
        fl.sv = (fluid_save_t){.version = SAVE_VERSION, .color = 0, .size = 1};
    fl.swapped = lv_display_get_color_format(NULL) == LV_COLOR_FORMAT_RGB565_SWAPPED;
    fl.buf = lv_draw_buf_create(SCR, SCR, fl.swapped ? LV_COLOR_FORMAT_RGB565_SWAPPED : LV_COLOR_FORMAT_RGB565, 0);
    fl.rng = lv_tick_get() * 2654435761u | 1;
    fl.gx = 0, fl.gy = 1, fl.sx = 0, fl.sy = 1, fl.picker = NULL;
    if (!fl.buf || !grid_make()) { /* no room: say so rather than crash */
        grid_free();
        th_text_at(scr, th->small, 0xFFFFFF, th_label("Мало памяти"), -1, SCR / 2 - 10);
        return;
    }
    fl.canvas = lv_canvas_create(scr);
    lv_canvas_set_draw_buf(fl.canvas, fl.buf);
    lv_obj_set_pos(fl.canvas, 0, 0);
    lv_obj_add_flag(fl.canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(fl.canvas, tap_cb, LV_EVENT_CLICKED, NULL);
    place();
    draw();
    fl.tick = lv_timer_create(tick, FRAME_MS, NULL);
}

void fluid_close(void)
{
    if (fl.tick) lv_timer_delete(fl.tick), fl.tick = NULL;
    fl.picker = NULL, fl.canvas = NULL; /* the screen takes them */
    grid_free();
    if (fl.buf) lv_draw_buf_destroy(fl.buf), fl.buf = NULL; /* PSRAM back for «Привет» */
    for (int i = 0; i < N_COLORS; i++)
        if (fl.swatch[i]) lv_draw_buf_destroy(fl.swatch[i]), fl.swatch[i] = NULL;
}

void fluid_imu(float ax, float ay, float az, float dt)
{
    (void)az, (void)dt;
    fl.gx = -ax, fl.gy = ay; /* downhill on the screen (as the ball game reads it) */
}

bool fluid_button(int id) /* a side button closes the picker first */
{
    (void)id;
    if (!fl.picker) return false;
    picker_close();
    return true;
}

int fluid_drops_low(void) /* for the checks: how many drops sit in the lower half of the round */
{
    int c = 0;
    if (!fl.full) return -1;
    for (int i = 0; i < fl.n * fl.n; i++) c += fl.full[i] && i / fl.n >= fl.n / 2;
    return c;
}
int fluid_drops_left(void)
{
    int c = 0;
    if (!fl.full) return -1;
    for (int i = 0; i < fl.n * fl.n; i++) c += fl.full[i] && i % fl.n < fl.n / 2;
    return c;
}
int fluid_drops(void)
{
    int c = 0;
    if (!fl.full) return -1;
    for (int i = 0; i < fl.n * fl.n; i++) c += fl.full[i] != 0;
    return c;
}
bool fluid_picker(void) { return fl.picker != NULL; }
