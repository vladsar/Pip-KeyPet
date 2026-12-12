#include "pip.h"
#include "face.h"
#include "imu.h"
#include "mic.h"
#include "theme.h"
#include <stdio.h>
#include "art.h"
#include "doodle.h"
#include "pet.h"
#include <stddef.h>
#include "voice.h"
#include "parrot.h"
#include <math.h>
#include <string.h>

#define SCR 466
#define TAP_MS 300
#define SPREAD 0.55f  /* angle of each eye from the front of the (virtual, round) head, rad */
#define REST_SPACING 237.0f /* px between the eyes when looking straight */
#define HEAD_R (REST_SPACING / (2 * 0.5227f)) /* sin(SPREAD); turning the head slides the far eye behind the near one */
#define EYE_SCALE 1.45f /* mood table sizes -> screen */

typedef struct { float w, h, roll, taper, lid, tilt, smile, pw, ph, square, heart, glint, spiral, veins, wet; } shape_t;
#define SHAPE_N (int)(sizeof(shape_t) / sizeof(float))

/* One mood = eye shape + how Pip behaves in it. Anything left out is "neutral":
   w/h/pw/ph of 0 mean the neutral size, look_rate/look_amp/blink of 0 mean 1.
   roll/tilt are for the left eye (+ = inner corner down), mirrored for the right one. */
typedef struct {
    const char *name;
    shape_t s;
    float closed;              /* 0 open .. 1 shut */
    float gx, gy;              /* where it tends to look, -1..1 */
    float head_roll;
    float lid_asym, size_asym; /* right eye: extra lid, extra size */
    float cross;               /* pupils turned inward (+) */
    uint32_t tint;             /* white of the eye, 0 = white */
    float blush;
    float look_rate, look_amp; /* glances: how often, how far */
    float slow;                /* 0..1 sluggish */
    float tremble;             /* px */
    float sway_x, sway_y;      /* slow head circles / nods, rad */
    float nod, wag;            /* answers: the head nods yes / shakes no, rad */
    float blink;               /* blink frequency multiplier */
    float wink;                /* seconds between winks of the right eye, 0 = never */
    uint8_t fx;                /* scene effect around the face */
    const char *text;          /* drawn above the eyes */
    uint32_t text_color;
} mood_def_t;

enum { FX_NONE, FX_SWEAR, FX_RAIN };

#define S(...) .s = {__VA_ARGS__}
static const mood_def_t moods[PIP_MOOD_COUNT] = {
    [PIP_NEUTRAL]     = {.name = "neutral"},
    [PIP_HAPPY]       = {"happy", S(.w = 118, .h = 124, .roll = -.06f, .taper = -.1f, .smile = .42f, .pw = .36f, .ph = .38f), .gy = -.8f, .head_roll = .12f},
    [PIP_SAD]         = {"sad", S(.w = 112, .h = 126, .roll = -.14f, .taper = .15f, .lid = .22f, .tilt = -.35f, .pw = .52f, .ph = .56f), .gy = .55f, .head_roll = -.1f, .slow = .3f},
    [PIP_ANGRY]       = {"angry", S(.w = 114, .h = 114, .roll = .16f, .taper = .3f, .lid = .3f, .tilt = .45f, .pw = .2f, .ph = .4f), .gy = .1f},
    [PIP_SURPRISED]   = {"surprised", S(.w = 124, .h = 160, .taper = -.05f, .pw = .24f, .ph = .26f), .gy = -.1f, .look_rate = 2},
    [PIP_SLEEPY]      = {"sleepy", S(.w = 122, .h = 124, .lid = .5f, .tilt = -.05f, .pw = .44f, .ph = .44f), .gy = .45f, .head_roll = .08f, .slow = .5f, .blink = 1.6f},
    [PIP_ASLEEP]      = {"asleep", S(.w = 122, .h = 124, .pw = .44f, .ph = .44f), .closed = 1, .gy = .4f, .head_roll = .1f},
    [PIP_SKEPTICAL]   = {"skeptical", S(.w = 128, .h = 76, .roll = .04f, .lid = .08f, .pw = .52f, .ph = .3f), .lid_asym = .28f, .head_roll = -.06f},
    [PIP_CURIOUS]     = {"curious", S(.w = 124, .h = 148, .taper = -.05f, .pw = .5f, .ph = .54f), .lid_asym = -.1f, .gy = -.1f, .head_roll = .22f},
    [PIP_LOVE]        = {"love", S(.w = 120, .h = 128, .taper = -.08f, .smile = .2f, .pw = .46f, .ph = .46f, .heart = 1), .gy = -.15f, .head_roll = .1f, .blush = .6f},
    [PIP_DIZZY]       = {"dizzy", S(.w = 120, .h = 128, .lid = .12f, .pw = .34f, .ph = .34f), .lid_asym = .1f},
    [PIP_OUCH]        = {"ouch", S(.w = 126, .h = 26, .roll = .3f, .pw = .2f, .ph = .2f)},

    [PIP_STONED]      = {"stoned", S(.w = 124, .h = 122, .roll = -.04f, .lid = .42f, .tilt = -.04f, .smile = .24f, .pw = .46f, .ph = .48f, .veins = 1),
                         .gy = .1f, .head_roll = .1f, .tint = 0xFFE4E0, .look_amp = .5f, .slow = .75f, .sway_x = .06f, .sway_y = .04f, .blink = .6f},
    [PIP_PINKEYE]     = {"pinkeye", S(.w = 118, .h = 128, .lid = .25f, .tilt = -.1f), .gy = .2f, .lid_asym = .4f, .size_asym = .08f, .tint = 0xFF8C88, .slow = .2f, .blink = 2.5f},
    [PIP_NAUSEOUS]    = {"nauseous", S(.w = 116, .h = 124, .roll = -.06f, .lid = .3f, .tilt = -.2f, .pw = .38f, .ph = .4f), .gy = .2f, .lid_asym = .12f,
                         .tint = 0xD2F2B4, .slow = .4f, .sway_x = .12f, .sway_y = .08f},
    [PIP_SICK]        = {"sick", S(.w = 112, .h = 118, .lid = .38f, .tilt = -.15f, .pw = .36f, .ph = .38f), .gy = .35f, .tint = 0xC6D0DA, .slow = .5f, .tremble = 1, .blink = 1.5f},
    [PIP_TIRED]       = {"tired", S(.w = 120, .h = 120, .lid = .45f, .tilt = -.12f, .pw = .42f, .ph = .44f), .gy = .3f, .look_amp = .6f, .slow = .45f, .blink = 1.8f},
    [PIP_EXHAUSTED]   = {"exhausted", S(.w = 118, .h = 112, .roll = -.06f, .lid = .62f, .tilt = -.15f), .gy = .45f, .head_roll = .12f, .slow = .7f, .sway_y = .05f, .blink = 2},

    [PIP_ANNOYED]     = {"annoyed", S(.w = 116, .h = 124, .roll = .06f, .lid = .2f, .tilt = .22f, .pw = .36f, .ph = .4f), .gx = .5f, .look_rate = .5f, .look_amp = .3f},
    [PIP_FURIOUS]     = {"furious", S(.w = 112, .h = 110, .roll = .2f, .taper = .35f, .lid = .36f, .tilt = .6f, .pw = .16f, .ph = .34f), .tint = 0xFFD6CC, .look_amp = .3f, .tremble = 1.2f},
    [PIP_RAGE]        = {"rage", S(.w = 110, .h = 106, .roll = .24f, .taper = .4f, .lid = .38f, .tilt = .7f, .pw = .14f, .ph = .3f), .tint = 0xFF3A28,
                         .look_rate = .3f, .look_amp = .2f, .tremble = 3},
    [PIP_SWEARING]    = {"swearing", S(.w = 118, .h = 118, .roll = .16f, .taper = .28f, .lid = .3f, .tilt = .5f, .pw = .2f, .ph = .38f), .look_rate = .5f,
                         .tremble = 1.5f, .fx = FX_SWEAR},
    [PIP_INDIGNANT]   = {"indignant", S(.w = 122, .h = 146, .roll = .08f, .lid = .12f, .tilt = .35f, .pw = .26f, .ph = .3f), .gy = -.2f, .head_roll = -.08f, .look_rate = 1.5f},
    [PIP_BELLIGERENT] = {"belligerent", S(.w = 116, .h = 112, .roll = .18f, .taper = .25f, .lid = .34f, .tilt = .5f, .pw = .3f, .ph = .42f), .gy = -.5f,
                         .look_rate = .4f, .look_amp = .2f},
    [PIP_HURT]        = {"hurt", S(.w = 114, .h = 124, .roll = -.12f, .lid = .2f, .tilt = -.32f, .pw = .5f, .ph = .54f, .glint = 1, .wet = 1),
                         .gx = -.3f, .gy = .3f, .head_roll = -.12f, .look_amp = .3f, .slow = .3f, .tremble = .4f},

    [PIP_DISGUSTED]   = {"disgusted", S(.w = 118, .h = 104, .roll = -.1f, .lid = .3f, .tilt = -.1f, .smile = .25f, .pw = .32f, .ph = .34f), .gx = -.8f, .gy = .35f,
                         .head_roll = -.15f, .lid_asym = .2f, .tint = 0xE8F4D4},
    [PIP_SUSPICIOUS]  = {"suspicious", S(.w = 124, .h = 86, .lid = .44f, .tilt = .08f, .pw = .32f, .ph = .3f), .head_roll = .08f, .lid_asym = .08f,
                         .look_rate = .25f, .look_amp = .12f, .slow = .3f}, /* stares right at you */
    [PIP_CYNICAL]     = {"cynical", S(.w = 120, .h = 108, .lid = .42f, .tilt = -.08f, .pw = .34f, .ph = .36f), .gx = .3f, .gy = -.85f, .head_roll = .1f, .lid_asym = .1f,
                         .look_rate = .3f},
    [PIP_AFRAID]      = {"afraid", S(.w = 126, .h = 160, .roll = -.1f, .taper = -.1f, .lid = .08f, .tilt = -.3f, .pw = .18f, .ph = .2f), .gy = .1f,
                         .look_rate = 2.5f, .look_amp = .5f, .tremble = 2.2f},
    [PIP_NERVOUS]     = {"nervous", S(.w = 118, .h = 140, .lid = .06f, .tilt = -.15f, .pw = .3f, .ph = .32f), .look_rate = 4, .look_amp = .7f, .tremble = .8f, .blink = 2.2f},
    [PIP_DESPONDENT]  = {"despondent", S(.w = 108, .h = 114, .roll = -.12f, .lid = .34f, .tilt = -.4f, .pw = .42f, .ph = .46f), .gy = .7f, .head_roll = -.1f,
                         .look_rate = .4f, .look_amp = .4f, .slow = .6f},
    [PIP_LONELY]      = {"lonely", S(.w = 100, .h = 112, .roll = -.08f, .lid = .18f, .tilt = -.25f, .pw = .46f, .ph = .5f), .gx = -.6f, .gy = .5f, .tint = 0xD4DCE8,
                         .look_rate = .4f, .slow = .5f},
    [PIP_GLOOMY]      = {"gloomy", S(.w = 118, .h = 104, .lid = .5f, .tilt = .02f, .pw = .36f, .ph = .38f), .gy = .45f, .tint = 0x9EA3AA, .look_rate = .3f, .slow = .5f,
                         .fx = FX_RAIN},
    [PIP_DULL]        = {"dull", S(.w = 122, .h = 126, .lid = .35f, .pw = .3f, .ph = .32f), .head_roll = .15f, .lid_asym = .1f, .cross = .7f, .look_rate = .3f,
                         .slow = .6f, .blink = .5f},
    [PIP_SHY]         = {"shy", S(.w = 112, .h = 124, .roll = -.06f, .lid = .12f, .tilt = -.15f, .smile = .15f, .pw = .44f, .ph = .46f), .gx = -.7f, .gy = .55f,
                         .head_roll = -.15f, .blush = .9f, .look_rate = .6f, .look_amp = .4f},
    [PIP_SMUG]        = {"smug", S(.w = 124, .h = 104, .lid = .38f, .tilt = -.06f, .smile = .3f, .pw = .36f, .ph = .38f), .gx = .35f, .gy = -.1f, .head_roll = .14f,
                         .lid_asym = .08f, .look_rate = .4f, .slow = .2f},
    [PIP_BORED]       = {"bored", S(.w = 122, .h = 114, .lid = .45f, .tilt = -.04f, .pw = .34f, .ph = .36f), .gx = .5f, .gy = -.5f, .look_rate = .3f, .slow = .5f, .blink = .7f},
    [PIP_SHOCKED]     = {"shocked", S(.w = 138, .h = 172, .taper = -.08f, .pw = .14f, .ph = .15f), .look_rate = .02f, .look_amp = .05f, .tremble = 1, .blink = .05f,
                         .text = "!", .text_color = 0xFFFFFF},
    [PIP_DISMAYED]    = {"dismayed", S(.w = 118, .h = 146, .roll = -.12f, .lid = .12f, .tilt = -.4f, .pw = .3f, .ph = .32f), .gy = .1f, .look_rate = 2.5f,
                         .look_amp = .6f, .tremble = .6f},
    [PIP_PUZZLED]     = {"puzzled", S(.w = 120, .h = 132, .pw = .36f, .ph = .38f), .gx = .3f, .gy = -.3f, .head_roll = -.22f, .lid_asym = .3f, .size_asym = -.15f,
                         .look_rate = .5f, .text = "?", .text_color = 0xFFFFFF},

    [PIP_AMAZED]      = {"amazed", S(.w = 132, .h = 160, .taper = -.06f, .pw = .48f, .ph = .5f, .glint = 1), .gy = -.25f, .look_rate = .5f, .look_amp = .4f},
    /* one brow down, the other eye wide, chin up, looking right at you, and a wink now and then */
    [PIP_CHEEKY]      = {"cheeky", S(.w = 120, .h = 126, .lid = .22f, .tilt = .35f, .smile = .12f, .pw = .36f, .ph = .4f), .gy = -.25f, .head_roll = -.18f,
                         .lid_asym = -.3f, .size_asym = .1f, .look_rate = 1.2f, .look_amp = .3f, .wink = 2.8f},
    [PIP_CONTENT]     = {"content", S(.w = 124, .h = 124, .roll = -.06f, .taper = -.1f, .smile = .72f, .pw = .36f, .ph = .38f), .gy = -.3f, .head_roll = .1f, .look_rate = .3f, .slow = .4f, .blink = .6f},
    [PIP_COMFY]       = {"comfy", S(.w = 124, .h = 118, .lid = .38f, .smile = .2f, .pw = .4f, .ph = .42f), .gy = .1f, .look_rate = .3f, .slow = .6f, .blink = .5f},

    /* looking right at you, the head nods / shakes */
    [PIP_YES]         = {"yes", S(.w = 120, .h = 130, .taper = -.05f, .smile = .25f, .pw = .42f, .ph = .44f, .glint = .4f), .head_roll = .06f,
                         .look_rate = .1f, .look_amp = .1f, .nod = .13f},
    /* eyes squeezed into laughing arcs, a blush, shaking with it */
    [PIP_GIGGLE]      = {"giggly", S(.w = 128, .h = 112, .roll = -.1f, .taper = -.12f, .smile = .9f, .pw = .34f, .ph = .36f), .gy = -.3f,
                         .head_roll = .14f, .blush = .8f, .look_rate = .2f, .tremble = 2.4f, .sway_x = .08f, .blink = .3f},
    [PIP_NO]          = {"no", S(.w = 118, .h = 120, .roll = .04f, .lid = .2f, .tilt = .2f, .pw = .36f, .ph = .4f), .look_rate = .1f, .look_amp = .1f,
                         .wag = .2f},
};
#undef S

static shape_t mood_shape(const mood_def_t *m)
{
    shape_t s = m->s;
    if (!s.w) s.w = 118;
    if (!s.h) s.h = 138;
    if (!s.pw) s.pw = .40f;
    if (!s.ph) s.ph = .44f;
    return s;
}
static float or1(float v) { return v ? v : 1; }

/* Damped spring: zeta < 1 overshoots, which is where the cartoon bounce comes from. */
typedef struct { float x, v; } spring_t;
static void spring(spring_t *s, float to, float stiff, float zeta, float dt)
{
    s->v += ((to - s->x) * stiff - s->v * 2.0f * sqrtf(stiff) * zeta) * dt;
    s->x += s->v * dt;
}

