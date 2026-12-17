#include "doodle.h"
#include <math.h>
#include <stdbool.h>
#include <string.h>

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static float circle(float x, float y, float cx, float cy, float r) { return hypotf(x - cx, y - cy) - r; }
static float ellipse(float x, float y, float rx, float ry) /* approximate SDF, fine for small sprites */
{
    float k = sqrtf(x * x / (rx * rx) + y * y / (ry * ry));
    return (k - 1) * fminf(rx, ry);
}
/* smooth union: puffs of a cloud melt into one shape */
static float smin(float a, float b, float k)
{
    float h = clamp01(0.5f + 0.5f * (b - a) / k);
    return b + (a - b) * h - k * h * (1 - h);
}

/* lay color c with coverage a over the pixel (straight, non-premultiplied ARGB) */
static void over(uint32_t *p, uint32_t c, float a)
{
    if (a <= 0) return;
    float da = (*p >> 24) / 255.0f, oa = a + da * (1 - a);
    uint32_t o = (uint32_t)(oa * 255 + 0.5f) << 24;
    for (int sh = 0; sh < 24; sh += 8) {
        float s = (c >> sh) & 255, d = (*p >> sh) & 255;
        o |= (uint32_t)((s * a + d * da * (1 - a)) / oa + 0.5f) << sh;
    }
    *p = o;
}

static float cloud(float x, float y, const float (*puffs)[3], int n)
{
    float d = 1e9f;
    for (int i = 0; i < n; i++) d = smin(d, circle(x, y, puffs[i][0], puffs[i][1], puffs[i][2]), 10);
    return d;
}

void doodle_rain_cloud(uint32_t *px, int w, int h)
{
    static const float puffs[][3] = {{40, 50, 24}, {72, 34, 30}, {108, 38, 28}, {134, 52, 22}, {86, 56, 22}};
    memset(px, 0, (size_t)w * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float fx = x + 0.5f, fy = y + 0.5f, d = cloud(fx, fy, puffs, 5);
            float top = clamp01((44 - fy) / 30) * clamp01(-d / 10); /* a little light on top */
            uint8_t g = (uint8_t)(92 + 36 * top);
            over(&px[y * w + x], 0xFF000000u | g << 16 | (g + 4) << 8 | (g + 12), clamp01(0.5f - d));
        }
}

/* ---------- the cookie: Pip's food ---------- */

static float hash01(int x, int y) /* a fixed speckle pattern, no state */
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (h ^ (h >> 16)) / 4294967296.0f;
}

static uint32_t mix(uint32_t a, uint32_t b, float t) /* RGB */
{
    t = clamp01(t);
    uint32_t o = 0;
    for (int sh = 0; sh < 24; sh += 8) o |= (uint32_t)(((a >> sh) & 255) * (1 - t) + ((b >> sh) & 255) * t + 0.5f) << sh;
    return o;
}

void doodle_cookie(uint32_t *px, int w, int h, const float (*bites)[3], int n_bites)
{
    /* chips in a 100-unit cookie centred on 0 */
    static const float chips[][3] = {{-18, -20, 7}, {16, -24, 6}, {-26, 10, 7.5f}, {4, 2, 7}, {24, 14, 6.5f}, {-6, 28, 6}, {30, -6, 5}};
    float k = fminf(w, h) / 100.0f, cx = w / 2.0f, cy = h / 2.0f, R = 47 * k;
    memset(px, 0, (size_t)w * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float fx = x + 0.5f, fy = y + 0.5f, dx = fx - cx, dy = fy - cy, r = hypotf(dx, dy);
            float lumpy = R + k * (1.3f * sinf(atan2f(dy, dx) * 7) + 0.8f * sinf(atan2f(dy, dx) * 11 + 1)); /* hand-made edge */
            float d = r - lumpy, bite = 1e9f;
            for (int i = 0; i < n_bites; i++) bite = fminf(bite, circle(fx, fy, bites[i][0], bites[i][1], bites[i][2]));
            d = fmaxf(d, -bite); /* bitten away */
            float a = clamp01(0.5f - d);
            if (a <= 0) continue;
            float ux = dx / k, uy = dy / k; /* in cookie units */
            uint32_t c = mix(0xE7B36A, 0xC4843F, r / R);             /* golden middle, browner out */
            c = mix(c, 0x9A5A26, clamp01((r - (lumpy - 6 * k)) / (5 * k))); /* the baked rim */
            float sp = hash01(x / 2, y / 2);
            if (sp > 0.86f) c = mix(c, 0x9A5A26, 0.35f); /* baked speckles */
            else if (sp < 0.06f) c = mix(c, 0xF6D69A, 0.4f);
            for (int i = 0; i < 7; i++) {
                float cd = hypotf(ux - chips[i][0], (uy - chips[i][1]) * 1.15f) - chips[i][2];
                if (cd < 1) {
                    uint32_t chip = hypotf(ux - chips[i][0] + 2, uy - chips[i][1] + 2) < chips[i][2] * 0.35f ? 0x7A4A2C : 0x4A2A17; /* a glint */
                    c = mix(c, chip, clamp01(1 - cd));
                }
            }
            if (bite < 3.5f * k) c = mix(c, 0xF4D08F, clamp01(1 - bite / (3.5f * k)) * 0.9f); /* the crumb inside, where a bite is */
            over(&px[y * w + x], 0xFF000000u | c, a);
        }
}

