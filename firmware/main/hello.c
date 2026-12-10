/* «Привет»: Espressif's ESP-SR listens for it with MultiNet7 (English; the model sits in the "model" partition and is
   flashed with the firmware). The word is spelled to English letter-to-sound rules a few ways, close to how «привет»
   sounds. It runs only while Pip's face is lit and someone is speaking: the mic task hands every buffer over
   (hello_feed), a level gate opens on a voice (with a quarter second of what came before), and MultiNet gets about
   three seconds of it, levelled to a steady loudness (MultiNet normally sits behind Espressif's AGC).
   While it listens the task runs above the face renderer on core 1: a recogniser that falls behind loses audio and
   hears nothing. `hello` on the debug link prints what it is doing; `hello thr 0.3` changes the threshold. */
#include "board.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_mn_iface.h"
#include "esp_mn_models.h"
#include "esp_mn_speech_commands.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "model_path.h"
#include "pip.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static const char *TAG = "hello";
/* «привет» [prʲɪˈvʲet] straight as MultiNet7 phonemes (ARPAbet in ESP-SR's one-letter code, tool/multinet_g2p.py:
   P R B V T Y as is, IH g, IY m, AH c, EH f, EY d): the English letter-to-sound rules made "privet" sound English, and
   it only answered to an English accent. Each variant needs a grapheme of its own (MultiNet keys commands by it). */
static const char *const PRIVET[][2] = {
    {"privet ih eh", "PRgVfT"},   {"privet iy eh", "PRmVfT"},   {"privet ih yeh", "PRgVYfT"}, {"privet iy yeh", "PRmVYfT"},
    {"privet ah eh", "PRcVfT"},   {"privet ih ey", "PRgVdT"},   {"privet iy ey", "PRmVdT"},   {"privet b ih", "BRgVfT"},
    {"privet b iy y", "BRmVYfT"}, {"privet no r", "PgVfT"},     {"privet no t", "PRgVf"},     {"privet iy no t", "PRmVYf"},
};
/* and English greetings by their spelling: they say hello as well */
static const char *const SPELLINGS[] = {"hello", "hello pip", "hi pip", "hey pip", "privet", "pree vet"};

/* command 2, a fright: «руки вверх» [ruki vverx] and «пиу-пиу» by their sounds (UW o, K K, HH h), "hands up" and
   "pew pew" by their spelling → pip_hands_up() */
static const char *const HANDS_UP[][2] = {
    {"ruki vverh", "RoKmVfRh"},  {"ruki vverh v", "RoKmVVfRh"}, {"ruki vverh k", "RoKmVfRK"}, {"ruki vverh ih", "RoKgVfRh"},
    {"ruki verh y", "RoKmVYfRh"}, {"piu piu", "PmoPmo"},         {"piu piu y", "PYoPYo"},     {"piu piu iy y", "PmYoPmYo"},
    {"piu", "PmYo"},
};
static const char *const HANDS_UP_SPELLINGS[] = {"hands up", "pew pew"};
#define LISTEN_MS 3000
#define PREROLL 10  /* chunks kept from before the voice (~0.3 s) */
#define HELLO_PSRAM_NEED (3300 * 1024) /* MultiNet7 takes ~2920 KB of PSRAM (Espressif's benchmark), plus room */
#define HELLO_INTERNAL_NEED (30 * 1024) /* and ~18 KB of internal RAM, which BLE and the display DMA need too */
#define PRIO_IDLE 2
#define PRIO_LISTEN 7 /* above the face worker (6) on core 1 */

static StreamBufferHandle_t sb;
static volatile bool ready, on;
static const esp_mn_iface_t *mn;
static model_iface_data_t *md;
static struct {
    const char *state;               /* "loading", "no model", "no memory", "ready", "released …" */
    float floor, rms_max, gain, thr;
    int gates, heard, drops, chunks, timeouts, quiet; /* windows MultiNet gave up on / that ran out silent */
    char last[64];
    char models[48];  /* what the loader found: "count:last name" */
    char mem[48];     /* what the model took, or why it is not loaded */
} st = {.state = "loading", .floor = 300, .gain = 8, .thr = 0.10f};

void hello_feed(const int16_t *s, int n)
{
    if (!ready || !on) return;
    if (xStreamBufferSend(sb, s, n * sizeof *s, 0) < n * sizeof *s) st.drops++; /* never wait in the mic task */
}

void hello_listen(bool yes) { on = yes; }

void hello_threshold(float t)
{
    st.thr = t;
    if (md) mn->set_det_threshold(md, t);
}

void hello_status(char *out, int n)
{
    snprintf(out, n, "hello: %s, %s, room %.0f, loudest %.0f, gain %.1f, thr %.2f, voices %d (timeout %d, no result %d), heard %d, dropped %d, chunks %d, last \"%s\", models %s, %s",
             st.state, on ? "listening" : "off (needs his face lit, Слух on, no eco)", st.floor, st.rms_max, st.gain, st.thr, st.gates, st.timeouts, st.quiet,
             st.heard, st.drops, st.chunks, st.last, st.models, st.mem);
    st.rms_max = 0;
}