static struct {
    lv_obj_t *canvas, *text;
    lv_draw_buf_t *buf, *back; /* back: a second canvas when the face renders in the background (face_start) */
    face_t rface;              /* the frame being drawn in the background: a snapshot of face */
    face_rect_t front_rects[4], back_rects[4];
    bool pending;
    uint32_t last_swap;
    face_t face;
    imu_t imu;
    int mood, shown;
    /* reaction: a mood shown for a while on top of the base mood */
    int react_mood;
    float react_left, annoy, pet_total, pet_recent;
    const char *react_name;
    bool meet_pending;
    spring_t shape[2][SHAPE_N];
    spring_t open, squash, look_x, look_y, head_yaw, head_pitch, head_roll, dizzy;
    spring_t lift; /* px the face rises to make room: the action panel, a meal */
    spring_t tint[3], blush, tremble, nod, wag;
    const char *text_shown;
    float wink_t, next_wink;
    /* scene effects */
    lv_obj_t *rain_cloud;
    /* the pet behind the face */
    pet_t pet;
    bool auto_mood, bat_charging, no_shakes;
    unsigned feat_off; /* PIP_F_* bits switched off */
    float intro;       /* seconds into waking up after power-on; < 0: done */
    int bat_pct;
    int tz;
    float stroke_t, shakes, last_voice, greet_t;
    float dark_in;  /* > 0: the screen goes dark in this many seconds (lying face down) */
    bool was_dark;
    float dark_since;
    bool dark;      /* the screen is off: nothing to draw */
    float room_db, mic_t, bang_wait, bang_db, last_bang; /* the room's level, and a bang waiting to be sure it is no breath */
    float notes[8];                                      /* when the last notifications came */
    int note_i;
    float sx, sy; /* where the finger went down */
    float glance_x, glance_y, glance_left; /* something on screen worth a look, e.g. a notification */
    void (*on_swipe)(int dir);
    int fx_shown;
    float spawn_t;
    float t, blink_t, next_blink, next_look, tgx, tgy, idle_roll, beat;
    float micro_x, micro_y, next_micro;
    bool touching, petting;
    float fx, fy, path, frame_ms;
    uint32_t last_tick, press_tick, last_draw;
    bool eco;
} s = {.bat_pct = -1, .intro = -1, .last_bang = -10}; /* the battery is unknown until the power chip says */

static float frand(float a, float b) { return a + (b - a) * (float)lv_rand(0, 10000) / 10000.0f; }
static void blink(void) { s.blink_t = 0; }
const char *pip_mood_name(int mood) { return moods[mood].name; }

int pip_find_mood(const char *name)
{
    for (int i = 0; i < PIP_MOOD_COUNT; i++)
        if (!strcmp(moods[i].name, name)) return i;
    return -1;
}

/* what Pip says for a mood, -1 = nothing */
static int mood_voice(int mood)
{
    switch (mood) {
    case PIP_OUCH: return VOICE_POKE;
    case PIP_HAPPY: case PIP_CONTENT: case PIP_CHEEKY: case PIP_YES: return VOICE_HAPPY;
    case PIP_SAD: case PIP_HURT: case PIP_DESPONDENT: case PIP_LONELY: case PIP_GLOOMY: return VOICE_SAD;
    case PIP_ANGRY: case PIP_ANNOYED: case PIP_FURIOUS: case PIP_RAGE: case PIP_BELLIGERENT: case PIP_INDIGNANT: return VOICE_GROWL;
    case PIP_SURPRISED: case PIP_SHOCKED: case PIP_AMAZED: case PIP_AFRAID: case PIP_DISMAYED: return VOICE_OH;
    case PIP_LOVE: return VOICE_LOVE;
    case PIP_GIGGLE: return VOICE_GIGGLE;
    case PIP_NAUSEOUS: return VOICE_BURP;
    case PIP_ASLEEP: case PIP_SLEEPY: case PIP_TIRED: case PIP_EXHAUSTED: return VOICE_YAWN;
    case PIP_DIZZY: case PIP_STONED: return VOICE_DIZZY;
    case PIP_DULL: return VOICE_DERP;
    case PIP_CURIOUS: case PIP_PUZZLED: case PIP_SUSPICIOUS: return VOICE_HM;
    case PIP_SWEARING: return VOICE_CENSOR;
    case PIP_SKEPTICAL: case PIP_CYNICAL: case PIP_DISGUSTED: case PIP_SMUG: case PIP_NO: return VOICE_HMPH;
    }
    return -1;
}

#define FEAT(f) (!(s.feat_off >> (f) & 1))
#define HEARS(f) (FEAT(f) && !s.eco) /* listening for breath or bangs keeps the mic on: off when saving energy */
#define ECO_FRAME_MS 50 /* energy saving: at most 20 frames a second (the face is most of the battery after the panel) */
void pip_eco(bool on) { s.eco = on; }
bool pip_eco_on(void) { return s.eco; }
/* the mic only while the screen is lit: an open mic keeps the I2S, the codecs and the amplifier on and the chip out of
   light sleep (a night like that emptied the battery in 6 h); dark, nobody sees him jump at a bang anyway */
bool pip_mic_wanted(void) { return !s.dark && (HEARS(PIP_F_BLOW) || HEARS(PIP_F_NOISE) || parrot_on()); }
void pip_feature(int f, bool on) { s.feat_off = on ? s.feat_off & ~(1u << f) : s.feat_off | 1u << f; }
bool pip_feature_on(int f) { return FEAT(f); }
void *pip_pet(void) { return &s.pet; }

static bool locked; /* the pocket lock (pip_lock below) */
static void say(int sound)
{
    if (sound < 0 || !FEAT(PIP_F_VOICE) || locked) return;
    if (parrot_on()) return; /* the parrot listens: any sound of his own would be heard as a phrase and parroted back, forever */
    voice_say(sound);
    s.last_voice = s.t;
}

static void react(int mood, float secs, const char *name)
{
    bool fresh = mood != s.react_mood || name != s.react_name;
    s.react_mood = mood;
    s.react_left = secs;
    s.react_name = name;
    if (!fresh) return; /* petting refreshes the same reaction every frame */
    static const struct { const char *name; int sound; } said[] = {
        {"yum", VOICE_NOM}, {"charging", VOICE_NOM}, {"blown", VOICE_OH}, {"too full", VOICE_BURP}, {"dislikes you", VOICE_HMPH}, {"time's up", VOICE_ALARM},
        {"fed up", VOICE_GROWL}, {"pet", VOICE_PURR}, {"meet", VOICE_HM}, {"face down", VOICE_YAWN}, {"won", VOICE_HAPPY}, {"lost", VOICE_SAD},
        {"hello", -1}, /* he answers in words over his eyes, silently */
    };
    for (unsigned i = 0; i < sizeof said / sizeof said[0]; i++)
        if (!strcmp(name, said[i].name)) { say(said[i].sound); return; }
    say(mood_voice(mood));
}

void pip_react(int mood, float secs, const char *name) { react(mood, secs, name); }
void pip_on_swipe(void (*cb)(int dir)) { s.on_swipe = cb; }

void pip_set_mood(int mood)
{
    s.mood = (mood % PIP_MOOD_COUNT + PIP_MOOD_COUNT) % PIP_MOOD_COUNT;
    s.auto_mood = false;
    say(mood_voice(s.mood)); /* picked by hand: he says it */
}

void pip_auto(bool on) { s.auto_mood = on; }

void pip_time(int64_t now, int tz_min)
{
    s.tz = tz_min;
    if (s.pet.version != PET_VERSION) pet_init(&s.pet, now, tz_min, lv_rand(1, 0x7FFFFFFF));
    if (FEAT(PIP_F_TIME)) pet_update(&s.pet, now, tz_min);
    if (s.pet.asleep && s.pet.bedded && !s.imu.face_down && s.pet.energy >= 0.97f) { /* tucked in by a palm and slept his
        fill: up by himself in the daytime (lying face down he waits to be turned over) */
        int hour = pet_hour(now, tz_min);
        if (hour >= 7 && hour < 23) s.pet.asleep = s.pet.bedded = false;
    }
    else s.pet.last = now; /* time stands still for him: nothing drops while filming */
    bool bat = FEAT(PIP_F_BATTERY), charging = bat && s.bat_charging; /* what the mood tree reads of the battery */
    if (charging && !s.pet.charging) s.pet.charge_since = s.pet.last;
    s.pet.charging = charging, s.pet.bat = (int8_t)(bat ? s.bat_pct : -1);
    if (s.auto_mood) s.mood = pet_settle(&s.pet, tz_min);
}

/* the battery is his dinner: plugged in he cheers up and eats, a little every reading, until the charger goes */
void pip_shake_ok(bool ok) { s.no_shakes = !ok; }
void pip_wake_up(void) { s.intro = 0, s.open.x = 0, s.open.v = 0; }

void pip_battery(int pct, bool charging)
{
    if (charging && !s.bat_charging && s.bat_pct >= 0 && FEAT(PIP_F_BATTERY)) react(PIP_HAPPY, 4.0f, "charging");
    if (charging && FEAT(PIP_F_BATTERY)) s.pet.food = fminf(1, s.pet.food + 0.005f);
    s.bat_pct = pct, s.bat_charging = charging;
}

static void meal_start(float x, float y);
void pip_action(int act)
{
    if (act == PIP_ACT_FEED) { meal_start(SCR / 2, SCR + 60); return; } /* the food comes up from below and he eats it */
    int r = pet_event(&s.pet, PET_PLAY);
    if (r >= 0) react(r, 2.0f, r == PIP_NO ? "worn out" : "play");
}

void pip_game(int result)
{
    static const struct { int ev; const char *name; } g[] = {{PET_WIN, "won"}, {PET_LOSE, "lost"}, {PET_RECORD, "record"}};
    react(pet_event(&s.pet, g[result].ev), 2.5f, g[result].name);
}

void pip_phone(int what)
{
    static const struct { int mood; const char *name; } r[] = {
        {PIP_YES, "answered"}, {PIP_NO, "declined"}, {PIP_PUZZLED, "missed call"}, {PIP_YES, "paired"}};
    if (!s.pet.asleep) react(r[what].mood, 2.5f, r[what].name);
}

/* a pile of notifications at once dismays him; one by one they are just a glance */
static void light_up(void);
void pip_wake(void) { light_up(); } /* something to look at came: a notification, a call */

void pip_note(void)
{
    light_up();
    s.notes[s.note_i++ % 8] = s.t;
    int n = 0;
    for (int i = 0; i < 8; i++) n += s.notes[i] > 0 && s.t - s.notes[i] < pet_tune.flood_s;
    if (n < pet_tune.flood_n || s.pet.asleep) return;
    react(pet_event(&s.pet, PET_FLOOD), 3.0f, "flood");
    memset(s.notes, 0, sizeof s.notes);
}

/* lying face down the screen goes dark a second after he falls asleep; turned over, or a button, wakes it */
#define DARK_AFTER_S 1.0f
#define DARK_AGAIN_S 5.0f /* woken by a button while still face down: dark again after this */
bool pip_display_on(void) { return !s.dark; }

/* Power: left alone for a while (no touch, no button, not picked up, nothing from the phone) the screen dims, then goes
   dark and the face stops drawing - the face and the panel are most of the battery. A touch, a button, picking him up
   (turned more than 25 degrees from how he lay) or a notification wakes him. Apps that are there to be looked at
   (the badge, a QR code, the torch...) hold him awake while open. */
#define DIM_BEFORE_S 5.0f
static struct {
    int after;      /* seconds to sleep, 0 = never */
    float idle, lp[3], g[3];
    bool dozed, dim, hold;
} pw = {.after = 30};
void pip_power(int seconds) { pw.after = seconds < 0 ? 0 : seconds, pw.idle = 0; }
int pip_power_after(void) { return pw.after; }
void pip_hold_awake(bool on) { pw.hold = on; }
int pip_display_level(void) { return s.dark ? 0 : pw.dim ? 25 : 100; }

/* The pocket lock: the bottom button on his face turns the screen off like a phone's, and nothing but that button
   turns it on again - no touch, no lifting him, no turning him over, no notification; no sound, no mic. He lives on
   meanwhile (needs, the clock) and counts the steps. */
bool pip_locked(void) { return locked; }

static void light_up(void)
{
    if (locked) return;
    pw.idle = 0, pw.dozed = pw.dim = false;
    s.dark = false;
    s.dark_in = s.imu.face_down && FEAT(PIP_F_FACEDOWN) ? DARK_AGAIN_S : 0;
}

void pip_seen(void)
{
    light_up();
    if (s.pet.asleep && s.pet.bedded && !s.imu.face_down && !locked) { /* tucked in (a palm): a button or a touch wakes him */
        int r = pet_event(&s.pet, PET_WAKE); /* grumpy if he has not slept enough */
        react(r >= 0 ? r : PIP_SURPRISED, 2.5f, "woken up");
        blink();
        s.greet_t = 1.2f; /* the touch that woke him is not a poke too */
        return;
    }
    int r = pet_event(&s.pet, PET_SEEN); /* back after hours alone: glad, or sulking if he felt left */
    if (r >= 0) react(r, 3.0f, r == PIP_HURT ? "sulks" : "glad you're back"), s.greet_t = 1.2f;
}

const void *pip_pet_state(size_t *size)
{
    *size = sizeof s.pet;
    return &s.pet;
}

bool pip_pet_restore(const void *data, size_t size)
{
    const pet_t *p = data;
    if (size > sizeof *p || size < offsetof(pet_t, dirt) || p->version != PET_VERSION) return false;
    memset(&s.pet, 0, sizeof s.pet);
    memcpy(&s.pet, p, size); /* saved by an older build: what was added since (at the end) starts at 0 */
    pet_peckish(&s.pet); /* switched off and on again: room for a snack */
    return true;
}

static void meet(void)
{
    react(PIP_CURIOUS, 1.4f, "meet");
    s.meet_pending = true;
}

static void poke(void)
{
    blink();
    if (s.pet.asleep) { /* woken up: grumpy unless he has slept enough */
        int r = pet_event(&s.pet, PET_WAKE);
        react(r, 2.5f, "woken up");
        return;
    }
    if (s.greet_t > 0) return; /* the touch that brought him back is not a poke */
    pet_event(&s.pet, PET_POKE);
    if ((s.annoy += 1) >= 2.5f) { /* about three pokes in a row; keep at it and he goes furious, red, swearing */
        int r = pet_event(&s.pet, PET_FED_UP);
        react(r, r == PIP_SWEARING ? 4.0f : 2.5f, "fed up");
        s.annoy = 0;
    } else {
        react(PIP_OUCH, 0.45f, "poke");
    }
}

void pip_meet(void) { meet(); }

void pip_lock(void)
{
    pip_panel_close();
    pip_mode_close();
    locked = true;
    s.dark = true, s.dark_in = 0, pw.dozed = true, pw.dim = false;
    s.touching = false;
    voice_mute(true);
}

void pip_unlock(void)
{
    if (!locked) return;
    locked = false;
    voice_mute(false);
    pip_seen(); /* lit, and glad to see you */
}

void pip_button(int id)
{
    if (id == PIP_BTN_PWR) meet();
    else blink(); /* BOOT: free for now */
}

void pip_key(char k)
{
    static const char keys[] = "1234567890-=";
    for (int i = 0; i < (int)sizeof keys - 1 && i < PIP_MOOD_COUNT; i++)
        if (k == keys[i]) { pip_set_mood(i); s.react_mood = -1; }
    if (k == ' ') { pip_set_mood(s.mood + 1); s.react_mood = -1; }
    if (k == 'b') blink();
    if (k == 'm') meet();
}

void pip_imu(float ax, float ay, float az, float dt)
{
    int ev = imu_feed(&s.imu, ax, ay, az, dt);
    /* picked up? gravity, smoothed, against how he lay when he dozed off */
    float k = fminf(1, dt * 5);
    pw.lp[0] += (ax - pw.lp[0]) * k, pw.lp[1] += (ay - pw.lp[1]) * k, pw.lp[2] += (az - pw.lp[2]) * k;
    if (locked) { /* in the pocket: steps count, nothing else reaches him */
        if (ev & IMU_STEP) pet_event(&s.pet, PET_STEP);
        return;
    }
    if (s.imu.energy > 0.35f) pw.idle = 0; /* handled, not just carried */
    if (pw.dozed) {
        float d = pw.lp[0] * pw.g[0] + pw.lp[1] * pw.g[1] + pw.lp[2] * pw.g[2];
        float n = sqrtf((pw.lp[0] * pw.lp[0] + pw.lp[1] * pw.lp[1] + pw.lp[2] * pw.lp[2]) * (pw.g[0] * pw.g[0] + pw.g[1] * pw.g[1] + pw.g[2] * pw.g[2]));
        if (n > 0.1f && d / n < 0.906f) light_up(); /* turned more than 25 degrees */
    }
    if (!FEAT(PIP_F_FACEDOWN)) ev &= ~(IMU_FACE_DOWN | IMU_FACE_UP);
    if (ev & IMU_FACE_DOWN) { react(PIP_ASLEEP, INFINITY, "face down"); pet_event(&s.pet, PET_SLEEP); s.dark_in = DARK_AFTER_S; }
    if (ev & IMU_FACE_UP) {
        s.dark = false, s.dark_in = 0;
        int r = pet_event(&s.pet, PET_WAKE);
        react(r >= 0 ? r : PIP_SURPRISED, 1.5f, "woke up");
        blink();
    }
    if ((ev & IMU_UPSIDE) && !s.pet.asleep) react(PIP_PUZZLED, INFINITY, "upside down"); /* the world turned over */
    if ((ev & IMU_UPRIGHT) && s.react_mood >= 0 && !strcmp(s.react_name, "upside down")) s.react_left = 0;
    if ((ev & IMU_FALL) && !s.pet.asleep) { pet_event(&s.pet, PET_FRIGHT); react(PIP_SHOCKED, 2.0f, "dropped"); }
    if ((ev & IMU_SHAKE) && !s.imu.face_down && !s.no_shakes && FEAT(PIP_F_SHAKE)) {
        pet_event(&s.pet, PET_SHAKE);
        if ((s.shakes += 1) >= 2.5f) { react(PIP_DULL, 40, "shaken silly"); s.shakes = 0; } /* about three in a row */
        else react(PIP_DIZZY, 3.0f, "dizzy");
    }
    if (ev & IMU_STEP) pet_event(&s.pet, PET_STEP);
}