/* ---------- the rest of the menu: drawn in a 100-unit box centred on 0 (y down), each a signed distance and a colour ---------- */

static float seg(float x, float y, float ax, float ay, float bx, float by, float r) /* capsule */
{
    float px = x - ax, py = y - ay, dx = bx - ax, dy = by - ay, t = clamp01((px * dx + py * dy) / (dx * dx + dy * dy));
    return hypotf(px - dx * t, py - dy * t) - r;
}

/* d: distance outside the food (units), *c its colour there; inner: what a bite shows */
static float strawberry(float u, float v, uint32_t *c, uint32_t *inner)
{
    /* tip up, so a bite takes the tip; the green on the bottom */
    float t = clamp01((v + 42) / 52), cone = fmaxf(fmaxf((fabsf(u) - 34 * powf(t, 0.7f)) * 0.8f, -42 - v), v - 10);
    float d = smin(cone, circle(u, v, 0, 10, 33), 6);
    uint32_t col = mix(0xFF6070, 0xC8102E, clamp01((u + v) / 70 + 0.5f));
    /* seeds on a staggered lattice */
    float row = roundf(v / 10), su = u / 11 - (fabsf(fmodf(row, 2)) > 0.5f ? 0.5f : 0), cu = (roundf(su) + (fabsf(fmodf(row, 2)) > 0.5f ? 0.5f : 0)) * 11;
    if (d < -4 && ellipse(u - cu, v - row * 10, 1.6f, 2.6f) < 0) col = mix(col, 0xF8D86A, 0.9f);
    if (ellipse(u + 14, v + 4, 5, 11) < 0) col = mix(col, 0xFFFFFF, 0.35f); /* a shine */
    float leaf = 1e9f; /* the calyx, at the bottom */
    for (int i = 0; i < 5; i++) {
        float a = 3.14159f * (0.12f + 0.19f * i);
        leaf = fminf(leaf, seg(u, v, 0, 38, cosf(a) * 20, 38 + sinf(a) * 9, 4.2f));
    }
    leaf = fminf(leaf, seg(u, v, 0, 40, 0, 48, 2.6f));
    if (leaf < 0) col = mix(0x2E8B3E, 0x5CBF5A, clamp01(-leaf / 3)), d = fminf(d, leaf);
    *c = col, *inner = 0xFFC4CC;
    return fminf(d, leaf);
}

static float watermelon(float u, float v, uint32_t *c, uint32_t *inner)
{
    /* a wedge, tip up: a slice of a circle centred well above */
    float cy = -46, r = hypotf(u, v - cy), arc = 90 - r, a = 0.62f; /* half-angle, rad */
    float d = fmaxf(-arc, fabsf(u) * cosf(a) - (v - cy) * sinf(a)) - 1;
    uint32_t col = mix(0xFF7070, 0xE8283C, clamp01((v + 30) / 70));
    if (arc < 13) col = 0xF2F7D8;   /* the white */
    if (arc < 9.5f) col = 0x8CC63F; /* the light green */
    if (arc < 6) col = mix(0x1E6B2A, 0x2E8B3E, clamp01(fabsf(sinf(u * 0.25f)))); /* striped rind */
    static const float seeds[][2] = {{-12, 8}, {10, 2}, {0, -14}, {-4, 22}, {16, 20}, {-20, 24}, {6, 34}};
    for (int i = 0; i < 7; i++)
        if (arc > 14 && ellipse(u - seeds[i][0], (v - seeds[i][1]) * 0.8f, 2.2f, 2.8f) < 0) col = 0x2A1A14;
    *c = col, *inner = 0xFF9A9A;
    return d;
}

static float donut(float u, float v, uint32_t *c, uint32_t *inner)
{
    float r = hypotf(u, v), th = atan2f(v, u);
    float d = fmaxf(r - 44, 13 - r);
    uint32_t col = mix(0xE0A060, 0xB8743A, clamp01((r - 30) / 14));
    float glaze_out = 37 + 3 * sinf(th * 6 + 0.4f), glaze_in = 19 + 2 * sinf(th * 5 + 1);
    if (r < glaze_out && r > glaze_in) {
        col = mix(0xFFA8C8, 0xF06292, clamp01((u + v) / 80 + 0.5f));
        static const float sp[][4] = {{-20, -18, 0, 0xFFFFFF}, {14, -26, 1, 0xFFE066}, {26, 4, 2, 0x64B5F6}, {-28, 6, 1, 0x81C784},
                                      {-10, 26, 2, 0xFFFFFF}, {16, 22, 0, 0xFFE066}, {2, -30, 2, 0x81C784}, {-24, -2, 0, 0x64B5F6},
                                      {28, -12, 1, 0xFFFFFF}, {-2, 30, 1, 0x64B5F6}};
        for (int i = 0; i < 10; i++) {
            float ang = sp[i][2] * 1.1f, dx = cosf(ang) * 3.5f, dy = sinf(ang) * 3.5f;
            if (seg(u, v, sp[i][0] - dx, sp[i][1] - dy, sp[i][0] + dx, sp[i][1] + dy, 1.6f) < 0) col = (uint32_t)sp[i][3];
        }
        if (fabsf(r - 31) < 2 && th > -2.6f && th < -1.6f) col = mix(col, 0xFFFFFF, 0.5f); /* a shine on the glaze */
    }
    *c = col, *inner = 0xF7DDB0;
    return d;
}

