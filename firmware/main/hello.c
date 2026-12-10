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
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "model_path.h"
#include "pip.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static const char *TAG = "hello";
static const char *const SPELLINGS[] = {"privet", "pree vet", "pree vyet", "pri vet", "privyet", "pre vet", "pree yet"};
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
    const char *state;               /* "loading", "no model", "ready" */
    float floor, rms_max, gain, thr;
    int gates, heard, drops, chunks;
    char last[64];
    char models[48];  /* what the loader found: "count:last name" */
} st = {.state = "loading", .floor = 300, .gain = 1, .thr = 0.25f};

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
    snprintf(out, n, "hello: %s, %s, room %.0f, loudest %.0f, gain %.1f, thr %.2f, voices %d, heard %d, dropped %d, chunks %d, last \"%s\", models %s",
             st.state, on ? "listening" : "off (needs his face lit, Слух on, no eco)", st.floor, st.rms_max, st.gain, st.thr, st.gates,
             st.heard, st.drops, st.chunks, st.last, st.models);
    st.rms_max = 0;
}

static void level(int16_t *buf, int n, float rms) /* a slow AGC to a steady speaking level */
{
    if (rms > 200) st.gain += (fminf(10, fmaxf(1, 3000 / rms)) - st.gain) * 0.15f;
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

static void hello_task(void *arg)
{
    (void)arg;
    srmodel_list_t *models = esp_srmodel_init("model");
    char *name = models ? esp_srmodel_filter(models, ESP_MN_PREFIX, ESP_MN_ENGLISH) : NULL;
    models_report(models);
    for (int i = 0; !name && models && i < models->num; i++) /* the filter missed it: take any MultiNet by hand */
        if (models->model_name[i] && strncmp(models->model_name[i], "mn", 2) == 0) name = models->model_name[i];
    mn = name ? esp_mn_handle_from_name(name) : NULL;
    /* MultiNet does not check its own allocations: with too little PSRAM it crashes the chip on every boot */
    size_t psram = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM), psram_all = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    ESP_LOGI(TAG, "psram before MultiNet: %u free, %u in one block", (unsigned)psram_all, (unsigned)psram);
    size_t internal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    ESP_LOGI(TAG, "internal RAM before MultiNet: %u free", (unsigned)internal);
    if (mn && (psram_all < HELLO_PSRAM_NEED || internal < HELLO_INTERNAL_NEED)) {
        snprintf(st.models + strlen(st.models), sizeof st.models - strlen(st.models), " psram %uK int %uK",
                 (unsigned)(psram_all / 1024), (unsigned)(internal / 1024));
        st.state = "no memory";
        ESP_LOGW(TAG, "PSRAM %u KB (needs %u), internal %u KB (needs %u): no «Привет»", (unsigned)(psram_all / 1024),
                 (unsigned)(HELLO_PSRAM_NEED / 1024), (unsigned)(internal / 1024), (unsigned)(HELLO_INTERNAL_NEED / 1024));
        vTaskDelete(NULL);
    }
    md = mn ? mn->create(name, 6000) : NULL;
    if (md) ESP_LOGI(TAG, "MultiNet took %u KB of PSRAM, %u KB of internal RAM",
                     (unsigned)((psram_all - heap_caps_get_free_size(MALLOC_CAP_SPIRAM)) / 1024),
                     (unsigned)((internal - heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)) / 1024));
    if (!md) {
        st.state = "no model";
        ESP_LOGW(TAG, "no speech model (%s): no «Привет»", name ? name : "the model partition is empty");
        vTaskDelete(NULL);
    }
    esp_mn_commands_alloc(mn, md);
    esp_mn_commands_clear();
    for (unsigned i = 0; i < sizeof SPELLINGS / sizeof SPELLINGS[0]; i++)
        if (esp_mn_commands_add(1, SPELLINGS[i]) != ESP_OK) ESP_LOGW(TAG, "not taken: %s", SPELLINGS[i]);
    esp_mn_error_t *err = esp_mn_commands_update();
    if (err && err->num) ESP_LOGW(TAG, "%d spellings not understood", err->num);
    mn->set_det_threshold(md, st.thr);
    int chunk = mn->get_samp_chunksize(md), rate = mn->get_samp_rate(md);
    int16_t *buf = heap_caps_malloc(chunk * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int16_t *ring = heap_caps_malloc(chunk * 2 * PREROLL, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    sb = xStreamBufferCreate(chunk * 2 * 24, chunk * 2);
    if (!buf || !ring || !sb) {
        st.state = "out of memory";
        ESP_LOGW(TAG, "out of memory");
        vTaskDelete(NULL);
    }
    ESP_LOGI(TAG, "%s ready: %d-sample chunks at %d Hz", name, chunk, rate);
    st.state = "ready";
    ready = true;
    int head = 0, filled = 0, left = 0, per_listen = LISTEN_MS * rate / 1000 / chunk;
    for (;;) {
        size_t got = 0;
        while (got < (size_t)chunk * 2) got += xStreamBufferReceive(sb, (uint8_t *)buf + got, chunk * 2 - got, portMAX_DELAY);
        st.chunks++;
        float e = 0;
        for (int i = 0; i < chunk; i++) e += (float)buf[i] * buf[i];
        float rms = sqrtf(e / chunk);
        st.rms_max = fmaxf(st.rms_max, rms);
        if (left <= 0) {
            if (rms > fmaxf(st.floor * 2.5f, 250)) { /* a voice: listen, starting with what came just before it */
                left = per_listen, st.gates++;
                vTaskPrioritySet(NULL, PRIO_LISTEN);
                mn->clean(md);
                for (int k = 0; k < filled; k++) {
                    int16_t *c = ring + ((head - filled + k + PREROLL) % PREROLL) * chunk;
                    level(c, chunk, rms);
                    mn->detect(md, c);
                }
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
        esp_mn_state_t r = mn->detect(md, buf);
        if (r == ESP_MN_STATE_DETECTED) {
            esp_mn_results_t *res = mn->get_results(md);
            snprintf(st.last, sizeof st.last, "%.40s %.2f", res->num ? res->string : "?", res->num ? res->prob[0] : 0);
            ESP_LOGI(TAG, "heard: %s", st.last);
            if (res->num > 0 && res->command_id[0] == 1) {
                st.heard++;
                ui_lock();
                pip_hello();
                ui_unlock();
            }
            left = 0;
        } else if (r == ESP_MN_STATE_TIMEOUT) left = 0;
        if (left <= 0) mn->clean(md), vTaskPrioritySet(NULL, PRIO_IDLE);
    }
}

void hello_start(void)
{
    xTaskCreatePinnedToCore(hello_task, "hello", 8192, NULL, PRIO_IDLE, NULL, 1);
}
