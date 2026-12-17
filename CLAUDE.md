# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

KeyPet: firmware for a Waveshare ESP32-S3-Touch-AMOLED-1.75C keychain (466×466 round AMOLED, CO5300 over QSPI,
CST9217 touch, QMI8658 accelerometer, AXP2101 power, ES8311 speaker, ES7210 mics, 8 MB PSRAM, 32 MB flash).
The character is **Pip** (white eyes, moods driven by a tamagotchi model), plus a menu of apps and an iPhone link
over BLE. The owner speaks Russian: UI text, commit messages and replies are in Russian.

## Three targets, one UI

`ui/` is portable C + LVGL 9.5 and is compiled unchanged into:
- **headless recorder** `pipsim` (sim/main.c) — deterministic runs to PNG/GIF/MP4, used for every visual check;
- **web simulator** (sim/wasm.c → sim/web, Emscripten) — interactive, on a 3D model of the keychain;
- **firmware** (firmware/main, ESP-IDF 5.5) — main.c is the board glue (display port, sensors, power, audio),
  ble.c the iPhone link, debug.c the debug link.

When adding a `ui/*.c` file, add it to both `sim/CMakeLists.txt` (`set(UI ...)`) and
`firmware/main/CMakeLists.txt` (`SRCS`). Fonts in `ui/fonts/font_*_*.c` are globbed: after adding one, re-run cmake
(`cmake build`, `cmake build-web`, `idf.py reconfigure`).

## Commands

```
cmake -S sim -B build -G Ninja && cmake --build build          # pipsim + face_test/voice_test/pet_test
python3 sim/check.py                                           # the smoke suite (must stay all "ok")
./build/pipsim --out out/x.png --secs 1.5 --events "0.05:H1 0.3:oqr 0.6:P"   # one scenario; events listed at the top of sim/main.c
emcmake cmake -S sim -B build-web -G Ninja && cmake --build build-web       # web sim -> sim/web/pip.{js,wasm}
python3 sim/serve.py                                           # web sim on :8466 (also .claude/launch.json "keypet-sim")

firmware/flash.sh [secs]          # idf.py build + flash + print the log for N s (finds /dev/cu.usbmodem* itself)
python firmware/serlog.py 20 [--reset]   # just the log (needs the IDF env: . ~/esp/esp-idf/export.sh)
tools/pipdebug.sh                 # debug page http://localhost:8765 (USB, or the page's Bluetooth button in Chrome)
```

- A single check is just a pipsim run: the last stdout line is `status: mood=… reaction=… screen=… theme=…`;
  `sim/check.py` is a list of such runs with asserts. Theme in events: `H1` Приборка (default), `H3` Диагностика.
- The debug server holds the USB port: stop it before `flash.sh`.
- Editing `firmware/sdkconfig.defaults` does nothing until `firmware/sdkconfig` is deleted (or edit both).
- Generators: `tools/fonts.sh` (theme fonts from assets/fonts), `tools/png2c.py` (pictures from assets/art into
  `ui/*_art.c`, e.g. `python3 tools/png2c.py assets/art/glove.png ui/glove_art.c glove_art 80`, hand.png → hand_art 112; declared in `ui/art.h`),
  `tools/aqua2c.py` (assets/art/aqua → ui/aqua_bg.c, aqua_fish.c, aqua_front.c; split so each stays under the web
  uploader's 3.8 MB), `tools/release.sh` (the public firmware for the panel:
  `docs/firmware/firmware.js`, built with `KEYPET_PUBLIC=1` in `firmware/build-release`).
- Public vs the owner's build: `private/` is gitignored; if `private/aitu_mark.c` exists the sim and firmware add it and
  define `KEYPET_AITU` (the AITU mark on the badge). Without it the badge draws Pip's eyes. Nothing personal goes in git:
  the badge name and QR links are `ui/profile.c` defaults, set per keychain from the panel and kept in NVS.

## The panel (what end users get)