static float apple(float u, float v, uint32_t *c, uint32_t *inner)
{
    float d = smin(circle(u, v, -13, 8, 34), circle(u, v, 13, 8, 34), 8);
    d = fmaxf(d, -circle(u, v, 0, -30, 8)); /* the dip at the top */
    uint32_t col = mix(0xFF5A4E, 0xB71C1C, clamp01((u + v) / 80 + 0.5f));
    if (ellipse(u + 16, v + 4, 6, 12) < 0) col = mix(col, 0xFFFFFF, 0.35f);
    float stem = seg(u, v, 0, -22, 4, -40, 2.8f);
    float leaf = fmaxf(circle(u, v, 10, -42, 10), circle(u, v, 18, -32, 10)); /* a lens */
    if (stem < 0) col = 0x6D4C33;
    else if (leaf < 0) col = mix(0x43A047, 0x2E7D32, clamp01((u - 10) / 10));
    *c = col, *inner = 0xFFF1C1;
    return fminf(d, fminf(stem, leaf));
}

static float juice(float u, float v, float level, uint32_t *c, uint32_t *inner)
{
    /* a glass, wider at the top, and a striped straw */
    float half = 33 - (v + 34) * 0.07f, glass = fmaxf(fmaxf(fabsf(u) - half, -34 - v), v - 44);
    float straw = seg(u, v, 8, -6, 22, -50, 3.6f);
    float top = 40 - level * 70; /* the juice's surface */
    uint32_t col;
    float d = glass;
    if (glass > -3) col = 0xD8E8F4;                                   /* the glass's edge */
    else if (v > top) col = mix(0xFFB74D, 0xF57C00, clamp01((v - top) / 40)); /* juice */
    else col = 0x2A3440;                                             /* the empty part, dim */
    if (glass < -3 && fabsf(v - top) < 1.6f && level > 0.02f) col = 0xFFD699; /* the surface */
    if (glass < -3 && fabsf(u + 20) < 3 && v > -28 && v < 36) col = mix(col, 0xFFFFFF, 0.35f); /* a reflection */
    if (straw < 0 && (v < top || glass > -3 || v < -34)) {
        float along = (v + 6) / -44 * 46;
        col = fmodf(along + 100, 10) < 5 ? 0xFF4D5E : 0xFFFFFF;
        d = fminf(d, straw);
    }
    *c = col, *inner = col;
    return d;
}

void doodle_food(int food, uint32_t *px, int w, int h, const float (*bites)[3], int n_bites, float level)
{
    if (food == FOOD_COOKIE) { doodle_cookie(px, w, h, bites, n_bites); return; }
    float k = fminf(w, h) / 100.0f;
    memset(px, 0, (size_t)w * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float fx = x + 0.5f, fy = y + 0.5f, u = (fx - w / 2.0f) / k, v = (fy - h / 2.0f) / k, d;
            uint32_t c = 0, inner = 0;
            switch (food) {
            case FOOD_STRAWBERRY: d = strawberry(u, v, &c, &inner); break;
            case FOOD_WATERMELON: d = watermelon(u, v, &c, &inner); break;
            case FOOD_DONUT: d = donut(u, v, &c, &inner); break;
            case FOOD_APPLE: d = apple(u, v, &c, &inner); break;
            default: d = juice(u, v, level, &c, &inner); n_bites = 0; break;
            }
            d *= k; /* to pixels */
            float bite = 1e9f;
            for (int i = 0; i < n_bites; i++) bite = fminf(bite, circle(fx, fy, bites[i][0], bites[i][1], bites[i][2]));
            d = fmaxf(d, -bite);
            float a = clamp01(0.5f - d);
            if (a <= 0) continue;
            if (bite < 3.5f * k) c = mix(c, inner, clamp01(1 - bite / (3.5f * k)) * 0.95f); /* what is inside, where it was bitten */
            over(&px[y * w + x], 0xFF000000u | c, a);
        }
}

void doodle_feather(uint32_t *px, int w, int h)
{
    /* a quill curving up to the right; the vane on both sides of it, its barbs slanting toward the tip; white going lilac */
    enum { NP = 24 };
    float P[NP + 1][2];
    for (int i = 0; i <= NP; i++) {
        float t = i / (float)NP;
        P[i][0] = -36 + 72 * t + sinf(t * 3.14159f) * 9, P[i][1] = 42 - 84 * t + sinf(t * 3.14159f) * 9;
    }
    float k = fminf(w, h) / 100.0f;
    memset(px, 0, (size_t)w * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float u = (x + 0.5f) / k - 50, v = (y + 0.5f) / k - 50, best = 1e9f, bt = 0, sd = 0;
            for (int i = 0; i < NP; i++) {
                float ax = P[i][0], ay = P[i][1], dx = P[i + 1][0] - ax, dy = P[i + 1][1] - ay;
                float q = clamp01(((u - ax) * dx + (v - ay) * dy) / (dx * dx + dy * dy));
                float ex = u - ax - dx * q, ey = v - ay - dy * q, dd = hypotf(ex, ey);
                if (dd < best) best = dd, bt = (i + q) / NP, sd = (dx * ey - dy * ex) > 0 ? dd : -dd;
            }
            float tv = clamp01((bt - 0.2f) / 0.8f);
            float width = bt < 0.2f ? 0 : 15 * powf(sinf(tv * 3.14159f), 0.6f) * (1 - 0.25f * tv) + 1.5f;
            float slant = bt * 100 - fabsf(sd) * 1.1f;                  /* barbs run out toward the tip */
            float notch = (fmodf(slant + 1000, 13) < 1.4f && fabsf(sd) > width * 0.55f) ? 2.5f : 0; /* gaps at the edge */
            float d = fminf(best - width + notch, best - 1.6f) * k;
            float a = clamp01(0.5f - d);
            if (a <= 0) continue;
            uint32_t c = mix(0xFFFFFF, 0xCDB8FF, clamp01((bt - 0.35f) / 0.65f));
            if (fmodf(slant + 1000, 6.5f) < 0.9f) c = mix(c, 0xB39DDB, 0.35f); /* fine barb lines */
            if (best < 1.6f) c = 0xA98FD8;                                    /* the quill */
            over(&px[y * w + x], 0xFF000000u | c, a);
        }
}

