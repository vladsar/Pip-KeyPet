/* What the board glue in main.c shares with ble.c. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

void ui_lock(void);   /* LVGL is not thread-safe: every touch of the UI from another task goes inside */
void ui_unlock(void);
extern int tz_min;    /* local time zone, minutes east of UTC; the iPhone sets it */

void ble_start(void); /* the iPhone link: ANCS notifications and calls, AMS music, CTS time */
void ble_quiet(bool quiet); /* every link down and no advertising (saving energy while asleep); false: back on air */
void ble_lit(bool lit);     /* the screen: dark, advertise every second and let the links idle; lit, fast again */
void batlog_dump(void (*out)(const char *)); /* the battery log as "@B seq uptime_s mV % flags lit%" rows, then "@B end" */
void batlog_clear(void);

void debug_start(void);
void hello_start(void);                       /* «Привет»: the speech model (hello.c), loaded in the background */
void hello_release(void);                     /* frees the speech model (~3 MB PSRAM) before an app opens */
void hello_feed(const int16_t *s, int n);     /* every mic buffer, 16 kHz mono */
void hello_listen(bool on);                   /* only while his face is lit and on screen */
void hello_status(char *out, int n);          /* a line on what it does (and resets its loudest level) */
void hello_threshold(float t);                /* MultiNet's detection threshold, 0..1 */
void settings_save(void);       /* power, features, brightness, privacy into NVS */
void settings_bright(int pct);  /* the panel's full brightness, 10..100 */
int settings_brightness(void);
void debug_line(char *line);              /* a command line from the BLE debug link (queued for the debug task) */
bool ble_debug_on(void);
void ble_debug_send(const char *s, int n); /* to the BLE debug page */
 /* the USB debug link: status out, commands in (tools/pipdebug.py) */