`docs/index.html`: connect (Web Serial, VID 0x303A, or Web Bluetooth), settings (badge, QR links, sleep timer,
brightness, theme, features, notification privacy) and flashing with esptool-js (parts at their own addresses, so NVS -
pet, settings, bonds - survives). Works as a plain file (`Pip-Windows.bat` / `Pip-Mac.command` / `Pip-Linux.sh` open it
in Chrome/Edge) and from GitHub Pages. `docs/debug.html` is the developer page (USB/Bluetooth buttons, or served by
`tools/pipdebug.py`). Board commands for settings: `name first|last|org`, `link i service|handle|url`, `power s`,
`bright %`, `theme i`, `privacy i`, `feat i 0|1`, `eco 0|1`, `face i`, `config` (answers `@C {json}`); all persisted by main.c in NVS.
The clock: the iPhone sets it (CTS, ble.c), or the panel: on every `@C` it sends `time <utc s> <zone min>` (debug.c), and
right after flashing it finds the keychain again (`navigator.serial.getPorts()`) to do it. The zone is kept in NVS (`tz`,
main.c `tz_load/tz_keep`); the clock itself is lost on a chip reset (no RTC in use), then Pip goes on from his last save.
Dark screen = sleeping chip (always, not only eco): main.c releases its PM locks, the chip drops to 80 MHz and
light-sleeps between wakeups (LVGL every 50 ms, the speaker's I2S closed); Bluetooth uses modem sleep on the main XTAL.
Light sleep isolates pins unless listed in `pm_keep_pins()`; with a USB host on the debug port it never light-sleeps.
Anything that keeps a PM lock or wakes the chip often while dark empties the battery: an open I2S (the mic) once kept
it awake all night, 100 % to 1 % in 6 h with the screen dark 99 % of the time (the `bat` log). So, dark: the mic is off
(`pip_mic_wanted()` needs a lit screen), the gyro is off, the sensors run at 25 Hz, LVGL at 10 Hz, the panel task
4 Hz, the audio and mic tasks 10 and 4 Hz; `ble_lit()`: advertising every 1022.5 ms (152.5 ms lit) and the links ask
for 30..60 ms with latency 4 (iOS's limits). The panel only gets DISPOFF: the CO5300 driver's sleep goes to deep
standby and wakes through a reset and the full init (~0.9 s) — measure before using it.
`pm` dumps who holds the chip awake. Energy saving (`pip_eco`): ≤20 fps, no tilt in the gaze, no breath/bang listening (main.c closes the mic when `pip_mic_wanted()`
is false), BLE off the air while the screen sleeps (`ble_quiet`). `bat [clear]` dumps the battery log (`@B`, a row a minute
in the `storage` partition at 64 KB) — the panel's dev tab saves it as CSV, for measuring what a charge lasts.

## Architecture worth knowing before editing

**Pip** (`ui/pip.c`): moods are a table of eye shapes + behaviour (`moods[]`); every frame springs chase the
target shape, `face.c` rasterizes the two eyes. Base mood comes from `pet.c` (`pet_mood_why`, first match wins:
asleep → a rare card (stoned/pinkeye, ~once a month) → the body (battery) → an aftertaste of an event (won, lost,
fright, notification flood, sulking…) → a need under its line (near-equal needs take turns, a long spell shows the
urge's other face) → tired night → a situation (just woke, walking, charging) → the day's palette by valence, calmer
in the evening, weighted, never the same twice running). `pet_settle()` remembers what it showed (palette hysteresis,
how long an urge has held). Every threshold is a knob in `pet_tune`, named in `pet_knobs[]` (debug `set`, pipsim
`K<name>=<v>`). Reactions (`react()`) override it for seconds. Touch, IMU (`imu.c`: tilt, shake, face-down, upside
down, free fall, steps), mic (`mic.c`: dB, blowing; a bang in `pip.c`), battery, the phone (`pip_phone`, `pip_note`),
games (`pip_game`), `pip_seen()` and `pip_wake_up()` (power-on intro) feed it. `pip_feature()` switches inputs off.
Hold the face still for 0.65 s: the **action panel** (`acts[]` in pip.c: one line = one more round button, laid on a
half circle along the bottom of the glass (`panel_angle`, PANEL_R, a faint arc track),
`pip_panel_close/shown`, a side button or a tap outside closes it, pipsim status `panel=`); the face rises (`s.lift`) to
make room. Feeding is a scene, `meal_*`: two empty white gloves (`glove_art`, one picture mirrored) bring a food (`doodle_food`:
FOOD_* cookie, strawberry, watermelon, donut, apple, juice; bites cut out of it), three bites and the rest with crumbs or
drops, each with its food's sound (`FOODS[]` in pip.c: crunch, squish, munch; the juice is sipped, VOICE_SLURP, and the
empty glass leaves with the gloves), chewing (VOICE_NOM) and a chomp (squash, a dip, a blink); then he is content, too
full, or - hungry before it (food under `pet_tune.grateful`) - grateful: PIP_LOVE "thanks", hearts (`doodle_heart`),
hops and «спасибо!». A portion is `pet_tune.cookie` of food, so it takes a few to fill him. The panel offers a random
food each time it opens (`food_pick`: not the last eaten nor the last offered; `pip_food(n)` forces one, pipsim `f<n>`,
`F<n>`; status `food=`). Hunger is quick on purpose (FOOD_AWAKE 0.25/h) and every sleep of the screen (≥2 s) or power
cycle leaves room for a snack: `pet_peckish` caps food at `pet_tune.wake_food`. The panel's second button tickles:
`tickle_*`, a feather (`doodle_feather`) brushes under his eyes, PET_TICKLE → PIP_GIGGLE (appended mood) with
VOICE_GIGGLE and hops, then "hehe". `pip_action(PIP_ACT_FEED)` (the care app, pipsim `F`) plays it too.
The panel's third button is the **parrot** (Повторюшка, `ui/parrot.c` + `parrot_*` in pip.c): a mode of his face with a
cross at the top (a side button, the dark, an app or 90 s of quiet end it too, `pip_mode_close()`); the mic task feeds
`parrot_feed()`, which records one phrase (starts on a voice with a 250 ms pre-roll, ends on 0.7 s of quiet, ≤5 s) and
plays it back through `voice_play_pcm()` 1.55× faster (higher), made loud first (`loud()`: DC out, pauses gated, peak to
full scale up to ×60, a soft compressor; the mics give a voice only a few hundred of 32768); he bounces to
`voice_pcm_level()`. No sound of his own while it is on (`say()` is silent: `react()` chirps on every new reaction, the
mic heard it as a phrase and parroted it back forever), and the mic is deaf while `voice_busy()` and 0.6 s after. The mic is
on for it whatever the switches say; «Привет», breath and bangs are not listened for meanwhile. pipsim `v[secs]` feeds a
made-up phrase, status `parrot=` 0 off, 1 listening, 2 recording, 3 playing.
**Bedtime** (`nt`, `night_*`): `pip_palm()` tucks him in - a blanket comes up, eyes shut, z's, «Спокойной ночи!» -
and after NIGHT_S (3.6 s) the screen goes dark and he really sleeps (PET_SLEEP, bedded: energy comes back); lifting him
only lights the screen, a button or a touch wakes him (`pip_seen`, PET_WAKE: grumpy if short), rested (energy ≥ 0.97)
he gets up himself from 7 to 23 h (`pip_time`); from 21 to 6 h or tired (energy < 0.25) he yawns about every 2-3 min
with «Спать хочу… Накрой меня ладошкой». **The bath** (`wash_*`): `pet_t.dirt` (appended last, so an older saved pet
reads back with it 0) grows with steps (0.00018 each) and time (0.007 an hour awake); from 0.12 brown spots show (up to 10, `mud_at`), a
finger rubbing one (`wash_rub` from touch_cb) lathers and takes it off, all off → «Чистенький!» (pipsim `q[dirt]`,
status `dirt=`).
He asks for food himself (`beg_*`, `pip_beg()`, pipsim `r`): food under BEG_BELOW (0.5), lit and on screen, 15 s after
he gets hungry and then about every 2.5 min, a thought bubble with a food (`food_pick`) rises over his head (his face sinks
BEG_DROP), PIP_SAD "begging", VOICE_SAD, «Кушать хочу!» under him; a tap on the bubble feeds him that food (the panel
offers it too). Things that fly past the rim must not make the screen scrollable.
Left alone for `pip_power()` seconds (default 30; touch, buttons, lifting him, notifications count) the screen dims, then sleeps; apps with `.awake` hold it on. Face down for 1 s the screen sleeps (`pip_display_on()`: main.c turns the panel off, pip.c stops drawing, pipsim
renders black and prints `display=0`); turning it over or any button wakes it (that press does nothing else).

**Aquarium** (`ui/aquarium.c`, menu row 3): a painted scene (RGB565), three fish (ARGB, facing right, nearest first)
at three depths: sizes, speed and a fade into the water blue make the depth, the far ones drawn behind; the tail wave is
warped into 4 frames per side and a turn squeezes the fish edge-on (`frame()`), drawn at every opening and freed on closing
(~1.4 MB PSRAM, which «Привет»'s model needs back); bubbles from an airstone, plants in front (`aqua_front`, RGB565A8, optional); a tap drops flakes the fish
chase. New pictures: replace assets/art/aqua/*.png, run tools/aqua2c.py.

**Жидкость** (`ui/fluid.c`, menu row 4): a round LED matrix (round dots, faint where empty, AMOLED black between)
with a runny liquid poured by the accelerometer (absolute gravity, `fluid_imu`: gx = -ax, gy = ay). The liquid is ~42 %
of the round as particles, "double density relaxation" (Clavet 2005: pressure + near pressure over neighbours within H,
a cell hash, 3 steps a frame): it levels square to any tilt and sloshes; hard balls had locked into a slope like sand.
Each drop lights its dot or the nearest free one (`place`, bottom half first). Shading: a colour or a gradient from the
surface to the bottom along gravity (RAINBOW = hues), a tone per drop, the surface lighter. A tap: 16 colours + 3 dot
sizes (11/16/24 px); kept as "fluid". Canvas in the display's byte order, only changed dots redrawn; everything freed
on closing. pipsim status `fluid=` drops/lower half/left half/picker.

**«Привет» and the palm** (firmware only; the sims have `h` and `w`): firmware/main/hello.c runs ESP-SR's English
MultiNet7 (component espressif/esp-sr, `CONFIG_SR_MN_EN_MULTINET7_QUANT`, model in the `model` partition, packed and
flashed by esp-sr's CMake; ESP-SR mmaps it and the cache sees only the first 16 MB of the flash, so `model` must stay
below 0x1000000 — it took ota_1's place, there is no OTA; so it is a part of firmware.js) on core 1, fed by the mic task only while the face is lit and
on screen, and only for 3 s after the level rises above the room (with a 0.3 s pre-roll, levelled by a small AGC); while
it listens it runs above the face worker (a recogniser that falls behind drops audio). Debug `hello` prints its state
(also in the 5 s log while the mic is on), `hello thr 0.3` sets the threshold;
«привет» is command 1 as MultiNet phonemes (`PRIVET[]`: P R IH/IY V (Y) EH T… in ESP-SR's one-letter ARPAbet code,
tool/multinet_g2p.py; English spellings only caught an English accent) plus hello / hi pip / hey pip by spelling →
`pip_hello()` (PIP_HAPPY "hello", no sound, his right hand waves under his eye, the viewer's left (`wave_*`,
`hand_art` = a right hand palm on; `WAVE_HANDS` 2 adds the left, mirrored) and «Привет, привет!» floats over his head;
`caption()` is ticked from update(), not meal_tick). Command 2, «руки вверх» / «пиу-пиу» (phonemes `HANDS_UP[]`, plus
"hands up", "pew pew") → `pip_hands_up()`: both hands up and shaking, PIP_AFRAID, UP_S 3.6 s, the face lifted (pipsim `x`).
main.c `touch_read`: the BSP's CST9217 driver keeps one contact (CST9217_MAX_TOUCH_POINTS 1), so `touch_raw` reads the
chip's report itself (0xD000: count at [5], ack 0xAB at [6], up to 5 points, turned as esp_lcd_touch would) and logs
`touch: N down, chip counts M: status/byte4…` when 2+ are involved. The chip leaves its last report in the register after
a lift (the count stays, the points lose status 6): decide by the points still down, never by the count alone (a palm
latch cleared on "count 0" once killed the touch until reboot). Three down, or two >100 px apart, and a hand still down
0.45 s later → `pip_palm()`; until no point is down it is no touch. Partitions: one 6 MB app slot, `model` 6 MB at 0x620000, storage.
Memory: MultiNet takes ~3 MB PSRAM and ~27 KB internal and does not check its allocations (it crashed every boot when
short): hello.c loads it only with enough free (HELLO_*_NEED), while Pip is on screen and listening, and frees it
before any app opens (`shell_on_open(hello_release)`); the data cache is 32 KB for the same internal RAM. Anything that
keeps big PSRAM buffers across app closings (the dice cup, clock cards…) eats into the model's room.

**Shade** (`ui/shade.c`, on `lv_layer_top()`): a strip along the top rim (hidden on the menu and while dark) catches
pulls: pull ≥34 px and hold 1 s → the battery peek; two pulls within 1.2 s, holding the second 0.45 s → the shade
(battery, a brightness bar, switches: voice, mic = PIP_F_BLOW+NOISE, shake, eco), closed by a swipe up, its handle, a
side button (`shade_close()` in shell_button) or 10 s idle. A lone quick pull in an app is still "back" (`shell_back`,
after 0.42 s, when no second pull came). Brightness and saving come from the host (`shell_on_settings`: main.c's
`settings_*`; the sims keep their own). pipsim status: `shade=` 0/1/2, `bright=`. Touches in that strip never reach
Pip or the app below.

**Shell** (`ui/shell.c`): Pip ⇄ menu ⇄ apps, side buttons (top = open, bottom = back; on Pip's face the bottom one is the **pocket lock**, `pip_lock()`: the screen
off like a phone's, `voice_mute()`, no mic, and nothing wakes it - not a touch, the top button, lifting or turning him, a
notification - but the bottom button again, `pip_unlock()`; `pip_imu` still counts steps; his old "meet" is pipsim `km`). `apps[]` in
`ui/apps.c`: the first `app_count` are the menu; the iPhone's apps (notify, music, camera, bt, remote) follow out of
the menu (the owner does not want them; ble.c's `WATCH_NOTIFICATIONS`/`WATCH_MUSIC` 0 skip the ANCS/AMS subscriptions),
then the apps with `.group` (the games), shown by the list menu when their owner row ("games") is opened. An app gets `.imu` (accelerometer, g) and `.gyro` (deg/s,
QMI8658 on the board, event `g` in pipsim) while it is open. The maze's physics is plain C in `ui/maze.c`
(`maze_test` checks it). Menu styles: list wheel (Приборка/Диагностика), honeycomb and
carousel (themes hidden today). List rows are pre-rendered A8 masks at every size (rows_build/shrink) — never scale
text live, it costs ~45 ms a frame on the board.

**Математика** (`ui/mathgame.c`, in the games): 100 levels (`make()`: adding within 5/10 → taking away → both within 20
→ past ten → tens → two digits and one → two and two → ×2,10,5 → ×3,4 → ×6..9 → dividing → everything, three numbers
sometimes), 5 examples a level, 4 answers; time (+5 s a mistake) gives 1-3 stars (`stars_for`), best time per level;
«Блиц» = as many as you can in 60 s, a record. The progress is a blob through `shell_load/shell_save` (the board: NVS
key "math", main.c `store_*`; the sims keep nothing). pipsim `j` / `j1` taps the right / a wrong answer, status `math=`
passed/screen (0 menu, 1 confirm, 2 playing, 3 result).

**Реакция** (`ui/reaction.c`, in the games): a red circle, green after 1.5-4 s at random, tap: 5 rounds, ms each, the
average and the best kept ("react"); a tap before green or under 90 ms is «Рано!» and the round starts over. pipsim
`e` taps, status `react=` screen/state (REACT_*)/rounds/best average. **Найди пару** (`ui/pairs.c`): 4, 6 or 8 pairs
(GRID: all corners inside the glass), faces = the six foods + a heart + a star drawn at the card's size (freed on
closing), a card turns by its width going to 0 and back (no transform layers); fewest moves and best time per size
("pairs"). pipsim `c<i>` taps card i, `ct<i>` its twin; status `pairs=` screen/found/moves. Both: menu, «Обнулить»
asked twice. shell.c's per-app tables are MAX_APPS (32) long: a 25th app once overran 24.

**Themes** (`ui/theme.c`): `th->…` colours/fonts; `TH_TERMINAL` (Диагностика) draws with a cell kit
(`th_cells`, `th_header` with cursor, `th_plate`), the other themes must not show those terminal elements.
The chosen theme persists in NVS (main.c `theme_load/theme_keep`).

**Clock faces** (`ui/apps.c`, "clock"): a theme brings its own face (`th->clock`), the owner may pick another
(`clock_face_get/set`, -1 = the theme's own; NVS key `face`, main.c `dial_load/dial_keep`, debug `face i`).
Holding the clock still for 0.6 s opens the picker: each face is built off screen, `lv_snapshot` (LV_USE_SNAPSHOT in
both configs) and shrunk once to a round RGB565A8 card, so swiping only moves images; the first card is made at once,
the rest by a timer. A new face: a `CLOCK_*` value (append it: the number is what NVS keeps), its branch in
`face_build` and `face_update`, a name in `FACE_NAME`, a place in `FACE_ORDER`. `CLOCK_BLOCKS` is the terminal's only
(`face_fits`). pipsim: `I<n>` sets the face, the status line shows `face=`.

**iPhone** (`ui/phone.c` UI model ↔ `firmware/main/ble.c`, `sim/fakephone.c` in the sim): NimBLE peripheral
advertising as a HID keyboard "Pip"; ANCS notifications/calls, AMS music, CTS time, HID volume-up = camera shutter.
Three connections: the phone, the debug page (whoever writes the debug service within 4 s is the page) and a computer
(it bonds without ANCS/AMS; known computers' addresses are kept in NVS). The computer gets a second HID service,
appended last so the iPhone's cached handles stay valid: mouse + keyboard + media keys, but its report map holds the
keyboard only for the computer's connection (iOS hides its on-screen keyboard if it sees one). Remote app: top =
Page Down, bottom tap = Page Up, bottom held + tilt = wheel (`WHEEL_SIGN` assumes macOS natural scrolling), a finger
held + the gyroscope = pointer, a tap = click. The music app sends media keys to the computer when one is connected
(a tap switches to the iPhone). The bottom key's release reaches apps as `shell_button_up` (`.button_up`).
In the sim the computer is `fakephone.c` too (event `X0/1/2`, `B<s>` holds the bottom key; the status ends with
`host=… nexts=… prevs=… clicks=… mx=… my=… scroll=… media=…`).

**Board display port** (firmware/main/main.c): own LVGL port, DIRECT mode into one PSRAM frame buffer
(RGB565_SWAPPED), flush waits for the panel's TE pulse and streams dirty rows in 8 KB DMA chunks at 80 MHz QSPI;
LVGL on core 0, the face renderer splits rows across both cores (hot loops in IRAM, `-O2`). Pip's canvas is drawn in
the panel's byte order (`face_t.swapped`), so LVGL copies it with a plain memcpy; pipsim's display is RGB565_SWAPPED
too, so the sim runs the same paths. In `face.c` keep libm (`sinf`, `atan2f`, `sqrtf`, `fminf`…) out of per-pixel code:
use `sin_fast`/`atan2_fast`/`sqrt_fast`/`mn`/`mx`.
The status log every 5 s prints fps, render ms, face ms, free internal/PSRAM and the worst frame of those 5 s with
what was on screen (`pip_frame_worst`; also `fw` in `@S`) — check it after visual changes.

**Debug link** (firmware/main/debug.c ↔ tools/pipdebug.*): `@S` JSON status each second, `@H` mood history
(a minute per row, a flash ring in the `storage` partition, survives reboots), text commands in
(`mood`, `react`, `need`, `urge`, `set`, `rare`, `game`, `feat`, `demo`, `hist`, `open`, `btn`…); the knobs go out as
`@K` lines then `@T`. A new branch of the tree needs its `why` text in tools/pipdebug.html and a check in sim/check.py.

## Board constraints that bite

- Internal RAM is the scarce one (~80 KB free); allocations ≥ 2 KB go to PSRAM automatically
  (`CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=2048`). Never use `__thread` for buffers (it broke boot).
- No FPU divide/sqrt on the ESP32-S3: avoid them in per-pixel loops (see face.c, the dice rasterizer in apps.c).
- Big LVGL circles/transforms/opacity layers are slow; prefer pre-rendered images (cup, grid background, QR codes).
- Dark greys in RGB565 tint green; quantize channels to 5 bits (see the dice cup) or use multiples of 8.
- Measure on the board before claiming performance; the sim is not representative.

## Conventions

- Verify visually with pipsim renders (contact sheets via PIL) and keep `sim/check.py` green; extend it when
  adding reactions/apps (`app_ids` list).
- Commit messages in Russian, summary line + short bullet list.
- macOS `seq 1 0` counts down — careful in shell loops building event strings.