/* ---------- the meal's hearts ---------- */

void doodle_heart(uint32_t *px, int w, int h, uint32_t rgb)
{
    memset(px, 0, (size_t)w * h * 4);
    float s = fminf(w, h) * 0.5f;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            /* (x^2 + y^2 - 1)^3 - x^2 y^3 <= 0, y up; the edge by its gradient, numerically */
            float fx = (x + 0.5f - w / 2.0f) / s * 1.18f, fy = -(y + 0.5f - h / 2.0f) / s * 1.18f + 0.15f, e = 0.01f;
#define HEART(X, Y) (powf((X) * (X) + (Y) * (Y) - 1, 3) - (X) * (X) * (Y) * (Y) * (Y))
            float f = HEART(fx, fy), gx = (HEART(fx + e, fy) - f) / e, gy = (HEART(fx, fy + e) - f) / e;
#undef HEART
            float d = f / fmaxf(hypotf(gx, gy), 1e-4f) * s / 1.18f; /* about pixels */
            float a = clamp01(0.5f - d);
            if (a > 0) over(&px[y * w + x], 0xFF000000u | rgb, a);
        }
}

/* ---------- app icons ---------- */

static float box(float x, float y, float hw, float hh, float r) /* rounded box SDF */
{
    float qx = fabsf(x) - hw + r, qy = fabsf(y) - hh + r;
    return hypotf(fmaxf(qx, 0), fmaxf(qy, 0)) + fminf(fmaxf(qx, qy), 0) - r;
}
static float segment(float x, float y, float ax, float ay, float bx, float by, float r) /* capsule from a to b */
{
    float px = x - ax, py = y - ay, dx = bx - ax, dy = by - ay;
    float t = clamp01((px * dx + py * dy) / (dx * dx + dy * dy));
    return hypotf(px - dx * t, py - dy * t) - r;
}
static float ring(float x, float y, float r, float thick) { return fabsf(hypotf(x, y) - r) - thick; }