static void level(int16_t *buf, int n, float rms) /* a slow AGC to a steady speaking level (the mics are quiet: x30 at most) */
{
    if (rms > 100) st.gain += (fminf(30, fmaxf(1, 3000 / rms)) - st.gain) * 0.15f;
    for (int i = 0; i < n; i++) {
        float v = buf[i] * st.gain;
        buf[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
}

static void models_report(srmodel_list_t *models) /* what the loader saw, next to what the flash holds */
{
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "model");
    uint8_t head[40] = {0};
    if (part) esp_partition_read(part, 0, head, sizeof head);
    ESP_LOGI(TAG, "model partition %s at 0x%lx: %02x %02x %02x %02x '%.8s' / loader: %d models", part ? "found" : "missing",
             part ? (unsigned long)part->address : 0, head[0], head[1], head[2], head[3], (char *)head + 4,
             models ? models->num : -1);
    for (int i = 0; models && i < models->num && i < 8; i++)
        ESP_LOGI(TAG, "  model %d: '%s'", i, models->model_name[i] ? models->model_name[i] : "(null)");
    snprintf(st.models, sizeof st.models, "%d:%s", models ? models->num : -1,
             models && models->num > 0 && models->model_name[models->num - 1] ? models->model_name[models->num - 1] : "-");
}

/* the model takes ~3 MB of PSRAM: it is loaded while Pip is on screen and freed before any app opens
   (hello_release, from shell_on_open), so the aquarium, the clock faces and the dice get that memory back */
static SemaphoreHandle_t lock;
static char *name;
static int16_t *buf, *ring;
static int chunk, rate;
static uint32_t tried_at;

static bool load(void) /* under lock */
{
    size_t psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM), internal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (psram < HELLO_PSRAM_NEED || internal < HELLO_INTERNAL_NEED) { /* MultiNet does not check its allocations */
        st.state = "no memory";
        snprintf(st.mem, sizeof st.mem, "psram %uK, internal %uK", (unsigned)(psram / 1024), (unsigned)(internal / 1024));
        ESP_LOGW(TAG, "PSRAM %u KB (needs %u), internal %u KB (needs %u): not now", (unsigned)(psram / 1024),
                 (unsigned)(HELLO_PSRAM_NEED / 1024), (unsigned)(internal / 1024), (unsigned)(HELLO_INTERNAL_NEED / 1024));
        return false;
    }
    md = mn->create(name, 6000);
    if (!md) { st.state = "no model"; return false; }
    esp_mn_commands_alloc(mn, md);
    esp_mn_commands_clear();
    for (unsigned i = 0; i < sizeof PRIVET / sizeof PRIVET[0]; i++)
        if (esp_mn_commands_phoneme_add(1, PRIVET[i][0], PRIVET[i][1]) != ESP_OK) ESP_LOGW(TAG, "not taken: %s", PRIVET[i][1]);
    for (unsigned i = 0; i < sizeof SPELLINGS / sizeof SPELLINGS[0]; i++)
        if (esp_mn_commands_add(1, SPELLINGS[i]) != ESP_OK) ESP_LOGW(TAG, "not taken: %s", SPELLINGS[i]);
    for (unsigned i = 0; i < sizeof HANDS_UP / sizeof HANDS_UP[0]; i++)
        if (esp_mn_commands_phoneme_add(2, HANDS_UP[i][0], HANDS_UP[i][1]) != ESP_OK) ESP_LOGW(TAG, "not taken: %s", HANDS_UP[i][1]);
    for (unsigned i = 0; i < sizeof HANDS_UP_SPELLINGS / sizeof HANDS_UP_SPELLINGS[0]; i++)
        if (esp_mn_commands_add(2, HANDS_UP_SPELLINGS[i]) != ESP_OK) ESP_LOGW(TAG, "not taken: %s", HANDS_UP_SPELLINGS[i]);
    esp_mn_error_t *err = esp_mn_commands_update();
    if (err && err->num) ESP_LOGW(TAG, "%d spellings not understood", err->num);
    mn->set_det_threshold(md, st.thr);
    chunk = mn->get_samp_chunksize(md), rate = mn->get_samp_rate(md);
    if (!buf) buf = heap_caps_malloc(chunk * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!ring) ring = heap_caps_malloc(chunk * 2 * PREROLL, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    /* in PSRAM: a plain stream buffer comes from the FreeRTOS heap, which is internal RAM only */
    if (!sb) sb = xStreamBufferCreateWithCaps(chunk * 2 * 24, chunk * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf || !ring || !sb) {
        ESP_LOGW(TAG, "out of memory (buf %p, ring %p, stream %p)", buf, ring, sb);
        esp_mn_commands_free(), mn->destroy(md), md = NULL;
        st.state = "out of memory";
        return false;
    }
    snprintf(st.mem, sizeof st.mem, "took psram %uK, internal %uK",
             (unsigned)((psram - heap_caps_get_free_size(MALLOC_CAP_SPIRAM)) / 1024),
             (unsigned)((internal - heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)) / 1024));
    ESP_LOGI(TAG, "%s ready (%s): %d-sample chunks at %d Hz", name, st.mem, chunk, rate);
    st.state = "ready";
    xStreamBufferReset(sb);
    ready = true;
    return true;
}