void pip_get_info(pip_info_t *o)
{
    *o = (pip_info_t){moods[s.shown].name, s.react_mood >= 0 ? s.react_name : "", (int)s.pet.steps_today,
                      s.imu.tilt_x, s.imu.tilt_y, s.imu.energy, s.imu.face_down, s.frame_ms,
                      s.pet.food, s.pet.energy, s.pet.fun, s.pet.love, s.pet.walk, s.pet.day_mood,
                      s.pet.asleep, s.auto_mood, pet_hour(s.pet.last, s.tz)};
}

/* ---------- scene effects: particles and sprites drawn over the face ---------- */
typedef struct { lv_obj_t *o; float x, y, vx, vy, life, max; } part_t;
#define N_SWEAR 2
#define N_DROPS 28
static part_t swear[N_SWEAR], drops[N_DROPS];

static part_t *free_part(part_t *pool, int n)
{
    for (int i = 0; i < n; i++)
        if (pool[i].life <= 0) return &pool[i];
    return NULL;
}

static void launch(part_t *p, float x, float y, float vx, float vy, float life)
{
    *p = (part_t){p->o, x, y, vx, vy, life, life};
    lv_obj_remove_flag(p->o, LV_OBJ_FLAG_HIDDEN);
}

/* move and fade (no shrinking: a scaled object is drawn through a layer, slow on the board) */
static void animate(part_t *pool, int n, float dt)
{
    for (int i = 0; i < n; i++) {
        part_t *p = &pool[i];
        if (p->life <= 0) continue;
        if ((p->life -= dt) <= 0) { lv_obj_add_flag(p->o, LV_OBJ_FLAG_HIDDEN); continue; }
        p->x += p->vx * dt;
        p->y += p->vy * dt;
        float k = p->life / p->max, age = p->max - p->life;
        float opa = fminf(1, age / 0.12f) * fminf(1, k / 0.4f);
        lv_obj_set_style_opa(p->o, (lv_opa_t)(opa * 255), 0);
        lv_obj_set_pos(p->o, (int32_t)p->x - lv_obj_get_width(p->o) / 2, (int32_t)p->y - lv_obj_get_height(p->o) / 2);
    }
}

static lv_obj_t *sprite(lv_obj_t *parent, int w, int h, void (*draw)(uint32_t *, int, int))
{
    lv_draw_buf_t *b = lv_draw_buf_create(w, h, LV_COLOR_FORMAT_ARGB8888, 0);
    LV_ASSERT_MALLOC(b);
    draw((uint32_t *)b->data, w, h);
    lv_obj_t *img = lv_image_create(parent);
    lv_image_set_src(img, b);
    lv_obj_add_flag(img, LV_OBJ_FLAG_HIDDEN);
    return img;
}

static void effects(int fx, float dt)
{
    if (fx != s.fx_shown) {
        lv_obj_set_flag(s.rain_cloud, LV_OBJ_FLAG_HIDDEN, fx != FX_RAIN);
        s.fx_shown = fx, s.spawn_t = 0;
    }
    s.spawn_t -= dt;
    part_t *p;
    if (fx == FX_SWEAR && s.spawn_t <= 0 && (p = free_part(swear, N_SWEAR))) {
        /* grawlix out of where a mouth would be, drifting up and away */
        static const char glyphs[] = "%$#@!&*";
        static const uint32_t colors[] = {0xFF4A3A, 0xFFD23A, 0xFFFFFF, 0xFF8A2A};
        char t[2] = {glyphs[lv_rand(0, sizeof glyphs - 2)], 0};
        lv_label_set_text(p->o, t);
        lv_obj_set_style_text_color(p->o, lv_color_hex(colors[lv_rand(0, 3)]), 0);
        launch(p, SCR / 2 + frand(-35, 35), 372, frand(-55, 55), frand(-130, -90), frand(1.2f, 1.7f));
        s.spawn_t = 5.0f; /* one curse at a time, with its beep */
        if (s.t - s.last_voice > 1) say(VOICE_CENSOR);
    }
    if (fx == FX_RAIN && s.spawn_t <= 0 && (p = free_part(drops, N_DROPS))) {
        float cx = lv_obj_get_x(s.rain_cloud);
        launch(p, cx + frand(30, 140), 92, -25, frand(300, 360), 1.0f);
        s.spawn_t = frand(0.03f, 0.08f);
    }
    animate(swear, N_SWEAR, dt);
    animate(drops, N_DROPS, dt);
    lv_obj_set_pos(s.rain_cloud, SCR / 2 - 85 + (int32_t)(sinf(s.t * 0.7f) * 10), 26); /* the cloud drifts a little */
}

/* ---------- the action panel: hold the face still, round buttons come up under the eyes ---------- */
#define HOLD_MS 650        /* a still finger this long on the face opens it */
#define PANEL_R 160        /* the buttons sit on a half circle round the middle, along the bottom of the round glass */
#define PANEL_STEP (N_ACTS > 1 ? fminf(60.0f, 150.0f / (N_ACTS - 1)) : 0) /* degrees between buttons, centred straight down */
#define PANEL_Y (SCR / 2 + PANEL_R) /* where he looks while it is open */
#define BTN_D 72
#define BTN_ICON 48
#define PANEL_IDLE_S 8.0f  /* left alone, it goes */
#define LIFT 62.0f         /* the face rises this much to make room for it, and for a meal */

static int food_offered = -1; /* the panel's offer, eaten when its button is pressed */
static int food_pick(void);
static void icon_food(uint32_t *px, int w, int h) { doodle_food(food_offered, px, w, h, NULL, 0, 1); } /* what he will get */
static void tickle_start(float x, float y);
static int beg_wants(void);
static bool beg_on(void);
static void parrot_enter(float x, float y);
static void icon_parrot(uint32_t *px, int w, int h) /* a pink microphone */
{
    static uint8_t a8[64 * 64];
    if (w > 64 || h > 64) return;
    doodle_glyph(GLYPH_MIC, a8, w, w);
    for (int i = 0; i < w * h; i++) {
        float y = (float)(i / w) / h; /* pink at the top to violet below */
        uint32_t r = (uint32_t)(255 - 60 * y), g = (uint32_t)(130 - 50 * y), b = (uint32_t)(220 + 30 * y);
        px[i] = (uint32_t)a8[i] << 24 | r << 16 | g << 8 | b;
    }
}

/* what the panel offers, a round button each: one line here is one more button */
static const struct {
    const char *name;
    void (*icon)(uint32_t *px, int w, int h);
    uint32_t disc;
    void (*run)(float x, float y); /* x, y: where its button was */
    bool fresh;                    /* its icon changes: drawn at each opening */
} acts[] = {
    {"Покормить", icon_food, 0x2E241C, meal_start, true},
    {"Щекотать", doodle_feather, 0x2A2440, tickle_start, false},
    {"Повторюшка", icon_parrot, 0x3A1E36, parrot_enter, false},
};
#define N_ACTS (int)(sizeof acts / sizeof acts[0])

static struct {
    lv_obj_t *root; /* a full-screen catcher: a press outside the buttons closes it */
    lv_obj_t *btn[N_ACTS];
    lv_draw_buf_t *icons[N_ACTS]; /* drawn once */
    float idle;
} pnl;

bool pip_panel_shown(void) { return pnl.root != NULL; }
bool pip_panel_close(void)
{
    if (!pnl.root) return false;
    lv_obj_delete_async(pnl.root); /* maybe from one of its own events */
    pnl.root = NULL;
    return true;
}

static void panel_outside(lv_event_t *e) { (void)e; pip_panel_close(); }
static float panel_angle(int i) { return (90 - (i - (N_ACTS - 1) / 2.0f) * PANEL_STEP) * 3.14159f / 180; } /* 0 = right, y down; the first on the left */
static void panel_pick(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    float a = panel_angle(i);
    pip_panel_close();
    acts[i].run(SCR / 2 + cosf(a) * PANEL_R, SCR / 2 + sinf(a) * PANEL_R);
}
static void slide(void *o, int32_t v) /* out from under the rim, along the radius */
{
    float a = panel_angle((int)(intptr_t)lv_obj_get_user_data(o));
    lv_obj_set_style_translate_x(o, (int32_t)(cosf(a) * v), 0);
    lv_obj_set_style_translate_y(o, (int32_t)(sinf(a) * v), 0);
}