/* the white symbol, in a 100-unit box centred on 0 (y down); negative inside */
static float glyph(int icon, float x, float y)
{
    switch (icon) {
    case ICON_CLOCK:
        return fminf(ring(x, y, 30, 4.5f), fminf(segment(x, y, 0, 0, 0, -20, 4.5f), segment(x, y, 0, 0, 14, 8, 4.5f)));
    case ICON_TIMER: { /* hourglass with sand running down */
        float frame = fminf(box(x, y + 36, 26, 4, 2), box(x, y - 36, 26, 4, 2));
        float ax = fabsf(x), glass = fmaxf(fabsf(y) - 32, ax - (4 + fabsf(y) * 0.62f));
        float hollow = fmaxf(fabsf(y) - 27, ax - (fabsf(y) * 0.62f - 1));
        float sand = fminf(fmaxf(-y - 2, fmaxf(y + 27, ax - (-y) * 0.62f + 3)), fmaxf(y - 14, fmaxf(-y + 26 - 52, ax - y * 0.62f + 3)));
        sand = fminf(fmaxf(fmaxf(y - 26, 12 - y), ax - (y * 0.62f - 3)), fmaxf(fmaxf(-y - 26, y + 14), ax - (-y * 0.62f - 3)));
        float stream = box(x, y - 2, 1.5f, 14, 1);
        return fminf(fminf(frame, fmaxf(glass, -hollow)), fminf(sand, stream));
    }
    case ICON_STOPWATCH: {
        float d = fminf(ring(x, y - 6, 28, 4.5f), segment(x, y, 0, -40, 0, -33, 4.5f));
        d = fminf(d, box(x, y + 44, 10, 3.5f, 2));                    /* button on top */
        float wedge = fmaxf(hypotf(x, y - 6) - 20, fmaxf(-x, y - 6)); /* the elapsed quarter */
        return fminf(d, wedge);
    }
    case ICON_TORCH: { /* a torch pointing up-right with three rays */
        float body = segment(x, y, -26, 26, -4, 4, 9);
        float head = fmaxf(circle(x, y, 6, -6, 15), -(x - y + 4) * 0.7071f - 2);
        float rays = fminf(segment(x, y, 22, -22, 34, -34, 3.5f), fminf(segment(x, y, 12, -30, 16, -44, 3.5f), segment(x, y, 30, -12, 44, -16, 3.5f)));
        return fminf(fminf(body, head), rays);
    }
    case ICON_QR: {
        float d = 1e9f;
        static const float finders[][2] = {{-22, -22}, {22, -22}, {-22, 22}};
        for (int i = 0; i < 3; i++) {
            float fx = x - finders[i][0], fy = y - finders[i][1];
            d = fminf(d, fmaxf(box(fx, fy, 12, 12, 2), -box(fx, fy, 7.5f, 7.5f, 1)));
            d = fminf(d, box(fx, fy, 4.5f, 4.5f, 1));
        }
        static const signed char dots[][2] = {{5, 5}, {14, 5}, {23, 14}, {5, 23}, {14, 32}, {32, 23}, {23, 32}, {32, 5}};
        for (int i = 0; i < 8; i++) d = fminf(d, box(x - dots[i][0] - 1, y - dots[i][1] - 1, 4, 4, 1));
        return d;
    }
    case ICON_PIP: { /* two eyes with pupils looking right: cut-outs */
        float eyes = fminf(ellipse(x + 17, y, 13, 17), ellipse(x - 17, y, 13, 17));
        float pupils = fminf(circle(x, y, -12, 2, 6), circle(x, y, 22, 2, 6));
        return fmaxf(eyes, -pupils);
    }
    case ICON_GAME: { /* a ball rolling toward a star */
        float ball = circle(x, y, -14, 12, 15);
        float ang = atan2f(y + 18, x - 20) + 1.5708f, r = hypotf(x - 20, y + 18);
        float star = r - (7 + 11 * powf(fabsf(cosf(2.5f * ang)), 3)); /* five pointy arms */
        float trail = fminf(segment(x, y, -42, 4, -34, 4, 2.5f), segment(x, y, -44, 16, -34, 16, 2.5f));
        return fminf(fminf(ball, star), trail);
    }
    case ICON_BELL: {
        float dome = fmaxf(ellipse(x, y + 2, 24, 30), y - 14);
        float rim = box(x, y - 16, 30, 4, 4), clapper = circle(x, y, 0, 26, 6);
        return fminf(fminf(dome, rim), clapper);
    }
    case ICON_MUSIC: {
        float heads = fminf(ellipse(x + 20, y - 22, 10, 8), ellipse(x - 16, y - 16, 10, 8));
        float stems = fminf(box(x + 11, y + 6, 3, 28, 1), box(x - 25, y + 0, 3, 28, 1));
        float beam = box(x + 3, y + 30, 21, 5, 1);
        return fminf(fminf(heads, stems), beam);
    }
    case ICON_CAMERA: {
        float body = box(x, y - 4, 34, 22, 6), top = box(x + 4, y + 22, 12, 6, 2);
        float lens = ring(x, y - 4, 13, 4);
        return fmaxf(fminf(body, top), -(hypotf(x, y - 4) - 17)) < lens ? fmaxf(fminf(body, top), -(hypotf(x, y - 4) - 17)) : lens;
    }
    case ICON_THEME: { /* a palette: a ring of paint dots */
        float d = ring(x, y, 36, 4);
        for (int i = 0; i < 4; i++) {
            float a = i * 1.5708f + 0.785f;
            d = fminf(d, circle(x, y, cosf(a) * 17, sinf(a) * 17, 8.5f));
        }
        return d;
    }
    case ICON_BADGE: { /* a name tag on a lanyard (y down): slot on top, a person, a name line */
        float tag = box(x, y - 8, 30, 38, 7);
        float slot = box(x, y + 22, 9, 2.5f, 2);
        float person = fminf(circle(x, y, 0, 0, 8.5f), fmaxf(ellipse(x, y - 21, 16, 9), y - 21));
        float name = box(x, y - 33, 15, 3.2f, 1.6f);
        float strap = fminf(segment(x, y, -8, -27, -20, -48, 3), segment(x, y, 8, -27, 20, -48, 3));
        return fminf(fmaxf(tag, -fminf(fminf(slot, person), name)), strap);
    }
    case ICON_XO: { /* a cross and a nought */
        float cross = fminf(segment(x, y, -38, -14, -10, 14, 5), segment(x, y, -38, 14, -10, -14, 5));
        return fminf(cross, ring(x - 24, y, 14, 5));
    }
    case ICON_EIGHT: { /* a ball with its window and an 8 in it */
        float ball = hypotf(x, y) - 38, window = hypotf(x, y + 6) - 18;
        float eight = fminf(ring(x, y + 12, 5.5f, 2.6f), ring(x, y, 7, 2.6f));
        return fminf(fmaxf(ball, -window), eight);
    }
    case ICON_COIN: { /* a coin: a rim and a one */
        float rim = ring(x, y, 34, 5);
        float one = fminf(box(x, y, 3.5f, 18, 1.5f), segment(x, y, 0, -18, -9, -10, 3.5f));
        return fminf(rim, one);
    }
    case ICON_DICE: { /* a die showing three */
        float body = box(x, y, 34, 34, 9);
        float pips = fminf(hypotf(x + 17, y + 17) - 7, fminf(hypotf(x, y) - 7, hypotf(x - 17, y - 17) - 7));
        return fmaxf(body, -pips);
    }
    case ICON_MAZE: { /* two square rings, each with a way through (top, then bottom), and the goal in the middle */
        float outer = fmaxf(fabsf(box(x, y, 36, 36, 6)) - 4, -box(x, y + 36, 9, 9, 0));
        float inner = fmaxf(fabsf(box(x, y, 19, 19, 4)) - 4, -box(x, y - 19, 7, 9, 0));
        return fminf(fminf(outer, inner), hypotf(x, y) - 6);
    }
    case ICON_REMOTE: { /* a presenter: a slim body with two buttons, three rays from its tip */
        float body = fmaxf(box(x, y - 16, 17, 27, 15), -fminf(hypotf(x, y - 6) - 6.5f, hypotf(x, y - 26) - 6.5f));
        float rays = fminf(segment(x, y, 0, -22, 0, -40, 4), fminf(segment(x, y, -10, -20, -24, -34, 4), segment(x, y, 10, -20, 24, -34, 4)));
        return fminf(body, rays);
    }
    case ICON_BT: { /* the Bluetooth rune, one stroke */
        static const float p[6][2] = {{-17, -14}, {17, 16}, {0, 32}, {0, -32}, {17, -16}, {-17, 14}};
        float d = 1e9f;
        for (int i = 0; i < 5; i++) d = fminf(d, segment(x, y, p[i][0] * 1.1f, p[i][1] * 1.1f, p[i + 1][0] * 1.1f, p[i + 1][1] * 1.1f, 4.5f));
        return d;
    }
    case ICON_FISH: { /* a fish swimming right, its eye cut out, a bubble above */
        float d = fmaxf(hypotf(x - 2, y + 22) - 33, hypotf(x - 2, y - 22) - 33);           /* a lens for the body */
        d = fminf(d, fmaxf(fmaxf(-(x + 26), x + 46), fabsf(y) - (-(x + 26)) * 0.9f - 2));    /* the tail, a wedge */
        d = fmaxf(d, -(hypotf(x - 16, y + 3) - 4.5f));                                    /* the eye */
        return fminf(d, ring(x - 30, y + 32, 6, 2.6f));                                   /* a bubble */
    }
    case ICON_MATH: { /* plus, minus, times and equals in a two by two */
        float plus = fminf(box(x + 20, y + 20, 13, 3.5f, 2), box(x + 20, y + 20, 3.5f, 13, 2));
        float minus = box(x - 20, y + 20, 13, 3.5f, 2);                                                       /* (y down) */
        float times = fminf(segment(x, y, -29, 11, -11, 29, 3.5f), segment(x, y, -29, 29, -11, 11, 3.5f));
        float eq = fminf(box(x - 20, y - 14, 13, 3.2f, 2), box(x - 20, y - 26, 13, 3.2f, 2));
        return fminf(fminf(plus, minus), fminf(times, eq));
    }
    case ICON_FLUID: { /* a drop: a round bottom and a cone up to its tip */
        float round = hypotf(x, y - 8) - 18, cone = fmaxf(0.893f * fabsf(x) - 0.45f * (y + 32), y - 8);
        return fminf(round, cone);
    }
    case ICON_REACT: /* a lightning bolt: quick! */
        return fminf(fminf(segment(x, y, -10, -34, 12, -2, 5), segment(x, y, 12, -2, -12, 2, 5)), segment(x, y, -12, 2, 10, 34, 5));
    case ICON_PAIRS: { /* two cards, the front one with a heart-ish dot, a gap cut round it */
        float back = box(x + 12, y + 6, 15, 21, 4), front = box(x - 12, y - 6, 15, 21, 4);
        float d = fminf(fmaxf(back, -(front - 5)), fmaxf(front, -(hypotf(x - 12, y - 6) - 6)));
        return d;
    }
    case ICON_NOISE: { /* a sound wave as five level bars */
        static const float hs[5] = {10, 22, 34, 24, 14};
        float d = 1e9f;
        for (int i = 0; i < 5; i++) d = fminf(d, box(x - (i - 2) * 16.0f, y, 4.5f, hs[i], 4.5f));
        return d;
    }
    }
    return 1e9f;
}