void hello_release(void)
{
    if (!lock) return;
    xSemaphoreTake(lock, portMAX_DELAY); /* waits out a detect, or a load (~1 s) */
    if (md) {
        ready = false;
        esp_mn_commands_free();
        mn->destroy(md), md = NULL;
        st.state = "released (an app is open)";
        ESP_LOGI(TAG, "model freed for an app: psram %u KB free", (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
    }
    tried_at = xTaskGetTickCount();
    xSemaphoreGive(lock);
}

static void hello_task(void *arg)
{
    (void)arg;
    srmodel_list_t *models = esp_srmodel_init("model");
    name = models ? esp_srmodel_filter(models, ESP_MN_PREFIX, ESP_MN_ENGLISH) : NULL;
    models_report(models);
    for (int i = 0; !name && models && i < models->num; i++) /* the filter missed it: take any MultiNet by hand */
        if (models->model_name[i] && strncmp(models->model_name[i], "mn", 2) == 0) name = models->model_name[i];
    mn = name ? esp_mn_handle_from_name(name) : NULL;
    if (!mn) {
        st.state = "no model";
        ESP_LOGW(TAG, "no speech model (the model partition is empty?): no «Привет»");
        vTaskDelete(NULL);
    }
    lock = xSemaphoreCreateMutex();
    int head = 0, filled = 0, left = 0;
    for (;;) {
        if (!md) { /* load when Pip is on screen and listening; again after an app, a few seconds apart */
            uint32_t now = xTaskGetTickCount();
            if (on && now - tried_at > pdMS_TO_TICKS(3000)) {
                xSemaphoreTake(lock, portMAX_DELAY);
                tried_at = now;
                if (on && !md) load();
                xSemaphoreGive(lock);
                head = filled = left = 0;
            }
            if (!md) { vTaskDelay(pdMS_TO_TICKS(300)); continue; }
        }
        size_t got = 0;
        while (got < (size_t)chunk * 2 && md) {
            size_t n = xStreamBufferReceive(sb, (uint8_t *)buf + got, chunk * 2 - got, pdMS_TO_TICKS(500));
            got += n;
            if (!n && !on) break;
        }
        if (got < (size_t)chunk * 2) continue;
        st.chunks++;
        float e = 0;
        for (int i = 0; i < chunk; i++) e += (float)buf[i] * buf[i];
        float rms = sqrtf(e / chunk);
        st.rms_max = fmaxf(st.rms_max, rms);
        if (left <= 0) {
            if (rms > fmaxf(st.floor * 3, 120)) { /* a voice: listen, starting with what came just before it */
                left = LISTEN_MS * rate / 1000 / chunk, st.gates++;
                vTaskPrioritySet(NULL, PRIO_LISTEN);
                xSemaphoreTake(lock, portMAX_DELAY);
                if (md) {
                    mn->clean(md);
                    for (int k = 0; k < filled; k++) {
                        int16_t *c = ring + ((head - filled + k + PREROLL) % PREROLL) * chunk;
                        level(c, chunk, rms);
                        mn->detect(md, c);
                    }
                }
                xSemaphoreGive(lock);
                filled = 0;
            } else {
                st.floor += (rms - st.floor) * (rms < st.floor ? 0.2f : 0.02f); /* falls fast, rises slowly */
                memcpy(ring + head * chunk, buf, chunk * 2), head = (head + 1) % PREROLL;
                if (filled < PREROLL) filled++;
                continue;
            }
        }
        left--;
        level(buf, chunk, rms);
        int heard = 0; /* 1: «привет», 2: «руки вверх» */
        xSemaphoreTake(lock, portMAX_DELAY);
        if (!md) left = 0;
        else {
            esp_mn_state_t r = mn->detect(md, buf);
            if (r == ESP_MN_STATE_DETECTED) {
                esp_mn_results_t *res = mn->get_results(md);
                snprintf(st.last, sizeof st.last, "%.40s %.2f", res->num ? res->string : "?", res->num ? res->prob[0] : 0);
                ESP_LOGI(TAG, "heard: %s", st.last);
                heard = res->num > 0 ? res->command_id[0] : 0;
                left = 0;
            } else if (r == ESP_MN_STATE_TIMEOUT) left = 0, st.timeouts++;
            else if (left <= 0) st.quiet++;
            if (left <= 0) mn->clean(md);
        }
        xSemaphoreGive(lock);
        if (left <= 0) vTaskPrioritySet(NULL, PRIO_IDLE);
        if (heard == 1 || heard == 2) { /* outside the lock: the UI task may be waiting for it in hello_release */
            st.heard++;
            ui_lock();
            if (heard == 1) pip_hello();
            else pip_hands_up();
            ui_unlock();
        }
    }
}

void hello_start(void)
{
    xTaskCreatePinnedToCore(hello_task, "hello", 8192, NULL, PRIO_IDLE, NULL, 1);
}