static void panel_open(void)
{
    if (pnl.root) return;
    food_offered = beg_wants(); /* what he is asking for, or a surprise each time */
    lv_obj_t *r = pnl.root = lv_obj_create(lv_obj_get_parent(s.canvas)); /* built anew each time: the theme may have changed */
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, SCR, SCR);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(r, panel_outside, LV_EVENT_PRESSED, NULL);
    lv_obj_t *track = lv_arc_create(r); /* the half circle the buttons sit on, faint, along the bottom of the glass */
    lv_obj_remove_style_all(track);
    lv_obj_set_size(track, 2 * PANEL_R, 2 * PANEL_R);
    lv_obj_center(track);
    int half = (int)((N_ACTS - 1) * PANEL_STEP / 2 + 28); /* a little past the outer buttons */
    lv_arc_set_bg_angles(track, 90 - half, 90 + half);
    lv_obj_set_style_arc_width(track, 3, LV_PART_MAIN);
    lv_obj_set_style_arc_color(track, lv_color_hex(0x343434), LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(track, true, LV_PART_MAIN);
    lv_obj_set_style_arc_opa(track, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_remove_flag(track, LV_OBJ_FLAG_CLICKABLE);
    for (int i = 0; i < N_ACTS; i++) {
        float ang = panel_angle(i);
        int cx = (int)lroundf(SCR / 2 + cosf(ang) * PANEL_R), cy = (int)lroundf(SCR / 2 + sinf(ang) * PANEL_R);
        lv_obj_t *b = pnl.btn[i] = lv_obj_create(r);
        lv_obj_remove_style_all(b);
        lv_obj_set_user_data(b, (void *)(intptr_t)i);
        lv_obj_set_size(b, BTN_D, BTN_D);
        lv_obj_set_pos(b, cx - BTN_D / 2, cy - BTN_D / 2);
        lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(acts[i].disc), 0);
        lv_obj_set_style_bg_color(b, lv_color_lighten(lv_color_hex(acts[i].disc), 60), LV_STATE_PRESSED);
        lv_obj_set_style_border_width(b, 2, 0);
        lv_obj_set_style_border_color(b, lv_color_lighten(lv_color_hex(acts[i].disc), 50), 0);
        lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(b, panel_pick, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        bool made = pnl.icons[i] != NULL;
        if (!made) pnl.icons[i] = lv_draw_buf_create(BTN_ICON, BTN_ICON, LV_COLOR_FORMAT_ARGB8888, 0);
        if (pnl.icons[i] && (!made || acts[i].fresh)) acts[i].icon((uint32_t *)pnl.icons[i]->data, BTN_ICON, BTN_ICON);
        lv_obj_t *img = lv_image_create(b);
        lv_image_set_src(img, pnl.icons[i]);
        lv_obj_remove_flag(img, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_center(img);
        lv_obj_t *rise[1] = {b}; /* it comes up from below; no caption: the icon says it */
        for (int k = 0; k < 1; k++) {
            lv_anim_t a;
            lv_anim_init(&a);
            lv_anim_set_var(&a, rise[k]);
            lv_anim_set_exec_cb(&a, slide);
            lv_anim_set_values(&a, 70, 0);
            lv_anim_set_duration(&a, 240);
            lv_anim_set_delay(&a, (uint32_t)(i * 40));
            lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
            lv_anim_start(&a);
            slide(rise[k], 70);
        }
    }
    pnl.idle = 0;
    s.squash.v -= 2.5f; /* a little hop */
    voice_say(VOICE_TICK);
}

static void panel_tick(float dt)
{
    if (!pnl.root) return;
    if ((pnl.idle += dt) > PANEL_IDLE_S || s.dark || lv_obj_get_screen(s.canvas) != lv_screen_active()) { pip_panel_close(); return; }
    s.glance_x = SCR / 2, s.glance_y = PANEL_Y, s.glance_left = 0.3f; /* he looks at what he is offered */
}

/* ---------- a word over his eyes ("спасибо!", "Привет!"): fades in, floats up a little, fades out ---------- */
static struct {
    lv_obj_t *o;
    float age, secs;
} cap;

static void caption(const char *text, uint32_t color, float secs)
{
    if (!cap.o) {
        cap.o = lv_label_create(lv_obj_get_parent(s.canvas));
        lv_obj_remove_flag(cap.o, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_width(cap.o, 300); /* centred lines in a fixed box: a content-sized label kept the first line's width */
        lv_label_set_long_mode(cap.o, LV_LABEL_LONG_MODE_WRAP);
    }
    lv_obj_set_style_text_font(cap.o, th->body, 0); /* the theme's font: it has the Cyrillic */
    lv_obj_set_style_text_color(cap.o, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(cap.o, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(cap.o, text);
    lv_obj_move_foreground(cap.o);
    lv_obj_remove_flag(cap.o, LV_OBJ_FLAG_HIDDEN);
    cap.age = 0, cap.secs = secs;
}

static void caption_tick(float dt)
{
    if (!cap.o || cap.secs <= 0) return;
    float age = cap.age += dt, left = cap.secs - age;
    int lines = 1;
    for (const char *c = lv_label_get_text(cap.o); *c; c++) lines += *c == '\n';
    int top = lines > 1 ? 30 : 62; /* two lines start higher, over his head */
    float u = fminf(1, age / 0.25f) * fminf(1, left / 0.5f);
    lv_obj_set_style_opa(cap.o, (lv_opa_t)(fmaxf(0, u) * 255), 0);
    lv_obj_set_pos(cap.o, (SCR - 300) / 2, top + (int)(sinf(age * 6) * 4) - (int)(age * 6)); /* the box is 300 wide */
    if (left <= 0 || s.dark) cap.secs = 0, lv_obj_add_flag(cap.o, LV_OBJ_FLAG_HIDDEN);
}

/* someone said «Привет» (the board's speech recognition, firmware/main/hello.c): he waves his hand at you, hops, and
   «Привет, привет!» floats over his head; no sound */
#define WAVE_PX 112         /* hand_art_size: an open white glove, a right hand seen palm on */
#define WAVE_DX 100         /* the cuff this far from the middle, low under his eye */
#define WAVE_Y 430
#define WAVE_IN 0.35f
#define WAVE_S 2.4f         /* waving */
#define WAVE_OUT 0.35f
#define WAVE_HANDS 1        /* he waves his right hand (the viewer's left); 2 adds the left, the same picture mirrored */
static struct {
    lv_obj_t *img[2];       /* [0] his right hand (the viewer's left), [1] his left: the same picture, mirrored */
    bool on, up;            /* up: «руки вверх!» - both hands up and shaking, not a wave */
    float t;
} wv;

static bool hands_make(int n)
{
    for (int i = 0; i < n; i++) {
        if (wv.img[i]) continue;
        lv_draw_buf_t *b = lv_draw_buf_create(WAVE_PX, WAVE_PX, LV_COLOR_FORMAT_ARGB8888, 0);
        if (!b) return false;
        for (int y = 0; y < WAVE_PX; y++)
            for (int x = 0; x < WAVE_PX; x++)
                memcpy(b->data + y * b->header.stride + x * 4, hand_art + (y * hand_art_size + (i ? WAVE_PX - 1 - x : x)) * 4, 4);
        wv.img[i] = lv_image_create(lv_obj_get_parent(s.canvas));
        lv_image_set_src(wv.img[i], b);
        lv_obj_remove_flag(wv.img[i], LV_OBJ_FLAG_CLICKABLE);
        int wrist = WAVE_PX * 56 / 100; /* the cuff sits a little right of the middle in the picture */
        lv_image_set_pivot(wv.img[i], i ? WAVE_PX - wrist : wrist, WAVE_PX - 4); /* they swing at the wrist */
    }
    for (int i = 0; i < 2; i++)
        if (wv.img[i]) lv_obj_add_flag(wv.img[i], LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < n; i++) lv_obj_move_foreground(wv.img[i]), lv_obj_remove_flag(wv.img[i], LV_OBJ_FLAG_HIDDEN);
    return true;
}

static void wave_start(void)
{
    if (!hands_make(WAVE_HANDS)) return;
    wv.on = true, wv.up = false, wv.t = 0;
}

#define UP_S 3.6f           /* «руки вверх»: this long with his hands up, shaking */
#define UP_DX 128

static void hands_up_tick(float t)
{
    float end = WAVE_IN + UP_S + WAVE_OUT;
    float in = fminf(1, t / 0.18f), out = fminf(1, (end - t) / WAVE_OUT), e = 1 - (1 - in) * (1 - in); /* up at once: a fright */
    float rise = (1 - e) * 150 + (1 - out) * 80;
    for (int i = 0; i < 2; i++) {
        float side = i ? 1 : -1;
        float shake = sinf(t * 55 + i * 1.7f) * 3.5f + sinf(t * 31 + i) * 2; /* px: trembling */
        lv_image_set_rotation(wv.img[i], (int32_t)(side * (10 + sinf(t * 47 + i * 2) * 3) * 10)); /* palms up, a little out */
        lv_obj_set_pos(wv.img[i], (int32_t)(SCR / 2 + side * UP_DX + shake) - WAVE_PX / 2,
                       WAVE_Y - WAVE_PX + (int32_t)(rise + sinf(t * 43 + i) * 2.5f));
        lv_obj_set_style_opa(wv.img[i], (lv_opa_t)(fminf(in, out) * 255), 0);
    }
    s.glance_x = SCR / 2 + sinf(t * 9) * 40, s.glance_y = SCR / 2, s.glance_left = 0.2f; /* eyes darting */
}

static void wave_tick(float dt)
{
    if (!wv.on) return;
    float t = wv.t += dt, end = WAVE_IN + (wv.up ? UP_S : WAVE_S) + WAVE_OUT;
    if (t >= end || s.dark) {
        wv.on = false;
        for (int i = 0; i < 2; i++)
            if (wv.img[i]) lv_obj_add_flag(wv.img[i], LV_OBJ_FLAG_HIDDEN);
        return;
    }
    if (wv.up) { hands_up_tick(t); return; }
    float in = fminf(1, t / WAVE_IN), out = fminf(1, (end - t) / WAVE_OUT), e = 1 - (1 - in) * (1 - in);
    float rise = (1 - e) * 130 + (1 - out) * 70;                    /* up from under the rim, and back down */
    float swing = t > WAVE_IN ? sinf((t - WAVE_IN) * 2 * 3.14159f * 1.8f) * 22 : 0; /* degrees, ~2 waves a second */
    for (int i = 0; i < WAVE_HANDS; i++) {
        float side = i ? 1 : -1; /* mirrored: they swing out and in together */
        lv_image_set_rotation(wv.img[i], (int32_t)(side * (swing + 8) * 10));
        lv_obj_set_pos(wv.img[i], (int32_t)(SCR / 2 + side * WAVE_DX) - WAVE_PX / 2, WAVE_Y - WAVE_PX + (int32_t)rise);
        lv_obj_set_style_opa(wv.img[i], (lv_opa_t)(fminf(in, out) * 255), 0);
    }
    s.glance_x = SCR / 2, s.glance_y = SCR / 2 + 20, s.glance_left = 0.2f; /* he looks at you */
    if (t > WAVE_IN + 0.5f && t < WAVE_IN + 0.55f) s.squash.v -= 3.5f, s.head_pitch.v -= 1; /* a second hop */
}

void pip_hello(void)
{
    light_up();
    pet_event(&s.pet, PET_STROKE); /* being greeted is a little love; it makes up a sulk too */
    react(PIP_HAPPY, WAVE_IN + WAVE_S + WAVE_OUT, "hello");
    s.squash.v -= 5, s.head_pitch.v -= 1.2f;
    wave_start();
    caption("Привет,\nпривет!", 0xFFFFFF, WAVE_IN + WAVE_S + WAVE_OUT); /* two lines: one is wider than the top of the round screen */
}

/* ---------- the meal: two white gloves (nobody in them) bring a cookie under his eyes and he munches it, bite by
   bite, crunching, crumbs flying; the first cookies after going hungry make him grateful: hearts, a hop, "спасибо!" ---------- */
#define COOKIE 110         /* px */
#define MEAL_Y 350         /* where he eats it */
#define MEAL_ARRIVE 0.6f   /* s to fly in */
#define BITE_EVERY 0.62f   /* a crunch, then he chews (VOICE_NOM) */
#define CHEW_AFTER 0.3f
#define MEAL_BITES 4       /* three bites out of it, the fourth takes what is left */
#define N_CRUMBS 18
#define GLOVE 80           /* px, each glove holds the cookie by its side (glove_art_size) */
#define GRIP 28            /* glove centre past the food's edge (px): the fingertips (GLOVE/2 on) come 12 px over it */
#define GLOVE_DY 6
#define GLOVES_GO 0.55f    /* s for the empty gloves to drift off */
#define N_HEARTS 10
#define HEART 30
#define THANKS_S 3.2f      /* the grateful ending */
/* the bites in cookie units (100 across, centred), from the top: the right, the left, the middle; three circles each
   make the teeth marks */
static const float BITES[3][3][3] = {
    {{22, -34, 18}, {37, -16, 14}, {7, -41, 14}},
    {{-22, -34, 18}, {-37, -16, 14}, {-7, -41, 14}},
    {{0, -29, 22}, {-11.5f, -28, 14}, {11.5f, -28, 14}},
};
/* what each food is like to eat: its bite and chewing sounds, how wide it is where the gloves hold it (units), what flies
   off a bite (round = drops) */
static const struct {
    const char *name;
    int bite, chew;
    float half;
    uint32_t bits[4];
    bool drops;
} FOODS[FOOD_COUNT] = {
    [FOOD_COOKIE] = {"cookie", VOICE_CRUNCH, VOICE_NOM, 47, {0xC4843F, 0xE7B36A, 0x9A5A26, 0x4A2A17}},
    [FOOD_STRAWBERRY] = {"strawberry", VOICE_SQUISH, VOICE_NOM, 33, {0xE8283C, 0xFF6070, 0xFFC4CC, 0xC8102E}, true},
    [FOOD_WATERMELON] = {"watermelon", VOICE_SQUISH, VOICE_NOM, 34, {0xFF5060, 0xE8283C, 0x2A1A14, 0xFF7070}, true},
    [FOOD_DONUT] = {"donut", VOICE_MUNCH, VOICE_NOM, 44, {0xF7DDB0, 0xFFE066, 0x64B5F6, 0xF06292}},
    [FOOD_APPLE] = {"apple", VOICE_CRUNCH, VOICE_NOM, 45, {0xFFF1C1, 0xF5E0A0, 0xFFF8DC, 0xE53935}},
    [FOOD_JUICE] = {"juice", VOICE_SLURP, -1, 31, {0xFFB74D, 0xF57C00, 0xFFD699, 0xFFB74D}, true}, /* sipped, not bitten */
};
static int food_forced = -1, food_last = -1;
void pip_food(int food) { food_forced = food >= 0 && food < FOOD_COUNT ? food : -1; }
static int food_pick(void) /* a different one each time, unless one is forced */
{
    static int offered = -1;
    if (food_forced >= 0) return food_forced;
    int f;
    do f = (int)lv_rand(0, FOOD_COUNT - 1);
    while (f == food_last || f == offered); /* not what he just ate, nor what was just offered */
    return offered = f;
}

static struct {
    bool on;
    int result;    /* what the pet made of it: content, nauseous (stuffed) or disgusted (refuses) */
    bool grateful; /* hungry before it: the food is a big deal */
    int food, bites, hops;
    float carry;   /* the empty glass goes away with the gloves: px down */
    float t, x0, y0, x, y, vx, vy, kick, chew;
    float gone;    /* s since the gloves let go, < 0 while they hold it */
    float thanks;  /* s left of the grateful ending */
    lv_obj_t *img, *glove[2];
    lv_draw_buf_t *buf;
    part_t crumbs[N_CRUMBS], hearts[N_HEARTS];
} ml;

static void meal_draw(void)
{
    float b[9][3], k = COOKIE / 100.0f;
    int n = 0;
    for (int i = 0; i < ml.bites && i < 3; i++)
        for (int j = 0; j < 3; j++, n++)
            b[n][0] = COOKIE / 2 + BITES[i][j][0] * k, b[n][1] = COOKIE / 2 + BITES[i][j][1] * k, b[n][2] = BITES[i][j][2] * k;
    float level = 1 - fminf(1, ml.bites / (float)MEAL_BITES) * 1.05f; /* the juice: sip by sip */
    doodle_food(ml.food, (uint32_t *)ml.buf->data, COOKIE, COOKIE, b, n, fmaxf(0, level));
    lv_obj_invalidate(ml.img);
}

static void crumbs(int n, float x, float y)
{
    for (int i = 0; i < n; i++) {
        part_t *p = free_part(ml.crumbs, N_CRUMBS);
        if (!p) return;
        int size = (int)lv_rand(4, 9);
        lv_obj_set_size(p->o, size, size - (int)lv_rand(0, 2));
        lv_obj_set_style_radius(p->o, FOODS[ml.food].drops ? LV_RADIUS_CIRCLE : 2, 0);
        lv_obj_set_style_bg_color(p->o, lv_color_hex(FOODS[ml.food].bits[lv_rand(0, 3)]), 0);
        launch(p, x + frand(-12, 12), y + frand(-6, 6), frand(-170, 170), frand(-260, -80), frand(0.7f, 1.2f));
    }
}

static lv_obj_t *meal_image(lv_obj_t *parent, lv_draw_buf_t *b)
{
    lv_obj_t *o = lv_image_create(parent);
    lv_image_set_src(o, b);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    return o;
}

static void meal_create(lv_obj_t *parent)
{
    ml.buf = lv_draw_buf_create(COOKIE, COOKIE, LV_COLOR_FORMAT_ARGB8888, 0);
    LV_ASSERT_MALLOC(ml.buf);
    ml.img = meal_image(parent, ml.buf);
    for (int i = 0; i < N_CRUMBS; i++) {
        lv_obj_t *o = ml.crumbs[i].o = lv_obj_create(parent);
        lv_obj_remove_style_all(o);
        lv_obj_set_style_radius(o, 2, 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
        lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
    for (int i = 0; i < 2; i++) { /* [0] holds its left side, [1] the right: the same picture, mirrored */
        lv_draw_buf_t *b = lv_draw_buf_create(GLOVE, GLOVE, LV_COLOR_FORMAT_ARGB8888, 0);
        LV_ASSERT_MALLOC(b);
        for (int y = 0; y < GLOVE; y++)
            for (int x = 0; x < GLOVE; x++)
                memcpy(b->data + y * b->header.stride + x * 4, glove_art + (y * glove_art_size + (i ? GLOVE - 1 - x : x)) * 4, 4);
        ml.glove[i] = meal_image(parent, b);
    }
    lv_draw_buf_t *h = lv_draw_buf_create(HEART, HEART, LV_COLOR_FORMAT_ARGB8888, 0); /* one picture, all the hearts */
    LV_ASSERT_MALLOC(h);
    doodle_heart((uint32_t *)h->data, HEART, HEART, 0xFF5C8A);
    for (int i = 0; i < N_HEARTS; i++) ml.hearts[i].o = meal_image(parent, h);
}

static void hearts(int n)
{
    for (int i = 0; i < n; i++) {
        part_t *p = free_part(ml.hearts, N_HEARTS);
        if (!p) return;
        float side = lv_rand(0, 1) ? 1 : -1;
        launch(p, SCR / 2 + side * frand(150, 195), frand(200, 300), -side * frand(0, 25), frand(-150, -90), frand(1.2f, 1.8f)); /* beside the eyes */
    }
}

static void meal_start(float x, float y)
{
    lv_obj_t *parent = lv_obj_get_parent(s.canvas);
    if (!ml.img) meal_create(parent);
    pip_panel_close();
    lv_obj_move_foreground(ml.img);
    for (int i = 0; i < 2; i++) lv_obj_move_foreground(ml.glove[i]), lv_obj_set_style_opa(ml.glove[i], LV_OPA_COVER, 0);
    for (int i = 0; i < 2; i++) lv_obj_remove_flag(ml.glove[i], LV_OBJ_FLAG_HIDDEN);
    ml.food = food_offered >= 0 ? food_offered : food_pick(), food_offered = -1, food_last = ml.food;
    lv_obj_set_style_opa(ml.img, LV_OPA_COVER, 0);
    ml.on = true, ml.t = 0, ml.bites = 0, ml.kick = 0, ml.chew = 0, ml.gone = -1, ml.thanks = 0, ml.hops = 0, ml.carry = 0;
    ml.x0 = ml.x = x, ml.y0 = ml.y = y;
    meal_draw();
    lv_obj_set_pos(ml.img, (int32_t)x - COOKIE / 2, (int32_t)y - COOKIE / 2);
    lv_obj_remove_flag(ml.img, LV_OBJ_FLAG_HIDDEN);
    light_up();
    float hunger = s.pet.food;
    ml.result = pet_event(&s.pet, PET_FEED);
    ml.grateful = ml.result == PIP_CONTENT && hunger < pet_tune.grateful;
    if (ml.result == PIP_DISGUSTED) react(PIP_DISGUSTED, 2.5f, "enough"); /* fed again while stuffed: he turns away */
    else react(PIP_AMAZED, MEAL_ARRIVE + 0.3f, "food");                   /* "oh!?" eyes wide at what is coming */
}

static void bite(void)
{
    float k = COOKIE / 100.0f;
    bool sip = ml.food == FOOD_JUICE;
    if (sip) { /* a drink goes down a sip at a time; empty, the gloves take the glass away */
        ml.bites++;
        meal_draw();
        if (ml.bites >= MEAL_BITES) ml.gone = 0;
    } else if (++ml.bites < MEAL_BITES) {
        meal_draw();
        const float *b = BITES[ml.bites - 1][0];
        crumbs(5, ml.x + b[0] * k, ml.y + b[1] * k);
    } else { /* the last of it, in one go: the gloves are left holding nothing */
        lv_obj_add_flag(ml.img, LV_OBJ_FLAG_HIDDEN);
        crumbs(10, ml.x, ml.y - 10);
        ml.gone = 0;
    }
    react(PIP_CONTENT, 1.5f, "yum"); /* happy squinting eyes while he chews */
    say(FOODS[ml.food].bite);        /* crunch, squish, munch or slurp, and the chewing after it */
    ml.chew = FOODS[ml.food].chew >= 0 ? CHEW_AFTER : 0;
    blink();
    s.squash.v += 5.5f;     /* chomp: the eyes squash and spring back */
    s.head_pitch.v += 1.6f; /* and he dips into it */
    ml.kick = 1;
}

static void thanks_start(void)
{
    ml.thanks = THANKS_S, ml.hops = 0;
    react(PIP_LOVE, THANKS_S, "thanks"); /* heart eyes, a blush */
    say(VOICE_LOVE);
    hearts(5);
    caption("спасибо!", 0xFF8FB1, THANKS_S);
}

static void thanks_tick(float dt)
{
    if (ml.thanks <= 0) return;
    float age = THANKS_S - ml.thanks;
    ml.thanks -= dt;
    if (ml.hops < 3 && age >= ml.hops * 0.42f) s.squash.v -= 6.5f, ml.hops++; /* three happy hops */
    if (age < 1.6f && (int)lv_rand(0, 99) < (int)(dt * 600)) hearts(1);        /* and hearts keep coming a while */
    if (s.dark) ml.thanks = 0;
}

/* the gloves follow the cookie, squeeze it when he bites; once they hold nothing (or he refuses) they drift apart and off */
static void gloves_tick(float dt)
{
    if (!ml.glove[0] || lv_obj_has_flag(ml.glove[0], LV_OBJ_FLAG_HIDDEN)) return;
    float off = FOODS[ml.food].half * COOKIE / 100 + GRIP - ml.kick * 5, dy = GLOVE_DY, opa = 1; /* fingers over its edge */
    if (ml.gone >= 0) {
        float u = (ml.gone += dt) / GLOVES_GO, w = fmaxf(0, u - 0.35f); /* a beat holding nothing, then away */
        off += w * w * 260, dy += w * 120, opa = 1 - fminf(1, w * 1.6f);
        if (u >= 1.5f) {
            for (int i = 0; i < 2; i++) lv_obj_add_flag(ml.glove[i], LV_OBJ_FLAG_HIDDEN);
            if (ml.food == FOOD_JUICE && ml.result != PIP_DISGUSTED) lv_obj_add_flag(ml.img, LV_OBJ_FLAG_HIDDEN);
            return;
        }
        if (ml.food == FOOD_JUICE && ml.result != PIP_DISGUSTED) { /* the empty glass goes down with them */
            ml.carry = dy - GLOVE_DY, off = fminf(off, FOODS[ml.food].half * COOKIE / 100 + GRIP) + w * 20;
            lv_obj_set_style_opa(ml.img, (lv_opa_t)(opa * 255), 0);
            if (!ml.on) lv_obj_set_pos(ml.img, SCR / 2 - COOKIE / 2, (int32_t)(MEAL_Y + ml.carry) - COOKIE / 2);
        }
    }
    float gy = ml.gone >= 0 && ml.result == PIP_DISGUSTED ? MEAL_Y : ml.y; /* refused: they let it drop and stay put */
    for (int i = 0; i < 2; i++) { /* both gloves hold the food */
        float side = i ? 1 : -1;
        float gx = ml.gone >= 0 ? SCR / 2 : ml.x;
        lv_obj_set_pos(ml.glove[i], (int32_t)(gx + side * off) - GLOVE / 2, (int32_t)(gy + dy) - GLOVE / 2);
        lv_obj_set_style_opa(ml.glove[i], (lv_opa_t)(opa * 255), 0);
    }
}

static void meal_tick(float dt)
{
    if (!ml.img) return;
    for (int i = 0; i < N_CRUMBS; i++) /* crumbs fall */
        if (ml.crumbs[i].life > 0) ml.crumbs[i].vy += 900 * dt;
    animate(ml.crumbs, N_CRUMBS, dt);
    for (int i = 0; i < N_HEARTS; i++) /* hearts rise, slowing */
        if (ml.hearts[i].life > 0) ml.hearts[i].vy *= 1 - dt * 0.8f, ml.hearts[i].x += sinf(s.t * 5 + i) * 18 * dt;
    animate(ml.hearts, N_HEARTS, dt);
    thanks_tick(dt);
    gloves_tick(dt);
    if (ml.chew > 0 && (ml.chew -= dt) <= 0) say(FOODS[ml.food].chew);
    if (!ml.on) return;
    float t = ml.t += dt;
    if (t < MEAL_ARRIVE) { /* in on an arc, overshooting a little */
        float u = t / MEAL_ARRIVE, c1 = 1.7f, e = 1 + (c1 + 1) * powf(u - 1, 3) + c1 * powf(u - 1, 2);
        ml.x = ml.x0 + (SCR / 2 - ml.x0) * e;
        ml.y = ml.y0 + (MEAL_Y - ml.y0) * e - sinf(u * 3.14159f) * 40;
    } else if (ml.result == PIP_DISGUSTED) { /* refused: it slides off and drops */
        if (ml.vy == 0) ml.vx = frand(-60, 60), ml.vy = -120, ml.gone = 0; /* the gloves let go */
        ml.vy += 900 * dt, ml.x += ml.vx * dt, ml.y += ml.vy * dt;
        if (ml.y > SCR + COOKIE) lv_obj_add_flag(ml.img, LV_OBJ_FLAG_HIDDEN), ml.on = false, ml.vy = 0;
    } else {
        int due = (int)((t - MEAL_ARRIVE - 0.15f) / BITE_EVERY) + 1;
        while (t > MEAL_ARRIVE + 0.15f && ml.bites < due && ml.bites < MEAL_BITES) bite();
        ml.kick = fmaxf(0, ml.kick - dt * 4);
        ml.x = SCR / 2 + sinf(t * 22) * 3 * ml.kick; /* it shakes as he bites */
        ml.y = MEAL_Y + sinf(ml.kick * 3.14159f) * 8;
        if (ml.bites >= MEAL_BITES && t > MEAL_ARRIVE + 0.15f + (MEAL_BITES - 1) * BITE_EVERY + 0.6f) { /* swallowed */
            ml.on = false;
            if (ml.result == PIP_NAUSEOUS) react(PIP_NAUSEOUS, 3.0f, "too full"); /* and a burp */
            else if (ml.grateful) thanks_start();                                 /* hungry, and fed: thank you! */
            else react(PIP_CONTENT, 2.5f, "yum"), say(VOICE_HAPPY), s.squash.v -= 3;
        }
    }
    if (ml.result != PIP_DISGUSTED && ml.on) s.glance_x = ml.x, s.glance_y = ml.y - 20, s.glance_left = 0.25f; /* eyes on the food */
    lv_obj_set_pos(ml.img, (int32_t)ml.x - COOKIE / 2, (int32_t)(ml.y + ml.carry) - COOKIE / 2);
}

const char *pip_food_name(void) { return ml.img ? FOODS[ml.food].name : "-"; }

/* ---------- tickling: a feather flies in and brushes under his eyes, he giggles and shakes ---------- */
#define FEATHER 104
#define TICKLE_IN 0.45f
#define TICKLE_S 3.0f      /* brushing */
#define TICKLE_OUT 0.5f
static struct {
    lv_obj_t *img;
    bool on;
    float t, x0, y0, x, y, next_giggle;
} tk;

static void tickle_start(float x, float y)
{
    if (!tk.img) {
        lv_draw_buf_t *b = lv_draw_buf_create(FEATHER, FEATHER, LV_COLOR_FORMAT_ARGB8888, 0);
        LV_ASSERT_MALLOC(b);
        doodle_feather((uint32_t *)b->data, FEATHER, FEATHER);
        tk.img = lv_image_create(lv_obj_get_parent(s.canvas));
        lv_image_set_src(tk.img, b);
        lv_obj_remove_flag(tk.img, LV_OBJ_FLAG_CLICKABLE);
    }
    pip_panel_close();
    lv_obj_move_foreground(tk.img);
    lv_obj_remove_flag(tk.img, LV_OBJ_FLAG_HIDDEN);
    tk.on = true, tk.t = 0, tk.x0 = tk.x = x, tk.y0 = tk.y = y, tk.next_giggle = TICKLE_IN + 0.15f;
    lv_obj_set_pos(tk.img, (int32_t)x - FEATHER / 2, (int32_t)y - FEATHER / 2);
    light_up();
    react(PIP_SURPRISED, TICKLE_IN + 0.2f, "feather"); /* "oh?" */
}

static void tickle_tick(float dt)
{
    if (!tk.on) return;
    float t = tk.t += dt, bx = SCR / 2 + 30, by = 300; /* where it brushes: under the eyes */
    if (t < TICKLE_IN) { /* in, from its button */
        float u = t / TICKLE_IN, e = 1 - (1 - u) * (1 - u);
        tk.x = tk.x0 + (bx - tk.x0) * e, tk.y = tk.y0 + (by - tk.y0) * e - sinf(u * 3.14159f) * 30;
    } else if (t < TICKLE_IN + TICKLE_S) { /* back and forth, a flutter on top */
        float b = t - TICKLE_IN;
        tk.x = bx + sinf(b * 7.5f) * 78 - 40 * (1 - fminf(1, b * 3)), tk.y = by + sinf(b * 19) * 9 + cosf(b * 7.5f) * 6;
        if (t >= tk.next_giggle) {
            int r = pet_event(&s.pet, PET_TICKLE);
            react(r, 1.0f, "tickled");
            say(VOICE_GIGGLE);
            s.squash.v -= 4.5f;      /* a hop of laughter */
            s.head_pitch.v -= 1.2f;
            tk.next_giggle = t + frand(0.55f, 0.75f);
        }
    } else if (t < TICKLE_IN + TICKLE_S + TICKLE_OUT) { /* away, up and off to the right */
        float u = (t - TICKLE_IN - TICKLE_S) / TICKLE_OUT;
        tk.x += 520 * u * dt * 2, tk.y -= 380 * u * dt * 2;
    } else {
        tk.on = false;
        lv_obj_add_flag(tk.img, LV_OBJ_FLAG_HIDDEN);
        react(PIP_HAPPY, 2.0f, "hehe"), say(VOICE_HAPPY); /* catching his breath, still smiling */
        return;
    }
    s.glance_x = tk.x, s.glance_y = tk.y - 10, s.glance_left = 0.2f;
    lv_obj_set_pos(tk.img, (int32_t)tk.x - FEATHER / 2, (int32_t)tk.y - FEATHER / 2);
}

static void step(float dt, const mood_def_t *m, bool dizzy)
{
    float slow = m->slow;
    for (int i = 0; i < 2; i++) {
        shape_t to = mood_shape(m);
        if (i) to.lid += m->lid_asym;
        const float *tf = (const float *)&to;
        for (int j = 0; j < SHAPE_N; j++) spring(&s.shape[i][j], tf[j], 220 * (1 - 0.6f * slow), 0.5f, dt);
    }
    spring(&s.open, 1 - m->closed, 30, 1.0f, dt);
    spring(&s.squash, 0, 300, 0.25f, dt);
    spring(&s.dizzy, dizzy, 20, 1.0f, dt);
    uint32_t tint = m->tint ? m->tint : 0xFFFFFF;
    for (int c = 0; c < 3; c++) spring(&s.tint[c], ((tint >> (16 - 8 * c)) & 255) / 255.0f, 20, 1.0f, dt);
    spring(&s.blush, m->blush, 20, 1.0f, dt);
    spring(&s.tremble, m->tremble, 20, 1.0f, dt);
    spring(&s.nod, m->nod, 20, 1.0f, dt);
    spring(&s.wag, m->wag, 20, 1.0f, dt);

    /* the eyes jump to the target, the head follows slowly and the eyes counter-rotate */
    float lean = s.eco ? 0 : 1; /* saving energy the eyes hold still instead of rolling with every tilt */
    float tx = s.tgx + m->gx + s.imu.tilt_x * 1.1f * lean, ty = s.tgy + m->gy + s.imu.tilt_y * 0.9f * lean; /* eyes roll downhill */
    tx = fmaxf(-1.2f, fminf(1.2f, tx));
    ty = fmaxf(-1.0f, fminf(1.0f, ty));
    float eye_k = 900 * (1 - 0.85f * slow), head_k = 45 * (1 - 0.7f * slow);
    float sway = s.t * 1.4f; /* nausea circles, respectful nods */
    spring(&s.look_x, tx * 0.9f + s.micro_x, eye_k, 0.65f, dt); /* micro-saccades move the pupils only */
    spring(&s.look_y, ty * 0.6f + s.micro_y, eye_k, 0.65f, dt);
    spring(&s.head_yaw, tx * 0.7f + m->sway_x * sinf(sway), head_k, 0.7f, dt);
    spring(&s.head_pitch, ty * 0.3f + m->sway_y * cosf(sway), head_k, 0.7f, dt);
    spring(&s.head_roll, m->head_roll + s.idle_roll, 30, 0.6f, dt);
}

static void power(float dt)
{
    if (lv_display_get_inactive_time(NULL) < 300) { /* a finger on the glass */
        if (pw.dozed) light_up();
        pw.idle = 0;
    }
    pw.idle += dt;
    if (pw.hold) pw.idle = 0;
    if (s.dark || pw.after <= 0) { pw.dim = false; return; }
    pw.dim = pw.idle > pw.after - fminf(DIM_BEFORE_S, pw.after * 0.5f);
    if (pw.idle > pw.after) {
        s.dark = true, pw.dozed = true, pw.dim = false;
        memcpy(pw.g, pw.lp, sizeof pw.g);
    }
}

/* a palm over the screen: dark at once, as if left alone (it wakes as usual: a touch, a button, picking him up) */
/* ---------- bedtime: a palm over him (or «спать» time and a palm) tucks him in - a blanket comes up, he closes his eyes,
   «Спокойной ночи!» and little z's, then the screen goes dark. In the evening, or tired, he yawns now and then and asks
   for it: «Спать хочу… Накрой меня ладошкой» ---------- */
#define NIGHT_S 3.6f        /* the tucking-in, then dark */
#define BLANKET_TOP 336     /* the blanket's edge, under his closed eyes */
#define YAWN_EVERY 140.0f   /* ±40 s, while sleepy and looking at you */
static struct {
    lv_obj_t *root, *blanket, *z[3];
    bool on;
    float t, yawn_wait;
} nt = {.yawn_wait = 25};

static void night_build(void)
{
    lv_obj_t *parent = lv_obj_get_parent(s.canvas);
    nt.root = lv_obj_create(parent);
    lv_obj_remove_style_all(nt.root);
    lv_obj_set_size(nt.root, SCR, SCR);
    lv_obj_remove_flag(nt.root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(nt.root, LV_OBJ_FLAG_CLICKABLE);
    nt.blanket = lv_obj_create(nt.root); /* a soft lilac blanket with white dots and a folded white edge */
    lv_obj_remove_style_all(nt.blanket);
    lv_obj_set_size(nt.blanket, SCR + 40, SCR - BLANKET_TOP + 40);
    lv_obj_set_style_radius(nt.blanket, 46, 0);
    lv_obj_set_style_bg_opa(nt.blanket, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(nt.blanket, lv_color_hex(0x7A6FD0), 0);
    lv_obj_set_style_border_side(nt.blanket, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_width(nt.blanket, 14, 0);
    lv_obj_set_style_border_color(nt.blanket, lv_color_hex(0xF2F0FF), 0);
    lv_obj_set_style_border_opa(nt.blanket, LV_OPA_COVER, 0);
    lv_obj_remove_flag(nt.blanket, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(nt.blanket, LV_OBJ_FLAG_CLICKABLE);
    static const int dots[][2] = {{70, 50}, {150, 90}, {240, 46}, {330, 84}, {410, 52}, {110, 140}, {200, 150}, {300, 140}, {380, 130}};
    for (unsigned i = 0; i < sizeof dots / sizeof dots[0]; i++) {
        lv_obj_t *d = lv_obj_create(nt.blanket);
        lv_obj_remove_style_all(d);
        lv_obj_set_size(d, 12, 12);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_70, 0);
        lv_obj_set_style_bg_color(d, lv_color_hex(0xE8E4FF), 0);
        lv_obj_set_pos(d, dots[i][0], dots[i][1]);
        lv_obj_remove_flag(d, LV_OBJ_FLAG_CLICKABLE);
    }
    for (int i = 0; i < 3; i++) {
        nt.z[i] = lv_label_create(nt.root);
        lv_label_set_text(nt.z[i], "z");
        lv_obj_set_style_text_color(nt.z[i], lv_color_hex(0xC8C0FF), 0);
        lv_obj_set_style_text_font(nt.z[i], th->body, 0);
    }
}

void pip_palm(void)
{
    if (s.dark || nt.on) return;
    pip_panel_close();
    pip_mode_close();
    if (ml.on || tk.on) { /* in the middle of something: just dark, as before */
        s.dark = true, pw.dozed = true, pw.dim = false;
        memcpy(pw.g, pw.lp, sizeof pw.g);
        return;
    }
    if (!nt.root) night_build();
    lv_obj_move_foreground(nt.root);
    lv_obj_remove_flag(nt.root, LV_OBJ_FLAG_HIDDEN);
    nt.on = true, nt.t = 0;
    light_up();
    react(PIP_ASLEEP, NIGHT_S + 1, "goodnight");
    say(VOICE_YAWN);
    caption("Спокойной\nночи!", 0xC8C0FF, NIGHT_S);
}

static void night_tick(float dt)
{
    if (!nt.on) { /* sleepy and looking at you: a yawn and a hint, now and then */
        bool here = !s.dark && lv_obj_get_screen(s.canvas) == lv_screen_active();
        int h = pet_hour(s.pet.last, s.tz);
        bool sleepy = h >= 21 || h < 6 || s.pet.energy < 0.25f;
        bool free = here && !pnl.root && !ml.on && !tk.on && !wv.on && !beg_on() && !parrot_on() && !s.pet.asleep && !s.touching;
        if (free && sleepy && (nt.yawn_wait -= dt) <= 0) {
            nt.yawn_wait = YAWN_EVERY + frand(-40, 40);
            react(PIP_SLEEPY, 4, "yawn");
            say(VOICE_YAWN);
            s.squash.v += 2; /* a long stretch */
            caption("Спать хочу…\nНакрой меня ладошкой", 0xC8C0FF, 4.5f);
        }
        return;
    }
    float t = nt.t += dt, in = fminf(1, t / 0.6f), e = 1 - (1 - in) * (1 - in);
    lv_obj_set_pos(nt.blanket, -20, (int32_t)(BLANKET_TOP + (1 - e) * (SCR - BLANKET_TOP + 20)));
    for (int i = 0; i < 3; i++) { /* z's drift up from under the blanket's corner, one after another */
        float u = fmodf(t * 0.6f + i / 3.0f, 1);
        lv_obj_set_pos(nt.z[i], (int32_t)(SCR / 2 + 110 + u * 50 + sinf(u * 6 + i) * 8), (int32_t)(BLANKET_TOP - 20 - u * 150));
        lv_obj_set_style_opa(nt.z[i], (lv_opa_t)(sinf(u * 3.14159f) * 255 * (t > 0.6f)), 0);
        lv_obj_set_style_transform_scale(nt.z[i], (int32_t)(180 + u * 200), 0);
    }
    if (t >= NIGHT_S) { /* asleep for real: the screen goes dark and he sleeps - energy comes back */
        nt.on = false;
        pet_event(&s.pet, PET_SLEEP);
        lv_obj_add_flag(nt.root, LV_OBJ_FLAG_HIDDEN);
        s.dark = true, pw.dozed = true, pw.dim = false;
        memcpy(pw.g, pw.lp, sizeof pw.g);
    }
}

/* «Руки вверх!» or «пиу-пиу» (the board's speech recognition): a fright - both hands up, palms out, shaking, eyes wide
   with fear, for UP_S (more than 3 s); no sound */
void pip_hands_up(void)
{
    if (ml.on || tk.on) return;
    light_up();
    pip_panel_close();
    if (!hands_make(2)) return;
    wv.on = true, wv.up = true, wv.t = 0;
    react(PIP_AFRAID, WAVE_IN + UP_S, "hands up");
    s.squash.v -= 6; /* a start */
}

/* ---------- the parrot (Повторюшка): a mode of his face. Say something and he says it back in a squeaky voice
   (ui/parrot.c records, voice.c plays it faster); a cross at the top, a side button, the dark or leaving him ends it ---------- */
#define PARROT_IDLE_S 90.0f /* nobody talks this long: the mode ends */
#define CROSS 52
static struct {
    lv_obj_t *root, *cross, *text;
    lv_draw_buf_t *cross_pic;
    int last, said;
    float idle, t;
} pq;

static void parrot_cross(lv_event_t *e) { (void)e; pip_mode_close(); }

static void parrot_enter(float x, float y)
{
    (void)x, (void)y;
    lv_obj_t *parent = lv_obj_get_parent(s.canvas);
    if (!pq.root) {
        pq.root = lv_obj_create(parent);
        lv_obj_remove_style_all(pq.root);
        lv_obj_set_size(pq.root, SCR, SCR);
        lv_obj_remove_flag(pq.root, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(pq.root, LV_OBJ_FLAG_CLICKABLE);
        pq.cross_pic = lv_draw_buf_create(CROSS, CROSS, LV_COLOR_FORMAT_ARGB8888, 0);
        if (pq.cross_pic) { /* a dark disc with a white cross, antialiased */
            for (int py = 0; py < CROSS; py++)
                for (int px = 0; px < CROSS; px++) {
                    float cx = px + 0.5f - CROSS / 2.0f, cy = py + 0.5f - CROSS / 2.0f, r = sqrtf(cx * cx + cy * cy);
                    float disc = fminf(1, fmaxf(0, CROSS / 2.0f - r)), arm = fminf(fabsf(cx - cy), fabsf(cx + cy)) * 0.7071f;
                    float on = fminf(1, fmaxf(0, 2.2f - arm)) * (r < CROSS * 0.27f ? 1 : fmaxf(0, 1 - (r - CROSS * 0.27f)));
                    uint32_t c = (uint32_t)(0x30 + on * 0xCF);
                    ((uint32_t *)(pq.cross_pic->data + py * pq.cross_pic->header.stride))[px] = (uint32_t)(disc * 230) << 24 | c << 16 | c << 8 | c;
                }
        }
        pq.cross = lv_image_create(pq.root);
        lv_image_set_src(pq.cross, pq.cross_pic);
        lv_obj_set_pos(pq.cross, SCR / 2 - CROSS / 2, 14);
        lv_obj_add_flag(pq.cross, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_ext_click_area(pq.cross, 14);
        lv_obj_add_event_cb(pq.cross, parrot_cross, LV_EVENT_CLICKED, NULL);
        pq.text = lv_label_create(pq.root);
        lv_obj_set_width(pq.text, 340);
        lv_label_set_long_mode(pq.text, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_text_align(pq.text, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(pq.text, lv_color_hex(0xFFB0E8), 0);
        lv_obj_set_style_text_font(pq.text, th->body, 0);
        lv_obj_set_pos(pq.text, SCR / 2 - 170, SCR - 118);
    }
    parrot_start();
    if (!parrot_on()) return; /* no memory for the recording */
    lv_label_set_text(pq.text, "Скажи что-нибудь,\nя повторю!");
    lv_obj_move_foreground(pq.root);
    lv_obj_remove_flag(pq.root, LV_OBJ_FLAG_HIDDEN);
    pq.last = PARROT_LISTEN, pq.said = 0, pq.idle = 0, pq.t = 0;
    react(PIP_CURIOUS, 1.5f, "parrot");
    say(VOICE_HM);
}

bool pip_mode_close(void)
{
    if (!parrot_on() && !(pq.root && !lv_obj_has_flag(pq.root, LV_OBJ_FLAG_HIDDEN))) return false;
    parrot_stop();
    if (pq.root) lv_obj_add_flag(pq.root, LV_OBJ_FLAG_HIDDEN);
    if (s.react_mood == PIP_CURIOUS || s.react_mood == PIP_HAPPY || s.react_mood == PIP_SURPRISED) s.react_left = 0;
    return true;
}

bool pip_parrot_on(void) { return parrot_on(); }

static void parrot_tick(float dt)
{
    if (!parrot_on()) return;
    bool here = !s.dark && lv_obj_get_screen(s.canvas) == lv_screen_active();
    if (!here || pnl.root || ml.on || tk.on || (pq.idle += dt) > PARROT_IDLE_S) { pip_mode_close(); return; }
    pq.t += dt;
    int st = parrot_state();
    float lv = parrot_level();
    if (st != pq.last) {
        if (st == PARROT_REC) react(PIP_SURPRISED, 6, "parrot"), lv_label_set_text(pq.text, "Слушаю…");
        else if (st == PARROT_PLAY) react(PIP_HAPPY, 8, "parrot"), lv_label_set_text(pq.text, "");
        else if (st == PARROT_LISTEN) {
            react(PIP_CURIOUS, 2, "parrot");
            lv_label_set_text(pq.text, parrot_count() ? "Ещё!" : "Скажи что-нибудь,\nя повторю!");
        }
        pq.last = st, pq.idle = 0;
    }
    if (st != PARROT_LISTEN) pq.idle = 0, light_up(); /* a voice is activity: the screen stays on */
    else if (pq.t > 0.5f) s.react_left = fmaxf(s.react_left, 0.5f); /* listening, ears up, for as long as it lasts */
    if (st == PARROT_PLAY) { /* he "talks": bounces with his own voice */
        s.squash.v -= lv * 9 * dt * 60 * 0.12f;
        s.head_pitch.v -= lv * 0.6f;
        s.glance_x = SCR / 2 + sinf(pq.t * 7) * 18, s.glance_y = SCR / 2, s.glance_left = 0.2f;
    } else if (st == PARROT_REC) { /* listening hard: leans toward the sound */
        s.squash.v += lv * 2;
        s.glance_x = SCR / 2, s.glance_y = SCR / 2 + 30, s.glance_left = 0.2f;
    }
    lv_obj_set_style_opa(pq.cross, LV_OPA_COVER, 0);
}

/* the sims have no mic: a made-up voice, a few vowels' worth of a rising buzz, fed as if spoken (pipsim `v`) */
void pip_parrot_fake_voice(float secs)
{
    static int16_t buf[320];
    int n = (int)(secs * 16000 / 320);
    float ph = 0;
    for (int k = 0; k < n; k++) {
        for (int i = 0; i < 320; i++) {
            float t = (k * 320 + i) / 16000.0f, f = 180 + 60 * sinf(t * 5);
            ph += f / 16000;
            buf[i] = (int16_t)(4000 * sinf(6.2832f * ph) * (0.6f + 0.4f * sinf(t * 9)));
        }
        parrot_feed(buf, 320, 16000);
    }
    memset(buf, 0, sizeof buf);
    for (int k = 0; k < 40; k++) parrot_feed(buf, 320, 16000); /* then quiet: the phrase ends */
}

/* ---------- the bath: walks (steps) and time get him muddy - brown spots on the glass over him; rub them with a finger
   and they foam up in bubbles and come off; all gone: «Чистенький!» and a sparkle. The dirt is kept with the pet ---------- */
#define N_MUD 10
#define MUD_PX 72
#define MUD_SHOW 0.12f      /* from this much dirt the spots show */
#define RUB_PX 200.0f       /* finger travel over a spot that takes it off */
#define N_BUBBLES 14
static const int16_t mud_at[N_MUD][2] = {{126, 176}, {336, 152}, {232, 312}, {96, 292}, {372, 300},
                                         {182, 104}, {296, 236}, {156, 384}, {318, 388}, {236, 190}};
static struct {
    lv_obj_t *root, *spot[N_MUD], *bub[N_BUBBLES];
    lv_draw_buf_t *pic[2];
    float clean[N_MUD], bub_t[N_BUBBLES], rub_path, giggle_t, told;
    int shown, next_bub;
} wash;

static void mud_draw(lv_draw_buf_t *b, int k) /* a blob of mud: a few overlapping discs, darker in the middle */
{
    static const float blobs[2][5][3] = {{{.5f, .52f, .22f}, {.3f, .44f, .14f}, {.7f, .6f, .15f}, {.5f, .78f, .09f}, {.78f, .3f, .07f}},
                                         {{.46f, .5f, .2f}, {.68f, .42f, .15f}, {.28f, .64f, .13f}, {.56f, .24f, .09f}, {.2f, .3f, .06f}}}; /* a splat and its drops */
    for (int y = 0; y < MUD_PX; y++)
        for (int x = 0; x < MUD_PX; x++) {
            float u = (x + .5f) / MUD_PX, v = (y + .5f) / MUD_PX, in = 0;
            for (int i = 0; i < 5; i++) {
                float d = hypotf(u - blobs[k][i][0], v - blobs[k][i][1]) - blobs[k][i][2];
                in = fmaxf(in, fminf(1, fmaxf(0, -d * MUD_PX / 1.5f)));
            }
            float c = hypotf(u - .5f, v - .5f);
            uint32_t r = (uint32_t)(0x6A + c * 50), g = (uint32_t)(0x4A + c * 34), bl = (uint32_t)(0x2A + c * 16); /* wet and dark inside */
            ((uint32_t *)(b->data + y * b->header.stride))[x] = (uint32_t)(in * 235) << 24 | r << 16 | g << 8 | bl;
        }
}

static void wash_build(void)
{
    lv_obj_t *parent = lv_obj_get_parent(s.canvas);
    wash.root = lv_obj_create(parent);
    lv_obj_remove_style_all(wash.root);
    lv_obj_set_size(wash.root, SCR, SCR);
    lv_obj_remove_flag(wash.root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(wash.root, LV_OBJ_FLAG_CLICKABLE); /* the finger goes through to him: rubbing is touching him */
    for (int k = 0; k < 2; k++) {
        wash.pic[k] = lv_draw_buf_create(MUD_PX, MUD_PX, LV_COLOR_FORMAT_ARGB8888, 0);
        if (wash.pic[k]) mud_draw(wash.pic[k], k);
    }
    for (int i = 0; i < N_MUD; i++) {
        lv_obj_t *o = wash.spot[i] = lv_image_create(wash.root);
        lv_image_set_src(o, wash.pic[i % 2]);
        lv_obj_set_pos(o, mud_at[i][0] - MUD_PX / 2, mud_at[i][1] - MUD_PX / 2);
        lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
    for (int i = 0; i < N_BUBBLES; i++) { /* soap bubbles: a pale disc with a white rim */
        lv_obj_t *o = wash.bub[i] = lv_obj_create(wash.root);
        lv_obj_remove_style_all(o);
        lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_40, 0);
        lv_obj_set_style_bg_color(o, lv_color_hex(0xDDF4FF), 0);
        lv_obj_set_style_border_width(o, 2, 0);
        lv_obj_set_style_border_color(o, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_border_opa(o, LV_OPA_COVER, 0);
        lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
        wash.bub_t[i] = -1;
    }
}

static void bubble(float x, float y, float size)
{
    int i = wash.next_bub = (wash.next_bub + 1) % N_BUBBLES;
    lv_obj_t *o = wash.bub[i];
    int d = (int)size;
    lv_obj_set_size(o, d, d);
    lv_obj_set_pos(o, (int32_t)x - d / 2, (int32_t)y - d / 2);
    lv_obj_set_user_data(o, (void *)(intptr_t)((int)y << 16 | ((int)x & 0xFFFF)));
    lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    wash.bub_t[i] = 0;
}

static int mud_spots(void) /* how many spots this much dirt makes (none until MUD_SHOW, from scratch) */
{
    if (s.pet.dirt < (wash.shown ? 0.001f : MUD_SHOW)) return 0;
    int n = (int)ceilf(s.pet.dirt * N_MUD - 1e-3f);
    return n > N_MUD ? N_MUD : n;
}

static int mud_left(void)
{
    int u = 0;
    for (int i = 0; i < wash.shown; i++) u += wash.clean[i] < 1;
    return u;
}

/* a finger moving over him (touch_cb): when he is muddy it scrubs the spots it passes and lathers */
static void wash_rub(float x, float y, float d)
{
    if (!wash.root || wash.shown == 0 || d <= 0 || ml.on || tk.on) return;
    bool any = false;
    for (int i = 0; i < wash.shown; i++) {
        if (wash.clean[i] >= 1 || hypotf(x - mud_at[i][0], y - mud_at[i][1]) > 52) continue;
        wash.clean[i] += d / RUB_PX, any = true;
        if (wash.clean[i] >= 1) { /* this one is off: the dirt is what is left on him */
            s.pet.dirt = (float)mud_left() / N_MUD;
            for (int k = 0; k < 3; k++) bubble(mud_at[i][0] + frand(-20, 20), mud_at[i][1] + frand(-20, 20), frand(14, 26));
        }
    }
    if (!any) return;
    if ((wash.rub_path += d) > 16) wash.rub_path = 0, bubble(x + frand(-22, 22), y + frand(-22, 22), frand(10, 24));
    if ((wash.giggle_t -= d / 300) <= 0) { /* it tickles */
        wash.giggle_t = 1;
        react(PIP_GIGGLE, 1.2f, "washing");
        say(VOICE_GIGGLE);
    }
    bool all = true;
    for (int i = 0; i < wash.shown; i++) all &= wash.clean[i] >= 1;
    if (all) { /* clean! */
        s.pet.dirt = 0;
        for (int k = 0; k < 8; k++) bubble(frand(90, 376), frand(90, 376), frand(16, 34));
        react(PIP_HAPPY, 2.5f, "clean");
        say(VOICE_HAPPY);
        s.squash.v -= 5;
        caption("Чистенький!", 0xBFEFFF, 2.5f);
    }
}

void pip_dirty(float dirt) { s.pet.dirt = dirt < 0 ? 0 : dirt > 1 ? 1 : dirt; }

static void wash_tick(float dt)
{
    int want = mud_spots();
    if (want > 0 && !wash.root) wash_build();
    if (!wash.root) return;
    if (want == 0) wash.shown = 0;
    if (want > mud_left()) { /* new mud: spots scrubbed off come back first, then new ones */
        while (mud_left() < want) {
            int i = 0;
            while (i < wash.shown && wash.clean[i] < 1) i++;
            if (i < wash.shown) wash.clean[i] = 0;
            else if (wash.shown < N_MUD) wash.clean[wash.shown++] = 0;
            else break;
        }
        bool here = !s.dark && lv_obj_get_screen(s.canvas) == lv_screen_active();
        if (here && wash.told <= 0 && !ml.on && !tk.on) {
            caption("Испачкался!\nПотри меня\nпальчиком", 0xE8C9A0, 3.5f);
            wash.told = 600; /* not again for ten minutes */
        }
    }
    wash.told -= dt;
    lv_obj_move_foreground(wash.root);
    for (int i = 0; i < N_MUD; i++) {
        bool on = i < wash.shown && wash.clean[i] < 1;
        if (on) lv_obj_remove_flag(wash.spot[i], LV_OBJ_FLAG_HIDDEN), lv_obj_set_style_opa(wash.spot[i], (lv_opa_t)((1 - wash.clean[i] * 0.8f) * 255), 0);
        else lv_obj_add_flag(wash.spot[i], LV_OBJ_FLAG_HIDDEN);
    }
    for (int i = 0; i < N_BUBBLES; i++) { /* bubbles drift up, swell a little and pop */
        if (wash.bub_t[i] < 0) continue;
        float t = wash.bub_t[i] += dt;
        if (t > 0.9f) { wash.bub_t[i] = -1, lv_obj_add_flag(wash.bub[i], LV_OBJ_FLAG_HIDDEN); continue; }
        intptr_t at = (intptr_t)lv_obj_get_user_data(wash.bub[i]);
        int x = (int16_t)(at & 0xFFFF), y = (int)(at >> 16), d = lv_obj_get_width(wash.bub[i]);
        lv_obj_set_pos(wash.bub[i], x - d / 2 + (int32_t)(sinf(t * 9 + i) * 4), y - d / 2 - (int32_t)(t * 40));
        lv_obj_set_style_opa(wash.bub[i], (lv_opa_t)(fminf(1, (0.9f - t) / 0.3f) * 255), 0);
    }
}

/* ---------- he asks for food himself: hungry and looking at you, now and then a thought bubble with a food in it
   rises over his head, his eyes plead and «Кушать хочу!» shows under them; a tap on the bubble feeds him that ---------- */
#define BEG_BELOW 0.5f      /* food under this: hungry enough to ask (every wake leaves him at most wake_food 0.5) */
#define BEG_FIRST 15.0f     /* s on screen, hungry, before the first ask */
#define BEG_EVERY 150.0f    /* then about this often (±60 s) while he stays hungry */
#define BEG_S 7.0f          /* one ask lasts this long, unless he is fed */
#define BEG_DROP 34.0f      /* his face sinks a little: room for the bubble over it */
#define BUBBLE_R 50
#define BUBBLE_X (SCR / 2)
#define BUBBLE_Y 62
#define BEG_ICON 64
static struct {
    lv_obj_t *root, *bubble, *dot[2], *icon, *text;
    lv_draw_buf_t *pic;
    bool on;
    int food;
    float t, wait; /* wait: s of hungry time on screen until the next ask */
} bg = {.wait = BEG_FIRST};

static void beg_end(void)
{
    if (!bg.on) return;
    bg.on = false;
    lv_obj_add_flag(bg.root, LV_OBJ_FLAG_HIDDEN);
    bg.wait = BEG_EVERY + frand(-60, 60);
}

static void beg_fed(lv_event_t *e) /* a tap on the bubble: that food, from where it was dreamt of */
{
    (void)e;
    if (!bg.on) return;
    food_offered = bg.food;
    beg_end();
    meal_start(BUBBLE_X, BUBBLE_Y);
}

static lv_obj_t *beg_disc(lv_obj_t *parent, int r)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, 2 * r, 2 * r);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(0xF4F4F4), 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

static int beg_wants(void) { return bg.on ? bg.food : food_pick(); }
static bool beg_on(void) { return bg.on; }

void pip_beg(void)
{
    if (bg.on || ml.on || tk.on || wv.on || s.pet.asleep) return;
    pip_panel_close();
    lv_obj_t *parent = lv_obj_get_parent(s.canvas);
    if (!bg.root) {
        bg.root = lv_obj_create(parent); /* only the bubble takes touches: the rest of his face stays his */
        lv_obj_remove_style_all(bg.root);
        lv_obj_set_size(bg.root, SCR, SCR);
        lv_obj_remove_flag(bg.root, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(bg.root, LV_OBJ_FLAG_CLICKABLE);
        static const int dots[2][3] = {{BUBBLE_X + 8, 152, 6}, {BUBBLE_X - 4, 128, 9}}; /* x, y, r: up between his eyes */
        for (int i = 0; i < 2; i++) {
            bg.dot[i] = beg_disc(bg.root, dots[i][2]);
            lv_obj_set_pos(bg.dot[i], dots[i][0] - dots[i][2], dots[i][1] - dots[i][2]);
        }
        bg.bubble = beg_disc(bg.root, BUBBLE_R);
        lv_obj_add_flag(bg.bubble, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_ext_click_area(bg.bubble, 16);
        lv_obj_add_event_cb(bg.bubble, beg_fed, LV_EVENT_CLICKED, NULL);
        bg.pic = lv_draw_buf_create(BEG_ICON, BEG_ICON, LV_COLOR_FORMAT_ARGB8888, 0);
        bg.icon = lv_image_create(bg.bubble);
        lv_obj_remove_flag(bg.icon, LV_OBJ_FLAG_CLICKABLE);
        bg.text = lv_label_create(bg.root);
        lv_obj_set_style_text_color(bg.text, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_text_font(bg.text, th->body, 0);
        lv_label_set_text(bg.text, "Кушать хочу!");
    }
    bg.food = food_pick();
    if (bg.pic) {
        lv_draw_buf_clear(bg.pic, NULL);
        doodle_food(bg.food, (uint32_t *)bg.pic->data, BEG_ICON, BEG_ICON, NULL, 0, 1);
        lv_image_set_src(bg.icon, NULL), lv_image_set_src(bg.icon, bg.pic); /* drawn anew: LVGL caches by source */
    }
    lv_obj_center(bg.icon);
    lv_obj_move_foreground(bg.root);
    lv_obj_remove_flag(bg.root, LV_OBJ_FLAG_HIDDEN);
    bg.on = true, bg.t = 0;
    light_up();
    react(PIP_SAD, BEG_S, "begging"); /* puppy eyes */
    say(VOICE_SAD);
}

static void beg_tick(float dt)
{
    bool here = !s.dark && lv_obj_get_screen(s.canvas) == lv_screen_active();
    if (!bg.on) {
        bool free = here && !pnl.root && !ml.on && !tk.on && !wv.on && !parrot_on() && !s.pet.asleep && !s.touching;
        if (free && s.pet.food < BEG_BELOW && (bg.wait -= dt) <= 0) pip_beg();
        else if (s.pet.food >= BEG_BELOW) bg.wait = fmaxf(bg.wait, BEG_FIRST); /* fed: the next hunger starts over */
        return;
    }
    float t = bg.t += dt;
    if (t > BEG_S || !here || pnl.root || ml.on || s.react_mood != PIP_SAD) { beg_end(); return; }
    float out = fminf(1, (BEG_S - t) / 0.4f);
    /* the dots, then the bubble, one after another; the bubble bobs */
    for (int i = 0; i < 2; i++) lv_obj_set_style_opa(bg.dot[i], (lv_opa_t)(fminf(1, fmaxf(0, (t - 0.15f * i) / 0.2f)) * out * 255), 0);
    float b = fminf(1, fmaxf(0, (t - 0.35f) / 0.3f)), grow = 0.6f + 0.4f * (1 - (1 - b) * (1 - b));
    int r = (int)(BUBBLE_R * grow);
    lv_obj_set_size(bg.bubble, 2 * r, 2 * r);
    lv_obj_set_pos(bg.bubble, BUBBLE_X - r, BUBBLE_Y - r + (int32_t)(sinf(t * 2.2f) * 3));
    lv_obj_set_style_opa(bg.bubble, (lv_opa_t)(b * out * 255), 0);
    lv_image_set_scale(bg.icon, (uint32_t)(256 * grow));
    lv_obj_center(bg.icon);
    lv_obj_set_style_opa(bg.text, (lv_opa_t)(fminf(1, fmaxf(0, (t - 0.6f) / 0.4f)) * out * 255), 0);
    lv_obj_align(bg.text, LV_ALIGN_BOTTOM_MID, 0, -46);
    s.glance_x = BUBBLE_X, s.glance_y = BUBBLE_Y, s.glance_left = 0.2f; /* he looks up at what he dreams of */
    if (fmodf(t, 2.4f) < dt) s.squash.v -= 1.5f; /* a little bounce now and then: "please?" */
}

static void update(float dt)
{
    power(dt);
    panel_tick(dt);
    meal_tick(dt);
    tickle_tick(dt);
    wave_tick(dt);
    beg_tick(dt);
    parrot_tick(dt);
    night_tick(dt);
    wash_tick(dt);
    caption_tick(dt); /* here, not in meal_tick: before the first meal that one returns early */
    spring(&s.lift, pnl.root || ml.on || tk.on || (wv.on && wv.up) || parrot_on() ? LIFT : bg.on ? -BEG_DROP : 0, 60, 0.8f, dt);
    /* reactions */
    s.annoy = fmaxf(0, s.annoy - dt * 0.4f);
    s.shakes = fmaxf(0, s.shakes - dt / 20); /* three shakes within about a minute */
    if (s.petting && s.touching && (s.pet_recent -= dt) > 0) {
        s.pet_total += dt;
        if ((s.stroke_t += dt) > 0.5f) { s.stroke_t = 0; pet_event(&s.pet, PET_STROKE); }
        if (s.pet_total > 2.5f) react(PIP_LOVE, 2.5f, "love");
        else if (s.react_mood != PIP_LOVE) react(PIP_HAPPY, 1.0f, "pet");
        if (s.react_mood == PIP_HAPPY && !voice_busy()) say(VOICE_PURR); /* keeps purring while stroked */
    }
    /* the mic hears his own voice from the speaker: nothing it picks up then (or just after) is someone else's */
    static float hush;
    hush = voice_busy() ? 0 : hush + dt;
    bool ears = hush > 0.4f && !parrot_on(); /* the parrot hears speech, not breath or bangs */
    if (!ears) s.bang_wait = 0;
    if (ears && mic_blowing() && HEARS(PIP_F_BLOW) && !s.pet.asleep) react(PIP_OUCH, 0.6f, "blown"); /* someone blows on him: he screws his eyes up */
    if (!mic_on()) s.mic_t = 0; /* switched off and on again: the room's level is learnt anew */
    if (mic_on() && HEARS(PIP_F_NOISE)) { /* a bang: far over the room's level, all at once */
        float db = mic_db();
        if ((s.mic_t += dt) < 2) s.room_db = db; /* the meter settles first */
        if (s.bang_wait > 0) { /* held back a moment: a breath on the mic starts the same way */
            s.bang_db = fmaxf(s.bang_db, db);
            if ((s.bang_wait -= dt) <= 0 && !mic_blowing() && !s.pet.asleep) {
                pet_event(&s.pet, PET_FRIGHT);
                react(s.bang_db >= pet_tune.shock_db ? PIP_SHOCKED : PIP_AFRAID, 2.0f, "bang");
            }
        } else if (ears && s.mic_t >= 2 && db >= pet_tune.loud_db && db - s.room_db >= pet_tune.loud_jump && s.t - s.last_bang > 3 && !mic_blowing())
            s.bang_wait = 0.45f, s.bang_db = db, s.last_bang = s.t;
        s.room_db += (db - s.room_db) * (1 - expf(-dt / 4)); /* a loud room becomes the room */
    }
    s.greet_t -= dt;
    if (s.dark_in > 0 && (s.dark_in -= dt) <= 0) s.dark = true;
    if (s.dark != s.was_dark) { /* back from a sleep (of 2 s or more), there is room for a snack again */
        if (s.dark) s.dark_since = s.t;
        else if (s.t - s.dark_since >= 2) pet_peckish(&s.pet);
        s.was_dark = s.dark;
    }
    if (s.react_mood >= 0 && (s.react_left -= dt) <= 0) {
        s.react_mood = -1;
        if (s.meet_pending) {
            s.meet_pending = false;
            static const char *const said[PIP_MOOD_COUNT] = {[PIP_LOVE] = "likes you", [PIP_SHY] = "shy", [PIP_SUSPICIOUS] = "wary",
                                                             [PIP_ANGRY] = "dislikes you", [PIP_BELLIGERENT] = "dislikes you"};
            int r = pet_meet(&s.pet, (int)lv_rand(0, 99));
            react(r, 3.0f, said[r]);
        }
    }
    int mood = s.react_mood >= 0 ? s.react_mood : s.mood;
    if (mood != s.shown) {
        /* his own mood swings get a comment now and then, not every time */
        if (s.react_mood < 0 && s.t - s.last_voice > 15 && lv_rand(0, 100) < 35) say(mood_voice(mood));
        s.shown = mood;
        s.next_look = 0;
        s.squash.v -= 3.0f; /* anticipation: squash first, the spring overshoots into a stretch */
    }
    const mood_def_t *m = &moods[mood];
    /* waking up after power-on: out of black, sleepy and lopsided, a shake, then off he goes */
    static mood_def_t wake;
    if (s.intro >= 0) {
        float t = s.intro += dt;
        wake = moods[PIP_SLEEPY];
        wake.slow = 0.8f, wake.blink = 0.01f, wake.gy = 0.3f;
        if (t < 0.8f) wake.closed = 1;                                        /* still dark */
        else if (t < 3.0f) wake.closed = 1 - 0.6f * fminf(1, (t - 0.8f) / 1.6f), wake.lid_asym = 0.32f; /* one eye opens more */
        else if (t < 3.8f) {                                                  /* a shake to wake up */
            wake.closed = 0.25f, wake.lid_asym = 0.1f, wake.tremble = 3;
        } else {
            s.intro = -1;
            react(PIP_CHEEKY, 3.0f, "awake");
        }
        if (t >= 0.8f && t - dt < 0.8f) say(VOICE_YAWN);
        if (t >= 3.0f && t - dt < 3.0f) s.squash.v -= 4, say(VOICE_DIZZY);
        if (s.intro >= 0) m = &wake;
    }
    bool awake = m->closed < 1 && s.intro < 0;
    float rate = or1(m->look_rate), amp = or1(m->look_amp);

    if (awake && (s.next_blink -= dt) <= 0) {
        blink();
        s.next_blink = lv_rand(0, 100) < 15 ? 0.3f : frand(1.8f, 5.0f) / or1(m->blink);
    }
    float shut = 0;
    if (s.blink_t >= 0) {
        const float close = 0.07f, open = 0.14f;
        shut = fmaxf(s.blink_t < close ? s.blink_t / close : 1.0f - (s.blink_t - close) / open, 0);
        if ((s.blink_t += dt) > close + open) s.blink_t = -1;
    }
    float wink = 0;
    if (awake && m->wink > 0 && (s.next_wink -= dt) <= 0) { s.wink_t = 0; s.next_wink = m->wink * frand(0.7f, 1.3f); }
    if (s.wink_t >= 0) {
        wink = fmaxf(0, s.wink_t < 0.08f ? s.wink_t / 0.08f : s.wink_t < 0.25f ? 1 : 1 - (s.wink_t - 0.25f) / 0.15f);
        if ((s.wink_t += dt) > 0.4f) s.wink_t = -1;
    }
    if (mood == PIP_LOVE && (s.beat -= dt) <= 0) { s.squash.v += 2.2f; s.beat = 0.7f; } /* heartbeat */

    if (s.touching && !s.petting) {
        s.tgx = (s.fx - SCR / 2) / 160.0f;
        s.tgy = (s.fy - SCR / 2) / 160.0f;
    } else if (s.glance_left > 0 && awake) {
        s.glance_left -= dt;
        s.tgx = (s.glance_x - SCR / 2) / 160.0f;
        s.tgy = (s.glance_y - SCR / 2) / 160.0f;
        if (s.glance_left <= 0) s.next_look = frand(0.3f, 0.8f);
    } else if (mood == PIP_DIZZY) {
        s.tgx = cosf(s.t * 6) * 0.6f;
        s.tgy = sinf(s.t * 6) * 0.4f;
        s.idle_roll = sinf(s.t * 2.5f) * 0.25f;
    } else if ((s.next_look -= dt) <= 0) {
        bool centre = lv_rand(0, 100) < 25 || !awake;
        float nx = centre ? 0 : (lv_rand(0, 1) ? 1 : -1) * frand(0.4f, 1.1f) * amp, ny = centre ? 0 : frand(-0.6f, 0.6f) * amp;
        if (awake && fabsf(nx - s.tgx) > 0.9f && lv_rand(0, 100) < 50) blink(); /* big gaze shifts come with a blink */
        s.tgx = nx;
        s.tgy = ny;
        s.idle_roll = lv_rand(0, 100) < 25 ? frand(-0.12f, 0.12f) : 0; /* curious head tilt now and then */
        s.next_look = frand(0.5f, 2.2f) / rate;
    }
    if (awake && rate >= 0.2f && (s.next_micro -= dt) <= 0) {
        s.micro_x = frand(-0.08f, 0.08f);
        s.micro_y = frand(-0.06f, 0.06f);
        s.next_micro = frand(0.15f, 0.5f);
    }
    s.tgx = fmaxf(-1.2f, fminf(1.2f, s.tgx));
    s.tgy = fmaxf(-1.0f, fminf(1.0f, s.tgy));

    for (float left = dt; left > 0; left -= 1.0f / 120) step(fminf(left, 1.0f / 120), m, mood == PIP_DIZZY && s.intro < 0);
    lv_obj_set_flag(s.canvas, LV_OBJ_FLAG_HIDDEN, s.intro >= 0 && s.intro < 0.8f); /* black until he stirs */
    if (s.intro >= 3.0f) { /* the shake: the head whips side to side, fading out */
        float k = 1 - (s.intro - 3.0f) / 0.8f;
        s.head_yaw.x = sinf(s.intro * 34) * 0.45f * k, s.head_roll.x = sinf(s.intro * 27) * 0.25f * k;
    }
    s.t += dt;

    float cx = SCR / 2, cy = SCR / 2 - s.lift.x + sinf(s.t * (awake ? 1.6f : 0.9f)) * (awake ? 2.5f : 5.0f);
    float swing = sinf(s.t * 13); /* yes / no: the head swings about twice a second, the pupils stay on you */
    float hy = s.head_yaw.x + s.wag.x * swing, hp = s.head_pitch.x + s.nod.x * swing, hr = s.head_roll.x;
    float open = fmaxf(s.open.x, 0) * (1 - shut), sq = s.squash.x;
    float trem = fmaxf(s.tremble.x, 0), jx = frand(-1, 1) * trem, jy = frand(-1, 1) * trem;
    for (int i = 0; i < 2; i++) {
        float side = i ? 1.0f : -1.0f;
        shape_t cur;
        for (int j = 0; j < SHAPE_N; j++) ((float *)&cur)[j] = s.shape[i][j].x;
        const shape_t *sh = &cur;
        eye_t *e = &s.face.eye[i];
        float phi = hy + side * SPREAD;
        float k = EYE_SCALE * (1 + 0.35f * (cosf(phi) - 0.8525f)); /* cos(SPREAD): the far eye shrinks */
        float x0 = HEAD_R * sinf(phi), y0 = 240.0f * sinf(hp);

        if (i) k *= 1 + m->size_asym;
        e->w = sh->w * k * (1 + 0.12f * (1 - open)) * (1 - 0.5f * sq);
        e->h = sh->h * k * open * (1 + sq) * (i ? 1 - 0.95f * wink : 1);
        e->depth = sh->w * k * 0.5f; /* flatter discs foreshorten more when turned away */
        y0 += (sh->h * k - e->h) * 0.25f; /* closing settles toward the lower half */
        e->x = cx + x0 * cosf(hr) - y0 * sinf(hr) + jx + frand(-0.3f, 0.3f) * trem;
        e->y = cy + x0 * sinf(hr) + y0 * cosf(hr) + jy + frand(-0.3f, 0.3f) * trem;
        e->yaw = hy + side * SPREAD * 0.5f;
        e->pitch = hp;
        e->roll = hr - side * sh->roll;
        e->taper = sh->taper;
        e->lid = sh->lid;
        e->tilt = -side * sh->tilt;
        e->smile = sh->smile;
        /* dizzy: each pupil circles on its own, in opposite directions */
        float dz = s.dizzy.x * 0.45f, ph = s.t * 9 * side;
        e->look_x = fmaxf(-0.85f, fminf(0.85f, s.look_x.x - e->yaw + cosf(ph) * dz - side * m->cross));
        e->look_y = fmaxf(-0.7f, fminf(0.7f, s.look_y.x - hp + sinf(ph) * dz));
        e->pw = sh->pw;
        e->ph = sh->ph;
        e->square = sh->square;
        e->heart = sh->heart;
        e->glint = sh->glint;
        e->spiral = sh->spiral;
        e->veins = sh->veins;
        e->wet = sh->wet;
        e->wobble = 0.022f * fminf(e->w, e->h) * 0.5f;
        e->wob_t = s.t + i * 7.3f;

    }

    s.face.color = lv_color_to_u16(lv_color_make((uint8_t)(fminf(fmaxf(s.tint[0].x, 0), 1) * 255),
                                                 (uint8_t)(fminf(fmaxf(s.tint[1].x, 0), 1) * 255),
                                                 (uint8_t)(fminf(fmaxf(s.tint[2].x, 0), 1) * 255)));
    s.face.blush = fmaxf(s.blush.x, 0);
    /* the screen is dark: no rain, no bobbing "?" - they would keep LVGL drawing for nobody */
    effects(s.dark ? FX_NONE : m->fx, dt);
    const char *text = s.dark ? NULL : m->text;

    /* text above the eyes: swearing shakes, a question mark bobs */
    if (text != s.text_shown) {
        s.text_shown = text;
        lv_label_set_text(s.text, text ? text : "");
        lv_obj_set_style_text_color(s.text, lv_color_hex(m->text_color), 0);
    }
    if (text) {
        float bob = mood == PIP_SWEARING ? 0 : sinf(s.t * 3) * 6;
        lv_obj_align(s.text, LV_ALIGN_TOP_MID, (int)(jx * 2), 48 + (int)(bob + jy * 2));
    }

    /* keep the eyes inside the round screen: they move as a pair, so the one that hits the rim stops both */
    for (int pass = 0; pass < 3; pass++) {
        float mx = 0, my = 0, worst = 0;
        for (int i = 0; i < 2; i++) {
            eye_t *e = &s.face.eye[i];
            float dx = e->x - SCR / 2, dy = e->y - SCR / 2, d = sqrtf(dx * dx + dy * dy) + 1e-3f;
            float ea = e->w * 0.5f * (1 + fabsf(e->taper)), eb = e->h * 0.5f;
            float over = d + sqrtf(ea * dx * ea * dx + eb * dy * eb * dy) / d - (SCR / 2 - 8);
            if (over > worst) { worst = over; mx = -dx / d * over; my = -dy / d * over; }
        }
        if (worst <= 0) break;
        for (int i = 0; i < 2; i++) s.face.eye[i].x += mx, s.face.eye[i].y += my;
    }
}

/* LVGL redraws where an eye or a cheek was and is, a box each: boxes far apart stay apart, so the black between
   the eyes is not copied to the screen again */
static void redraw(const face_rect_t *was, const face_rect_t *now)
{
    for (int i = 0; i < 4; i++) {
        face_rect_t a = was[i].x2 >= was[i].x1 ? was[i] : now[i], b = now[i].x2 >= now[i].x1 ? now[i] : a;
        if (a.x2 < a.x1) continue;
        lv_area_t r = {LV_MIN(a.x1, b.x1), LV_MIN(a.y1, b.y1), LV_MAX(a.x2, b.x2), LV_MAX(a.y2, b.y2)};
        lv_obj_invalidate_area(s.canvas, &r);
    }
}

/* how long frames take: smoothed, and the worst of each second with what was on then */
#define WORST_S 8
typedef struct { uint32_t sec; float ms; int mood; const char *reaction; } worst_t;
static worst_t worst[WORST_S];

/* ---------- developer mode: the wireframe and numbers under the skin, to show how he is made ---------- */
static struct {
    bool on;
    lv_obj_t *top, *bot;
    int frames;
    uint32_t since;
    float fps;
    char note[96];
} dev;
#define DEV_GREEN 0x34C759
#define DEV_PINK 0xFF2D95

/* The wireframe is plotted straight into the face's buffer, clipped to the boxes the renderer paints anyway (they are
   wiped with the next frame): no extra LVGL drawing, no extra area to refresh. */
static uint16_t *dev_px;
static face_rect_t dev_clip[4];
static uint16_t dev_ink(uint32_t rgb)
{
    uint16_t c = (uint16_t)(((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x07E0) | ((rgb >> 3) & 0x001F));
    return s.face.swapped ? (uint16_t)(c << 8 | c >> 8) : c;
}

static void dev_dot(int x, int y, uint16_t c)
{
    for (int i = 0; i < 4; i++) {
        const face_rect_t *r = &dev_clip[i];
        if (x >= r->x1 && x <= r->x2 && y >= r->y1 && y <= r->y2) { dev_px[y * SCR + x] = c; return; }
    }
}

static void dev_line(float x1, float y1, float x2, float y2, uint16_t c, bool thick)
{
    int n = (int)fmaxf(fabsf(x2 - x1), fabsf(y2 - y1)) + 1;
    for (int k = 0; k <= n; k++) {
        int x = (int)(x1 + (x2 - x1) * k / n), y = (int)(y1 + (y2 - y1) * k / n);
        dev_dot(x, y, c);
        if (thick) dev_dot(x + 1, y, c), dev_dot(x, y + 1, c);
    }
}

static void dev_paint(uint16_t *px, const face_rect_t *clip)
{
    if (!dev.on) return;
    dev_px = px;
    memcpy(dev_clip, clip, sizeof dev_clip);
    uint16_t green = dev_ink(DEV_GREEN), white = dev_ink(0xFFFFFF), pink = dev_ink(DEV_PINK);
    for (int i = 0; i < 2; i++) {
        const eye_t *eye = &s.face.eye[i];
        float a = eye->w * 0.5f, b = eye->h * 0.5f, c = cosf(eye->roll), sn = sinf(eye->roll), px0 = 0, py0 = 0;
        for (int k = 0; k <= 32; k++) { /* the outline the shape springs toward */
            float t = k * 6.2831853f / 32, x = cosf(t) * a, y = sinf(t) * b;
            float X = eye->x + x * c - y * sn, Y = eye->y + x * sn + y * c;
            if (k) dev_line(px0, py0, X, Y, green, true);
            px0 = X, py0 = Y;
        }
        float ly = eye->y - b + eye->lid * eye->h; /* the lid */
        dev_line(eye->x - a, ly - eye->tilt * a, eye->x + a, ly + eye->tilt * a, green, true);
        float gx = eye->x + sinf(eye->look_x) * a, gy = eye->y + sinf(eye->look_y) * b; /* the gaze */
        dev_line(eye->x, eye->y, gx, gy, white, false);
        dev_line(gx - 8, gy, gx + 8, gy, white, false), dev_line(gx, gy - 8, gx, gy + 8, white, false);
    }
    for (int i = 0; i < 4; i++) { /* what the renderer repainted */
        const face_rect_t *r = &clip[i];
        if (r->x2 < r->x1) continue;
        dev_line(r->x1, r->y1, r->x2, r->y1, pink, false), dev_line(r->x2, r->y1, r->x2, r->y2, pink, false);
        dev_line(r->x2, r->y2, r->x1, r->y2, pink, false), dev_line(r->x1, r->y2, r->x1, r->y1, pink, false);
    }
}

static void dev_text(void)
{
    static const char *const why[] = {"сон", "карточка дня", "тело", "послевкусие", "нужда", "ночь", "занят", "палитра"};
    pet_why_t w;
    pet_mood_why(&s.pet, s.tz, &w);
    char t[160], b[200];
    snprintf(t, sizeof t, "DEV MODE\n%.0f к/с  кадр %.0f мс\n%s%s%s  <- %s", dev.fps, s.frame_ms, moods[s.shown].name,
             s.react_mood >= 0 ? " / " : "", s.react_mood >= 0 ? s.react_name : "", w.kind >= 0 && w.kind < 8 ? why[w.kind] : "?");
    snprintf(b, sizeof b, "наклон %+.1f %+.1f\nтряска %.1f  мик %.0f дБ  бат %d%%%s%s", s.imu.tilt_x, s.imu.tilt_y, s.imu.energy,
             mic_on() ? mic_db() : 0.0f, s.bat_pct, dev.note[0] ? "\n" : "", dev.note);
    lv_label_set_text(dev.top, t);
    lv_label_set_text(dev.bot, b);
}

static void dev_frame(void) /* each shown frame: count it, and redraw the wireframe where it was and is */
{
    if (!dev.on) return;
    dev.frames++;
    if (lv_tick_elaps(dev.since) >= 500) {
        dev.fps = dev.frames * 1000.0f / lv_tick_elaps(dev.since), dev.frames = 0, dev.since = lv_tick_get();
        dev_text();
    }
}

void pip_dev(bool on)
{
    dev.on = on;
    lv_obj_set_flag(dev.top, LV_OBJ_FLAG_HIDDEN, !on);
    lv_obj_set_flag(dev.bot, LV_OBJ_FLAG_HIDDEN, !on);
    dev.since = lv_tick_get(), dev.frames = 0;
    if (on) dev_text();
}
bool pip_dev_on(void) { return dev.on; }
void pip_dev_note(const char *line) { snprintf(dev.note, sizeof dev.note, "%s", line); }

static void dev_create(lv_obj_t *parent)
{
    for (int i = 0; i < 2; i++) {
        lv_obj_t *t = lv_label_create(parent);
        lv_obj_set_style_text_font(t, th->tiny, 0);
        lv_obj_set_style_text_color(t, lv_color_hex(DEV_GREEN), 0);
        lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_width(t, 330);
        lv_obj_align(t, i ? LV_ALIGN_BOTTOM_MID : LV_ALIGN_TOP_MID, 0, i ? -18 : 26);
        lv_obj_remove_flag(t, LV_OBJ_FLAG_CLICKABLE);
        if (i) dev.bot = t;
        else dev.top = t;
    }
    pip_dev(false);
}

static void frame_took(float ms)
{
    s.frame_ms += (ms - s.frame_ms) * 0.1f;
    dev_frame();
    uint32_t sec = lv_tick_get() / 1000;
    if (worst[sec % WORST_S].sec != sec || ms > worst[sec % WORST_S].ms)
        worst[sec % WORST_S] = (worst_t){sec, ms, s.shown, s.react_mood >= 0 ? s.react_name : ""};
}

float pip_frame_worst(int secs, const char **mood, const char **reaction)
{
    uint32_t now = lv_tick_get() / 1000;
    int k = -1;
    for (int i = 0; i < WORST_S; i++)
        if (now - worst[i].sec < (uint32_t)secs && worst[i].ms > 0 && (k < 0 || worst[i].ms > worst[k].ms)) k = i;
    if (mood) *mood = k < 0 ? "" : moods[worst[k].mood].name;
    if (reaction) *reaction = k < 0 ? "" : worst[k].reaction;
    return k < 0 ? 0 : worst[k].ms;
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    uint32_t el = lv_tick_elaps(s.last_tick);
    s.last_tick = lv_tick_get();
    update(fminf(el / 1000.0f, 0.1f));
    if (s.dark || lv_obj_get_screen(s.canvas) != lv_screen_active()) { /* dark, or an app is open: keep living, skip drawing */
        s.last_swap = lv_tick_get(); /* and the time away is no slow frame */
        return;
    }
    if (face_start) { /* the firmware draws the next frame in the background while LVGL shows this one */
        if (face_busy) return;
        if (s.pending) { /* it is ready: swap the canvases and redraw where the eyes were and are */
            uint8_t *d = s.buf->data;
            s.buf->data = s.back->data, s.back->data = d;
            dev_paint((uint16_t *)s.buf->data, s.rface.drawn);
            redraw(s.front_rects, s.rface.drawn);
            memcpy(s.back_rects, s.front_rects, sizeof s.back_rects);
            memcpy(s.front_rects, s.rface.drawn, sizeof s.front_rects);
            s.pending = false;
            frame_took((float)lv_tick_elaps(s.last_swap));
            s.last_swap = lv_tick_get();
        }
        if (s.eco && lv_tick_elaps(s.last_draw) < ECO_FRAME_MS) return; /* the cores rest until the next frame is due */
        s.last_draw = lv_tick_get();
        s.rface = s.face; /* this moment's eyes, drawn over what the back canvas held two frames ago */
        memcpy(s.rface.drawn, s.back_rects, sizeof s.rface.drawn);
        s.pending = true;
        face_start(&s.rface, (uint16_t *)s.back->data, SCR, SCR);
        return;
    }
    if (s.eco && lv_tick_elaps(s.last_draw) < ECO_FRAME_MS) return;
    s.last_draw = lv_tick_get();
    face_rect_t was[4];
    memcpy(was, s.face.drawn, sizeof was);
    face_draw(&s.face, (uint16_t *)s.buf->data, SCR, SCR);
    dev_paint((uint16_t *)s.buf->data, s.face.drawn);
    redraw(was, s.face.drawn);
    frame_took((float)lv_tick_elaps(s.last_tick));
}

/* tap = poke, press and stroke = pet, press and hold = Pip looks at the finger; held still a moment: the action panel */
static void touch_cb(lv_event_t *e)
{
    if (locked) return; /* the screen is off and stays off */
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING) {
        lv_point_t p;
        lv_indev_get_point(lv_indev_active(), &p);
        float d = code == LV_EVENT_PRESSED ? 0 : hypotf(p.x - s.fx, p.y - s.fy);
        s.fx = p.x;
        s.fy = p.y;
        s.path += d;
        if (d > 1.5f) s.pet_recent = 0.3f;
        wash_rub(s.fx, s.fy, d); /* muddy: the finger scrubs */
        if (lv_tick_elaps(s.press_tick) > 450 && s.path > 80 && !ml.on) s.petting = true; /* quicker is a swipe */
        if (code == LV_EVENT_PRESSING && !ml.on && !tk.on && !s.petting && hypotf(s.fx - s.sx, s.fy - s.sy) < 20 && lv_tick_elaps(s.press_tick) >= HOLD_MS)
            panel_open(); /* held still: the actions */
    }
    if (code == LV_EVENT_PRESSED) {
        pip_seen();
        s.sx = s.fx, s.sy = s.fy;
        s.press_tick = lv_tick_get();
        s.touching = true;
        s.petting = false;
        s.path = s.pet_total = 0;
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        s.touching = false;
        s.next_look = frand(0.4f, 1.0f);
        float dx = s.fx - s.sx, dy = s.fy - s.sy;
        uint32_t ms = lv_tick_elaps(s.press_tick);
        /* a quick one-way flick is a swipe to the apps; slow back-and-forth strokes stay petting */
        bool swipe = ms < 450 && fabsf(dx) > 110 && fabsf(dy) < fabsf(dx) * 0.6f && s.path < fabsf(dx) * 1.4f;
        if (code == LV_EVENT_RELEASED && swipe && s.on_swipe) s.on_swipe(dx < 0 ? -1 : 1);
        else if (code == LV_EVENT_RELEASED && ms < TAP_MS && s.path < 25 && !ml.on) poke();
    }
}

void pip_create(lv_obj_t *parent)
{
    lv_obj_set_style_bg_color(parent, lv_color_black(), 0);
    lv_obj_remove_flag(parent, LV_OBJ_FLAG_SCROLLABLE); /* food and crumbs fly past the rim: no scrollbar for them */

    /* the face is drawn in the screen's own byte order (the board's panel takes RGB565 swapped): LVGL then copies it
       to the frame as it is, without a pass swapping every pixel */
    s.face.swapped = lv_display_get_color_format(NULL) == LV_COLOR_FORMAT_RGB565_SWAPPED;
    lv_color_format_t cf = s.face.swapped ? LV_COLOR_FORMAT_RGB565_SWAPPED : LV_COLOR_FORMAT_RGB565;
    s.buf = lv_draw_buf_create(SCR, SCR, cf, 0);
    LV_ASSERT_MALLOC(s.buf);
    lv_draw_buf_clear(s.buf, NULL);
    if (face_start) {
        s.back = lv_draw_buf_create(SCR, SCR, cf, 0);
        LV_ASSERT_MALLOC(s.back);
        lv_draw_buf_clear(s.back, NULL);
        for (int i = 0; i < 4; i++) s.front_rects[i] = s.back_rects[i] = (face_rect_t){0, 0, -1, -1};
    }
    s.canvas = lv_canvas_create(parent);
    lv_canvas_set_draw_buf(s.canvas, s.buf);
    lv_obj_add_flag(s.canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s.canvas, touch_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s.canvas, touch_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(s.canvas, touch_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(s.canvas, touch_cb, LV_EVENT_PRESS_LOST, NULL);
    dev_create(parent); /* over the canvas */

    s.face.color = 0xFFFF;
    s.face.pupil_color = 0x18C3; /* #1C1C1C: a touch above black so a pupil at the rim still reads on AMOLED */
    s.face.heart_color = 0xFA2F; /* #FF4479 */
    s.face.shading = 0; /* flat whites: the soft shadow crescent cost a third of the ESP32 frame */
    s.face.blush_color = 0xFBD4; /* #FF7AA0 */
    shape_t start = mood_shape(&moods[0]);
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < SHAPE_N; j++) s.shape[i][j].x = ((const float *)&start)[j];
    for (int c = 0; c < 3; c++) s.tint[c].x = 1;

    s.face.vein_color = 0xD9A7;  /* #D8343A */
    s.face.water_color = 0xAEDF; /* #A8D8FF */
    s.wink_t = -1;

    s.rain_cloud = sprite(parent, 170, 80, doodle_rain_cloud);
    for (int i = 0; i < N_DROPS; i++) {
        lv_obj_t *d = drops[i].o = lv_obj_create(parent);
        lv_obj_remove_style_all(d);
        lv_obj_set_size(d, 3, 16);
        lv_obj_set_style_radius(d, 2, 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(d, lv_color_hex(0x9CC4FF), 0);
        lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN);
    }
    for (int i = 0; i < N_SWEAR; i++) {
        lv_obj_t *l = swear[i].o = lv_label_create(parent);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_48, 0);
        lv_obj_set_size(l, 60, 58);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
    }

    s.text = lv_label_create(parent);
    lv_obj_set_style_text_font(s.text, &lv_font_montserrat_48, 0);
    lv_label_set_text(s.text, "");
    s.open.x = 1;
    s.react_mood = -1;
    s.auto_mood = true;
    s.blink_t = -1;
    s.next_blink = 2;
    s.last_tick = lv_tick_get();
    lv_timer_create(tick_cb, face_start ? 4 : 16, NULL); /* in the background mode a finished frame is picked up quickly */
}

void pip_glance(float x, float y, float secs)
{
    s.glance_x = x, s.glance_y = y, s.glance_left = secs;
}

void pip_pet_rebase(int64_t now)
{
    s.pet.last = now;
}