/* the shade's symbols, in the same 100-unit box (y down), negative inside */
static float small_glyph(int g, float x, float y)
{
    switch (g) {
    case GLYPH_SUN: { /* a disc and eight rays */
        float d = hypotf(x, y) - 17;
        for (int i = 0; i < 8; i++) {
            float a = i * 0.785398f, c = cosf(a), s = sinf(a);
            d = fminf(d, segment(x, y, c * 29, s * 29, c * 40, s * 40, 5));
        }
        return d;
    }
    case GLYPH_SPEAKER:
    case GLYPH_MUTE: { /* a box and a cone; waves, or a cross for off */
        float body = box(x + 24, y, 8, 10, 2);
        float cone = fmaxf(fmaxf(-30 - x + 14, x - 2), (fabsf(y) - 10 - (x + 16) * 0.95f) * 0.72f);
        float d = fminf(body, cone);
        if (g == GLYPH_SPEAKER) {
            for (int i = 0; i < 2; i++) {
                float ring_d = ring(x - 2, y, 14 + i * 13, 3.6f);
                d = fminf(d, fmaxf(ring_d, fabsf(y) - (x - 2) * 0.95f)); /* only the arc in front of the cone */
            }
        } else {
            d = fminf(d, segment(x, y, 12, -12, 34, 12, 4));
            d = fminf(d, segment(x, y, 12, 12, 34, -12, 4));
        }
        return d;
    }
    case GLYPH_MIC: { /* a capsule head in a cradle, on a stand */
        float d = segment(x, y, 0, -24, 0, -2, 13);
        d = fminf(d, fmaxf(ring(x, y + 6, 23, 3.8f), -(y + 4)));  /* the cradle's lower arc */
        d = fminf(d, segment(x, y, 0, 30, 0, 40, 3.8f));
        d = fminf(d, segment(x, y, -13, 41, 13, 41, 3.8f));
        return d;
    }
    case GLYPH_SHAKE: { /* a phone outline, shaking lines either side */
        float d = fabsf(box(x, y, 14, 25, 6)) - 3.8f;
        for (int side = -1; side <= 1; side += 2) {
            d = fminf(d, segment(x, y, side * 27, -13, side * 27, 13, 3.8f));
            d = fminf(d, segment(x, y, side * 37, -6, side * 37, 6, 3.8f));
        }
        return d;
    }
    case GLYPH_LEAF: { /* two circles' lens along the diagonal, a vein cut out, a stalk */
        float d = fmaxf(hypotf(x - 8.7f, y - 8.7f) - 34.3f, hypotf(x + 8.7f, y + 8.7f) - 34.3f);
        d = fmaxf(d, -segment(x, y, -16, 16, 14, -14, 2.8f));
        return fminf(d, segment(x, y, -20, 20, -34, 34, 4.2f));
    }
    }
    return 1e9f;
}

