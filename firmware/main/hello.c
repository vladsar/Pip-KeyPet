/* «Привет»: Espressif's ESP-SR listens for it with MultiNet7 (English; the model sits in the "model" partition and is
   flashed with the firmware). The word is spelled to its English letter-to-sound rules a few ways, close to how
   «привет» sounds. It runs only while Pip's face is lit and someone is speaking: the mic task hands every buffer
   over (hello_feed), a level gate opens on a voice (with a quarter second of what came before), and MultiNet gets
   about two and a half seconds of it - so it costs nothing in a quiet room and nothing while dark. */
#include "board.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mn_iface.h"
#include "esp_mn_models.h"
#include "esp_mn_speech_commands.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "model_path.h"
#include "pip.h"
#include <math.h>
#include <string.h>

static const char *TAG = "hello";
static const char *const SPELLINGS[] = {"privet", "pree vet", "pri vyet", "pre vet", "free vet"};
#define LISTEN_MS 2500
#define PREROLL 8 /* chunks kept from before the voice */

static StreamBufferHandle_t sb;
static volatile bool ready, on;

void hello_feed(const int16_t *s, int n)
{
    if (ready && on) xStreamBufferSend(sb, s, n * sizeof *s, 0); /* full: drop, never wait in the mic task */
}

void hello_listen(bool yes) { on = yes; }

static void hello_task(void *arg)
{
    (void)arg;
    srmodel_list_t *models = esp_srmodel_init("model");
    char *name = models ? esp_srmodel_filter(models, ESP_MN_PREFIX, ESP_MN_ENGLISH) : NULL;
    const esp_mn_iface_t *mn = name ? esp_mn_handle_from_name(name) : NULL;
    model_iface_data_t *md = mn ? mn->create(name, 6000) : NULL;
    if (!md) {
        ESP_LOGW(TAG, "no speech model (%s): no «Привет»", name ? name : "the model partition is empty");
        vTaskDelete(NULL);
    }
    esp_mn_commands_alloc(mn, md);
    esp_mn_commands_clear();
    for (unsigned i = 0; i < sizeof SPELLINGS / sizeof SPELLINGS[0]; i++)
        if (esp_mn_commands_add(1, SPELLINGS[i]) != ESP_OK) ESP_LOGW(TAG, "not taken: %s", SPELLINGS[i]);
    esp_mn_error_t *err = esp_mn_commands_update();
    if (err && err->num) ESP_LOGW(TAG, "%d spellings not understood", err->num);
    int chunk = mn->get_samp_chunksize(md), rate = mn->get_samp_rate(md);
    int16_t *buf = heap_caps_malloc(chunk * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int16_t *ring = heap_caps_malloc(chunk * 2 * PREROLL, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    sb = xStreamBufferCreate(chunk * 2 * 6, chunk * 2);
    if (!buf || !ring || !sb) { ESP_LOGW(TAG, "out of memory"); vTaskDelete(NULL); }
    ESP_LOGI(TAG, "%s ready: %d-sample chunks at %d Hz", name, chunk, rate);
    ready = true;
    float floor = 300; /* the room's level, rms */
    int head = 0, filled = 0, left = 0, per_listen = LISTEN_MS * rate / 1000 / chunk;
    for (;;) {
        size_t got = 0;
        while (got < (size_t)chunk * 2) got += xStreamBufferReceive(sb, (uint8_t *)buf + got, chunk * 2 - got, portMAX_DELAY);
        float e = 0;
        for (int i = 0; i < chunk; i++) e += (float)buf[i] * buf[i];
        float rms = sqrtf(e / chunk);
        if (left <= 0) {
            if (rms > fmaxf(floor * 3, 500)) { /* a voice: listen, starting with what came just before it */
                left = per_listen;
                mn->clean(md);
                for (int k = 0; k < filled; k++) mn->detect(md, ring + ((head - filled + k + PREROLL) % PREROLL) * chunk);
                filled = 0;
            } else {
                floor += (rms - floor) * (rms < floor ? 0.2f : 0.02f); /* falls fast, rises slowly */
                memcpy(ring + head * chunk, buf, chunk * 2), head = (head + 1) % PREROLL;
                if (filled < PREROLL) filled++;
                continue;
            }
        }
        left--;
        esp_mn_state_t st = mn->detect(md, buf);
        if (st == ESP_MN_STATE_DETECTED) {
            esp_mn_results_t *r = mn->get_results(md);
            ESP_LOGI(TAG, "heard %d (%.2f) %s", r->command_id[0], r->prob[0], r->string);
            if (r->num > 0 && r->command_id[0] == 1) {
                ui_lock();
                pip_hello();
                ui_unlock();
            }
            left = 0;
        } else if (st == ESP_MN_STATE_TIMEOUT) left = 0;
        if (left <= 0) mn->clean(md);
    }
}

void hello_start(void)
{
    xTaskCreatePinnedToCore(hello_task, "hello", 8192, NULL, 2, NULL, 1); /* low priority: the face comes first */
}