void doodle_glyph(int glyph, uint8_t *a8, int stride, int size)
{
    float k = 100.0f / size;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
            a8[y * stride + x] = (uint8_t)(255 * clamp01(0.5f - small_glyph(glyph, (x + 0.5f - size * 0.5f) * k, (y + 0.5f - size * 0.5f) * k) / k));
}

void doodle_icon_mask(int icon, uint8_t *a8, int stride, int size)
{
    float k = 100.0f / size;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
            a8[y * stride + x] = (uint8_t)(255 * clamp01(0.5f - glyph(icon, (x + 0.5f - size * 0.5f) * k, (y + 0.5f - size * 0.5f) * k) / k));
}

/* color: the disc (glass) or the cell panel (blocks); ink: the symbol (outline, blocks); line: the outline ring */
void doodle_icon(int icon, int style, uint32_t color, uint32_t ink, uint32_t line, uint32_t *px, int w, int h)
{
    memset(px, 0, (size_t)w * h * 4);
    float r = fminf(w, h) * 0.5f - 1, k = 100.0f / (2 * r * 0.78f); /* symbol spans ~78% of the disc */
    uint32_t dark = 0xFF000000u | (((color >> 16 & 255) * 3 / 4) << 16) | (((color >> 8 & 255) * 3 / 4) << 8) | ((color & 255) * 3 / 4);
    const float cell = 10; /* blocks: mosaic pitch, px */
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float dx = x + 0.5f - w * 0.5f, dy = y + 0.5f - h * 0.5f;
            uint32_t *p = &px[y * w + x];
            float disc = hypotf(dx, dy) - r;
            if (style == ICON_STYLE_GLASS) {
                over(p, dark, clamp01(0.5f - disc));
                over(p, 0xFF000000u | color, clamp01(0.5f - disc) * clamp01((-dy + r * 0.2f) / (r * 0.9f) + 0.5f)); /* lit from the top */
                float gloss = ellipse(dx, dy + r * 0.6f, r * 0.5f, r * 0.22f);                                /* soft specular sheen */
                over(p, 0xFFFFFFFF, 0.10f * clamp01(0.5f - gloss / 10) * clamp01(0.5f - disc));
                over(p, 0xFFFFFFFF, 0.30f * clamp01(1.2f - fabsf(disc + 1.5f)) * clamp01(-dy / r + 0.1f));      /* thin bright rim on top */
                over(p, 0xFFFFFFFF, clamp01(0.5f - glyph(icon, dx * k, dy * k) / k));
            } else if (style == ICON_STYLE_OUTLINE) { /* thin lines: the ring and the symbol's outline */
                over(p, 0xFF000000u | line, clamp01(1.0f - fabsf(disc + 1.5f)));
                over(p, 0xFF000000u | ink, clamp01(1.4f - fabsf(glyph(icon, dx * k, dy * k) / k)));
            } else { /* blocks: a square panel, the symbol sampled on a grid of cells */
                float half = r * 0.86f;
                if (fabsf(dx) > half || fabsf(dy) > half) continue;
                over(p, 0xFF000000u | color, 1);
                float gx = (floorf(dx / cell) + 0.5f) * cell, gy = (floorf(dy / cell) + 0.5f) * cell;
                bool inside = fabsf(dx - gx) < cell * 0.4f && fabsf(dy - gy) < cell * 0.4f;
                if (inside && glyph(icon, gx * k, gy * k) < 0) over(p, 0xFF000000u | ink, 1);
            }
        }
}

/* ---------- brand marks ---------- */

static uint32_t lerp_rgb(uint32_t a, uint32_t b, float t)
{
    uint32_t o = 0xFF000000u;
    for (int sh = 0; sh < 24; sh += 8) o |= (uint32_t)(((a >> sh) & 255) * (1 - t) + ((b >> sh) & 255) * t) << sh;
    return o;
}

/* Telegram's paper plane, flattened from its vector outline: svg units (24 to the logo), centred on its box */
static const float PLANE[] = {
    5.85, -5.40, 5.99, -5.39, 6.16, -5.35, 6.24, -5.31, 6.32, -5.26, 6.49, -4.93, 6.50, -4.81, 6.51, -4.64, 6.51, -4.46,
    6.37, -3.31, 6.16, -1.85, 5.91, -0.23, 5.64, 1.41, 5.38, 2.92, 5.15, 4.17, 5.05, 4.57, 4.93, 4.88, 4.80, 5.11, 4.65,
    5.27, 4.49, 5.36, 4.33, 5.40, 3.99, 5.38, 3.68, 5.29, 3.37, 5.14, 3.07, 4.94, 2.76, 4.72, 2.43, 4.49, 1.93, 4.17,
    1.49, 3.87, 1.08, 3.59, 0.67, 3.31, 0.23, 3.01, -0.25, 2.69, -0.69, 2.33, -0.86, 2.01, -0.82, 1.71, -0.62, 1.42,
    -0.33, 1.12, 0.01, 0.78, 0.31, 0.50, 0.93, -0.08, 1.71, -0.80, 2.47, -1.54, 3.06, -2.13, 3.32, -2.45, 3.31, -2.58,
    3.26, -2.66, 3.14, -2.70, 3.01, -2.68, 2.83, -2.58, 2.38, -2.29, 1.67, -1.83, 0.69, -1.18, -0.55, -0.35, -2.05,
    0.66, -2.29, 0.81, -2.51, 0.94, -2.74, 1.03, -2.95, 1.10, -3.15, 1.13, -3.35, 1.14, -3.60, 1.12, -3.89, 1.07, -4.22,
    1.00, -4.56, 0.90, -4.90, 0.81, -5.22, 0.70, -5.58, 0.59, -5.90, 0.48, -6.17, 0.37, -6.37, 0.25, -6.49, 0.10, -6.51,
    -0.08, -6.48, -0.19, -6.40, -0.30, -6.27, -0.41, -6.10, -0.52, -5.88, -0.64, -5.62, -0.75, -3.97, -1.47, -2.51,
    -2.10, -1.25, -2.64, -0.18, -3.10, 0.70, -3.48, 1.38, -3.76, 2.83, -4.36, 3.92, -4.80, 4.70, -5.10, 5.23, -5.28,
    5.60, -5.37, 5.85, -5.40
};
#define PLANE_N (int)(sizeof PLANE / sizeof PLANE[0] / 2)

static float plane(float x, float y, float scale) /* signed distance to the plane, negative inside */
{
    x /= scale, y /= scale;
    float d = 1e9f;
    bool in = false;
    for (int i = 0, j = PLANE_N - 1; i < PLANE_N; j = i++) {
        float ax = PLANE[j * 2], ay = PLANE[j * 2 + 1], bx = PLANE[i * 2], by = PLANE[i * 2 + 1];
        float ex = bx - ax, ey = by - ay, t = clamp01(((x - ax) * ex + (y - ay) * ey) / (ex * ex + ey * ey));
        d = fminf(d, hypotf(x - ax - ex * t, y - ay - ey * t));
        if ((ay > y) != (by > y) && x < ax + (y - ay) * ex / ey) in = !in;
    }
    return (in ? -d : d) * scale;
}

static float insta(float fx, float fy, float k) /* the camera outline, k = 1 fills about half the box */
{
    float g = fminf(fabsf(box(fx, fy, 24 * k, 24 * k, 8 * k)) - 3.5f * k, fabsf(hypotf(fx, fy) - 10.5f * k) - 3.5f * k);
    return fminf(g, hypotf(fx - 13.5f * k, fy + 13.5f * k) - 3.2f * k);
}

void doodle_brand(int brand, uint32_t *px, int stride, int x0, int y0, int size)
{
    float r = size * 0.5f, k = 100.0f / size; /* draw in a 100-unit box */
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            uint32_t *p = &px[(y0 + y) * stride + x0 + x];
            float fx = (x + 0.5f - r) * k, fy = (y + 0.5f - r) * k, aa = 1 / k;
            over(p, 0xFFFFFFFF, clamp01(0.5f - (hypotf(fx, fy) - 50) / k)); /* white halo keeps the code readable */
            if (brand == BRAND_TELEGRAM) {
                over(p, lerp_rgb(0x37BBFE, 0x1E96D4, clamp01((fy + 40) / 80)), clamp01(0.5f - (hypotf(fx, fy) - 41) * aa));
                over(p, 0xFFFFFFFF, clamp01(0.5f - plane(fx + 2, fy - 1, 3.6f) * aa));
            } else if (brand == BRAND_INSTAGRAM) {
                float t = clamp01((fx - fy + 70) / 140); /* purple, bottom-left -> orange -> yellow, top-right */
                uint32_t c = t < 0.5f ? lerp_rgb(0xFCAF45, 0xE1306C, t * 2) : lerp_rgb(0xE1306C, 0x833AB4, (t - 0.5f) * 2);
                over(p, c, clamp01(0.5f - box(fx, fy, 38, 38, 12) * aa));
                over(p, 0xFFFFFFFF, clamp01(0.5f - insta(fx, fy, 1) * aa));
            }
        }
}

void doodle_brand_ink(int brand, uint32_t *px, int stride, int x0, int y0, int size, uint32_t ink, uint32_t paper)
{
    float r = size * 0.5f, k = 100.0f / size;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            uint32_t *p = &px[(y0 + y) * stride + x0 + x];
            *p = paper; /* a clear square: no modules run into the mark */
            float fx = (x + 0.5f - r) * k, fy = (y + 0.5f - r) * k, aa = 1 / k;
            float d = brand == BRAND_TELEGRAM ? plane(fx + 2, fy - 1, 5.6f) : insta(fx, fy, 1.45f);
            over(p, ink, clamp01(0.5f - d * aa));
        }
}
