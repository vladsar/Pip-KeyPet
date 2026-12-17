#!/usr/bin/env python3
"""Smoke check of the headless simulator: Pip follows the finger and the tilt, stays inside the round screen,
and every reaction fires from its real input path (touch, accelerometer, buttons).
Usage: python3 sim/check.py [path/to/pipsim]"""
import os, re, subprocess, sys, tempfile
from PIL import Image

sim = sys.argv[1] if len(sys.argv) > 1 else "build/pipsim"
tmp = tempfile.mkdtemp()

def run(events, secs=1.5, name="x"):
    path = os.path.join(tmp, name + ".png")
    out = subprocess.run([sim, "--out", path, "--secs", str(secs), "--events", events],
                         check=True, capture_output=True, text=True).stdout
    status = dict(re.findall(r"(\w+)=(\S*)", out.splitlines()[-1]))
    # brightness = the strongest channel, so tinted eyes (red rage, green envy) still count as eyes
    rgb = Image.open(path).convert("RGB")
    r, g, b = rgb.split()
    from PIL import ImageChops
    return ImageChops.lighter(ImageChops.lighter(r, g), b), status

def pupils(img):
    """centroid of the dark-grey pupil pixels (#1C1C1C), which is where Pip is looking"""
    g = lambda x, y: 15 < img.getpixel((x, y)) < 45
    # solid patches only: the antialiased rims of the white eyes pass through the same greys for a pixel or two
    inside = lambda x, y: (x - 233) ** 2 + (y - 233) ** 2 < 225 ** 2  # the bezel around the glass is grey too
    pts = [(x, y) for y in range(3, 463, 2) for x in range(3, 463, 2) if inside(x, y) and all(g(x + dx, y + dy) for dx, dy in
           ((0, 0), (3, 0), (-3, 0), (0, 3), (0, -3)))]
    return sum(p[0] for p in pts) / len(pts), sum(p[1] for p in pts) / len(pts)

def eyes(img):
    """centroid x/y of bright pixels and the farthest one from the screen center"""
    pts = [(x, y) for y in range(0, 466, 2) for x in range(0, 466, 2) if img.getpixel((x, y)) > 128]
    if not pts: return 0, 0, 0
    far = max(((x + 0.5 - 233) ** 2 + (y + 0.5 - 233) ** 2) ** 0.5 for x, y in pts)
    return sum(p[0] for p in pts) / len(pts), sum(p[1] for p in pts) / len(pts), far

def check(name, cond, info):
    print(("ok  " if cond else "FAIL") + "  " + name + ("" if cond else f"  {info}"))
    return cond

ok = True
r = subprocess.run([os.path.join(os.path.dirname(sim), "face_test")], capture_output=True, text=True)
ok &= check("renderer: no clipped or shaved eyes (face_test)", r.returncode == 0, r.stderr.strip())
# held under 0.65 s: longer, a still finger opens the action panel
# (the top rim's strip is the pull-down's: "up" touches just below it)
imgs = {n: run(e, 0.65, name=n)[0] for n, e in [("left", "0:k5 0.1:d20,233"), ("right", "0:k5 0.1:d446,233"), ("up", "0:k5 0.1:d233,40")]}
left, right, up = (eyes(imgs[n]) for n in ("left", "right", "up"))
pl, pr, pu = (pupils(imgs[n]) for n in ("left", "right", "up"))
ok &= check("looks at the finger", pl[0] < 213 < 253 < pr[0] and pu[1] < 213, (pl, pr, pu))
ok &= check("stays inside the screen", all(e[2] < 231 for e in (left, right, up)), (left, right, up))

# tilt the right side down: accelerometer x goes negative, eyes slide right
still, _ = run("0:a0,1,0", 1.5, "still")
tilted, _ = run("0:a0,1,0 0.5:a-0.5,0.87,0", 1.5, "tilted")
ok &= check("tilt moves the gaze downhill", pupils(tilted)[0] > pupils(still)[0] + 15, (pupils(still), pupils(tilted)))
eco_still, _ = run("0:E1 0:a0,1,0", 1.5, "eco_still")
eco_tilted, _ = run("0:E1 0:a0,1,0 0.5:a-0.5,0.87,0", 1.5, "eco_tilted")
ok &= check("energy saving: the eyes ignore the tilt", abs(pupils(eco_tilted)[0] - pupils(eco_still)[0]) < 5, (pupils(eco_still), pupils(eco_tilted)))
_, st = run("0:E1 0.1:V35 0.5:Q", 1.5)
ok &= check("energy saving: no listening, blowing does nothing", st["reaction"] != "blown" and st["mic"] == "0" and st["eco"] == "1", st)
_, st = run("0.1:V35", 0.5)
ok &= check("without it the mic is wanted", st["mic"] == "1" and st["eco"] == "0", st)
_, st = run("0.3:a0,0,-1", 3.0)  # face down: the screen sleeps
ok &= check("dark screen: the mic is off even without energy saving (an open mic keeps the chip awake)", st["display"] == "0" and st["mic"] == "0" and st["eco"] == "0", st)

_, st = run("0.3:S 1.3:S", 1.6)
ok &= check("shake -> dizzy", st["mood"] == "dizzy", st)
_, st = run("0.2:a0,0,-1", 2.0)
ok &= check("face down -> asleep", st["mood"] == "asleep" and st["face_down"] == "1", st)
_, st = run("0.2:a0,0,-1 1.6:a0,1,0", 2.0)
ok &= check("turned back up -> surprised", st["mood"] == "surprised", st)
img, st = run("0.2:a0,0,-1", 3.0)
ok &= check("face down a second asleep -> the screen goes dark", st["display"] == "0" and eyes(img)[2] == 0, st)
img, st = run("0.2:a0,0,-1 2.6:a0,1,0", 3.0)
ok &= check("turned over -> the screen is back", st["display"] == "1" and eyes(img)[2] > 0, st)
_, st = run("0.2:a0,0,-1 2.6:P", 3.0)
ok &= check("a button wakes the dark screen and does nothing else", st["display"] == "1" and st["screen"] == "pip", st)
_, st = run("0.2:a0,0,-1 2.6:P", 8.5)
ok &= check("still face down: dark again 5 s later", st["display"] == "0", st)
_, st = run("0.2:W", 5.2)
ok &= check("walking counts steps (1.8/s for 5s)", 7 <= int(st["steps"]) <= 10, st)
_, st = run("0.1:V35 0.5:Q", 1.5)
ok &= check("blowing on the mic -> he screws his eyes up", st["reaction"] == "blown", st)
_, st = run("0.1:V85", 1.5)
ok &= check("a loud room is not breath", st["reaction"] != "blown", st)
_, st = run("0.1:J7", 1.0)
ok &= check("battery under 10% -> tired", st["mood"] == "tired", st)
_, st = run("0.1:J50 0.4:J50+", 1.0)
ok &= check("plugged in -> happy (dinner)", st["reaction"] == "charging", st)
_, st = run("0.2:W0.6", 5.2)
ok &= check("a hard walk, keys swinging, still counts (and is not a shake)", 7 <= int(st["steps"]) <= 10 and st["mood"] != "dizzy", st)
_, st = run("0.2:d233,233 0.25:u 0.5:d233,233 0.55:u 0.8:d233,233 0.85:u", 1.0)
ok &= check("three pokes -> fed up (angry)", st["reaction"] == "fed" and st["mood"] == "angry", st)
_, st = run("0.2:d233,233 0.25:u", 0.4)
ok &= check("one poke -> ouch", st["mood"] == "ouch", st)
stroke = " ".join(f"{0.2 + i * 0.05:.2f}:m{150 if i % 8 < 4 else 320},233" for i in range(70))
_, st = run("0.15:d150,233 " + stroke, 1.5)
ok &= check("stroke -> pet (happy)", st["mood"] == "happy", st)
_, st = run("0.15:d150,233 " + stroke, 3.8)
ok &= check("long stroke -> love", st["mood"] == "love", st)
_, st = run("0.2:km", 1.0)
ok &= check("meeting him (key m; the bottom button now locks) -> curious", st["mood"] == "curious", st)
_, st = run("0.2:km", 2.0)
ok &= check("meet ends in like or dislike", st["reaction"] in ("likes", "dislikes", "shy", "wary"), st)
# the pet behind the face
r = subprocess.run([os.path.join(os.path.dirname(sim), "pet_test")], capture_output=True, text=True)
ok &= check("pet logic over simulated days (pet_test)", r.returncode == 0, r.stderr.strip())
_, st = run("0.2:T8 0.5:F", 4.0)  # gloves bring the cookie, three crunchy bites and the rest, then thanks: hearts, hops
ok &= check("feeding a hungry pet -> he eats it all and is grateful", st["reaction"] == "thanks" and st["mood"] == "love", st)
_, st = run("0.2:T1 0.5:F", 4.4)
ok &= check("feeding a pet not so hungry -> yum", st["reaction"] == "yum" and st["mood"] == "content", st)
for f, name in enumerate(["cookie", "strawberry", "watermelon", "donut", "apple", "juice"]):
    _, st = run(f"0.2:T1 0.5:F{f}", 4.4)
    ok &= check(f"the {name}: eaten (or drunk) to the end, yum", st["reaction"] == "yum" and st["food"] == name, st)
_, st = run("0.3:F 40:d233,233 40.1:u 41:F", 45.5)
ok &= check("stuffed, then asleep and woken: hungry enough for another, and thankful", st["reaction"] == "thanks", st)
_, st = run("0.3:F", 4.0)
ok &= check("feeding a full pet -> eats, then too full", st["reaction"] == "too" and st["mood"] == "nauseous", st)
cookies = "0.2:T2 0.5:F 4.5:F 8.5:F 12.5:F 16.5:F"
_, st = run(cookies, 8.0)
ok &= check("hungry: the second cookie is thanked for too", st["reaction"] == "thanks", st)
_, st = run(cookies, 12.0)
ok &= check("...the third is just yum", st["reaction"] == "yum", st)
_, st = run(cookies, 16.0)
ok &= check("...four cookies and still not too full", st["reaction"] == "yum", st)
_, st = run(cookies, 20.5)
ok &= check("...the fifth is one too many", st["reaction"] == "too", st)
# the action panel: hold the face still; a round button feeds him (more buttons will join it)
_, st = run("0.3:d233,233 1.2:u", 1.5)
ok &= check("hold the face still -> the action panel", st["panel"] == "1" and st["screen"] == "pip", st)
_, st = run("0.3:d233,233 0.45:u", 0.9)
ok &= check("a quick tap is still a poke, no panel", st["panel"] == "0" and st["reaction"] == "poke", st)
strokes = " ".join(f"{0.3 + i * 0.1:.1f}:m{150 if i % 2 else 310},233" for i in range(1, 9))
_, st = run("0.3:d150,233 " + strokes + " 1.2:u", 1.4)
ok &= check("stroking him opens no panel", st["panel"] == "0", st)
_, st = run("0.3:d233,233 1.2:u 1.5:d233,90 1.55:u", 1.9)
ok &= check("action panel: a tap outside closes it, no poke", st["panel"] == "0" and st["reaction"] != "poke", st)
_, st = run("0.3:d233,233 1.2:u 1.5:P", 1.8)
ok &= check("action panel: a side button closes it, still on Pip", st["panel"] == "0" and st["screen"] == "pip", st)
_, st = run("0.3:d233,233 1.2:u", 10.0)
ok &= check("action panel: left alone it goes", st["panel"] == "0", st)
def cookie_px(name):  # golden-brown pixels where he eats
    im = Image.open(os.path.join(tmp, name + ".png")).convert("RGB")
    return sum(1 for y in range(280, 420, 3) for x in range(170, 300, 3)
               if (lambda r, g, b: r > 150 and 90 < g < 200 and b < 120 and r > g > b)(*im.getpixel((x, y))))
feed = "0.01:f0 0.05:T8 0.3:d233,233 1.2:u 1.5:d94,313 1.55:u"  # the panel offers a cookie (f0); its button is the left one
_, st = run(feed, 2.4, "meal")
eating = cookie_px("meal")
ok &= check("action panel: the cookie button -> he munches the cookie", st["reaction"] == "yum" and st["panel"] == "0" and eating > 60, (st, eating))
def glove_px(name):  # white where the gloves hold it, either side of the cookie (his eyes are up out of the way then)
    im = Image.open(os.path.join(tmp, name + ".png")).convert("RGB")
    side = lambda lo, hi: sum(1 for y in range(340, 400, 2) for x in range(lo, hi, 2) if min(im.getpixel((x, y))) > 200)
    return 2 * min(side(110, 170), side(296, 356))  # both gloves: one alone is not a meal
ok &= check("...two gloves hold it", glove_px("meal") > 200, glove_px("meal"))
_, st = run(feed, 5.0, "meal_done")
ok &= check("...and it is gone, the gloves too, he says thanks", cookie_px("meal_done") < 5 and glove_px("meal_done") < 20 and st["reaction"] == "thanks",
            (st, cookie_px("meal_done"), glove_px("meal_done")))
# the pull from the top rim: hold 1 s for the battery; twice, holding the second, for the shade
pull = "0.5:d233,6 0.6:m233,64"
_, st = run("0.4:J73 " + pull, 1.9)
ok &= check("pull down from the top rim and hold 1 s -> the battery", st["shade"] == "1" and st["screen"] == "pip", st)
_, st = run("0.4:J73 " + pull + " 2.0:u", 4.4)
ok &= check("...let go: it lingers, then goes", st["shade"] == "0", st)
_, st = run(pull + " 0.7:u", 2.0)
ok &= check("a quick pull on Pip does nothing", st["shade"] == "0" and st["screen"] == "pip", st)
twice = pull + " 0.7:u 0.9:d233,6 1.0:m233,64 1.6:u"
_, st = run(twice, 2.2)
ok &= check("pull twice, holding the second -> the shade", st["shade"] == "2", st)
_, st = run("0.2:oclock 0.8:d233,6 0.9:m233,70 1.0:u", 2.0)
ok &= check("in an app one quick pull still goes back to the menu", st["screen"] == "menu" and st["shade"] == "0", st)
_, st = run("0.2:oclock 0.8:d233,6 0.9:m233,70 1.0:u 1.2:d233,6 1.3:m233,70 2.0:u", 2.6)
ok &= check("...twice: the shade, over the app", st["screen"] == "clock" and st["shade"] == "2", st)
_, st = run(twice + " 2.0:d120,157 2.1:m200,157 2.2:m250,157 2.3:u", 2.6)
ok &= check("shade: drag the bar -> brightness", st["bright"] == "60", st)
_, st = run(twice + " 2.0:d371,267 2.1:u", 2.4)
ok &= check("shade: the Эко switch", st["eco"] == "1" and st["shade"] == "2", st)
_, st = run(twice + " 2.0:d233,380 2.05:m233,330 2.1:m233,260 2.15:m233,180 2.2:u", 3.4)
ok &= check("shade: swipe up rolls it up", st["shade"] == "0", st)
_, st = run(twice + " 2.0:P", 2.8)
ok &= check("shade: a side button rolls it up, nothing else", st["shade"] == "0" and st["screen"] == "pip", st)
_, st = run(twice, 13.5)
ok &= check("shade: left alone it rolls up", st["shade"] == "0", st)
_, st = run("0.2:P 0.8:d233,6 0.9:m233,64", 2.4)
ok &= check("the menu has no pull-down", st["screen"] == "menu" and st["shade"] == "0", st)
_, st = run("0.3:d233,233 1.2:u 1.5:d94,313 1.55:u", 3.0)
ok &= check("action panel: the food on its button is a surprise, and he eats it", st["food"] != "-" and st["panel"] == "0", st)
tickle = "0.3:d233,233 1.2:u 1.5:d233,393 1.55:u"
_, st = run(tickle, 2.8)
ok &= check("action panel: the feather tickles him -> giggly", st["mood"] == "giggly" and st["reaction"] == "tickled" and st["panel"] == "0", st)
_, st = run(tickle, 6.0)
ok &= check("...then he catches his breath, smiling", st["reaction"] == "hehe", st)
img, st = run("0.5:h", 1.6, "hello")
ok &= check("«Привет» heard -> glad, says it back", st["reaction"] == "hello" and st["mood"] == "happy", st)
rgbh = Image.open(os.path.join(tmp, "hello.png")).convert("RGB")
white = lambda box: sum(1 for p in rgbh.crop(box).getdata() if min(p) > 200)
ok &= check("«Привет»: one hand waves under his eye (his right, the viewer's left), «Привет, привет!» over his head",
            white((46, 290, 176, 440)) > 1500 and white((290, 290, 420, 440)) < 200 and white((90, 10, 380, 85)) > 300,
            (white((46, 290, 176, 440)), white((290, 290, 420, 440)), white((90, 10, 380, 85))))
_, st = run("0.5:h", 4.5)
ok &= check("...and both go away", st["reaction"] != "hello", st)
parrot = "0.3:d233,233 1.2:u 1.5:d372,313 1.55:u"  # the panel's third button
_, st = run(parrot, 2.2)
ok &= check("Повторюшка: the panel's third button turns the parrot on, the mic too", st["parrot"] == "1" and st["mic"] == "1", st)
_, st = run(parrot + " 2.4:v1.0", 2.6)
ok &= check("...a phrase heard, he says it back", st["parrot"] == "3" and st["reaction"] == "parrot", st)
_, st = run(parrot + " 2.4:v1.0", 5)
ok &= check("...and listens again", st["parrot"] == "1", st)
_, st = run(parrot + " 2.4:v0.1", 3)
ok &= check("...a click is not a phrase", st["parrot"] == "1", st)
_, st = run(parrot + " 2.3:d233,40 2.35:u", 3)
ok &= check("...the cross at the top ends it", st["parrot"] == "0", st)
_, st = run(parrot + " 2.3:P", 3)
ok &= check("...a side button ends it too, and does nothing else", st["parrot"] == "0" and st["screen"] == "pip", st)
_, st = run("0.1:q", 1.0, "mud")
rgbm = Image.open(os.path.join(tmp, "mud.png")).convert("RGB")
mud = sum(1 for p in rgbm.getdata() if 0x50 < p[0] < 0xB0 and p[1] < p[0] - 15 and p[2] < p[1])
ok &= check("muddy (walks do it): brown spots on him and «Испачкался!»", mud > 3000 and st["dirt"] == "1.00", (st["dirt"], mud))
scrub = "0.1:q 1.00:d101,176 1.04:m151,171 1.08:m101,176 1.12:m151,181 1.16:m101,171 1.20:m151,176 1.24:m101,181 1.28:m151,171 1.32:m101,176 1.36:m151,181 1.40:m101,171 1.44:m151,176 1.48:m101,181 1.52:m151,171 1.56:m101,176 1.60:u 1.65:d311,152 1.69:m361,147 1.73:m311,152 1.77:m361,157 1.81:m311,147 1.85:m361,152 1.89:m311,157 1.93:m361,147 1.97:m311,152 2.01:m361,157 2.05:m311,147 2.09:m361,152 2.13:m311,157 2.17:m361,147 2.21:m311,152 2.25:u 2.30:d207,312 2.34:m257,307 2.38:m207,312 2.42:m257,317 2.46:m207,307 2.50:m257,312 2.54:m207,317 2.58:m257,307 2.62:m207,312 2.66:m257,317 2.70:m207,307 2.74:m257,312 2.78:m207,317 2.82:m257,307 2.86:m207,312 2.90:u 2.95:d71,292 2.99:m121,287 3.03:m71,292 3.07:m121,297 3.11:m71,287 3.15:m121,292 3.19:m71,297 3.23:m121,287 3.27:m71,292 3.31:m121,297 3.35:m71,287 3.39:m121,292 3.43:m71,297 3.47:m121,287 3.51:m71,292 3.55:u 3.60:d347,300 3.64:m397,295 3.68:m347,300 3.72:m397,305 3.76:m347,295 3.80:m397,300 3.84:m347,305 3.88:m397,295 3.92:m347,300 3.96:m397,305 4.00:m347,295 4.04:m397,300 4.08:m347,305 4.12:m397,295 4.16:m347,300 4.20:u 4.25:d157,104 4.29:m207,99 4.33:m157,104 4.37:m207,109 4.41:m157,99 4.45:m207,104 4.49:m157,109 4.53:m207,99 4.57:m157,104 4.61:m207,109 4.65:m157,99 4.69:m207,104 4.73:m157,109 4.77:m207,99 4.81:m157,104 4.85:u 4.90:d271,236 4.94:m321,231 4.98:m271,236 5.02:m321,241 5.06:m271,231 5.10:m321,236 5.14:m271,241 5.18:m321,231 5.22:m271,236 5.26:m321,241 5.30:m271,231 5.34:m321,236 5.38:m271,241 5.42:m321,231 5.46:m271,236 5.50:u 5.55:d131,384 5.59:m181,379 5.63:m131,384 5.67:m181,389 5.71:m131,379 5.75:m181,384 5.79:m131,389 5.83:m181,379 5.87:m131,384 5.91:m181,389 5.95:m131,379 5.99:m181,384 6.03:m131,389 6.07:m181,379 6.11:m131,384 6.15:u 6.20:d293,388 6.24:m343,383 6.28:m293,388 6.32:m343,393 6.36:m293,383 6.40:m343,388 6.44:m293,393 6.48:m343,383 6.52:m293,388 6.56:m343,393 6.60:m293,383 6.64:m343,388 6.68:m293,393 6.72:m343,383 6.76:m293,388 6.80:u 6.85:d211,190 6.89:m261,185 6.93:m211,190 6.97:m261,195 7.01:m211,185 7.05:m261,190 7.09:m211,195 7.13:m261,185 7.17:m211,190 7.21:m261,195 7.25:m211,185 7.29:m261,190 7.33:m211,195 7.37:m261,185 7.41:m211,190 7.45:u"  # a finger rubbing each spot in turn
_, st = run(scrub, 4.5)
ok &= check("...rubbed spots come off, the rest stay", 0.2 <= float(st["dirt"]) <= 0.6, st["dirt"])
_, st = run(scrub, 7.5)
ok &= check("...all off: clean", st["dirt"] == "0.00", st["dirt"])
math_go = "0.1:omath 0.8:d233,228 0.85:u"  # the game, then «Играть»
_, st = run("0.1:omath", 1.0)
ok &= check("Математика: in the games, opens on its menu", st["screen"] == "math" and st["math"] == "0/0", st)
_, st = run(math_go, 1.2)
ok &= check("...«Играть» starts level 1", st["math"] == "0/2", st)
five = " ".join(f"{1.0 + i * 0.6:.2f}:j" for i in range(5))
_, st = run(math_go + " " + five, 4.6, "math_done")
ok &= check("...five right answers: level 1 passed, stars and time", st["math"] == "1/3", st)
_, st = run(math_go + " 1.0:j1 1.4:j1", 2.0)
ok &= check("...a wrong answer does not move on", st["math"] == "0/2", st)
_, st = run(math_go + " " + five + " 4.8:d313,284 4.85:u 5.2:d233,340 5.25:u 5.6:d153,262 5.65:u", 6.0)
ok &= check("...«Обнулить», «Да»: back to nothing passed", st["math"] == "0/0", st)
_, st = run(math_go + " " + five + " 4.8:d313,284 4.85:u 5.2:d233,340 5.25:u 5.6:d313,262 5.65:u", 6.0)
ok &= check("...«Нет» keeps it", st["math"] == "1/0", st)
_, st = run("0.1:omath 0.8:d233,284 0.85:u 1.2:j 1.8:j", 2.2)
ok &= check("...«Блиц 60 с» counts against the clock", st["math"] == "0/2", st)
_, st = run("0.1:ofluid 0.2:a0,1,0", 3.0, "fluid_down")
f = [int(v) for v in st["fluid"].split("/")]
ok &= check("Жидкость: held upright, it all lies in the lower half, every drop a lit dot", st["screen"] == "fluid" and f[0] > 200 and f[1] >= f[0] - 3, st)
_, st = run("0.1:ofluid 0.2:a0,1,0 2.0:a1,0,0", 5.0)
f = [int(v) for v in st["fluid"].split("/")]
ok &= check("...turned on its side, it pours to the left half", f[2] >= f[0] - 15, st)
_, st = run("0.1:ofluid 0.2:a0,1,0 1.0:d233,233 1.05:u", 1.5, "fluid_picker")
ok &= check("...a tap opens the colours and sizes", st["fluid"].endswith("/1"), st)
_, st = run("0.1:ofluid 0.2:a0,1,0 1.0:d233,233 1.05:u 1.4:d332,293 1.45:u", 2.5, "fluid_rainbow")
ok &= check("...a colour closes it", st["fluid"].endswith("/0"), st)
_, st = run("0.1:ofluid 0.2:a0,1,0 1.0:d233,233 1.05:u 1.4:d133,396 1.45:u", 2.5)
ok &= check("...the small dots: more of them", int(st["fluid"].split("/")[0]) > 400, st)
react_go = "0.1:oreact 0.6:d233,274 0.65:u"  # «Реакция», then «Играть»
_, st = run("0.1:oreact", 1.0)
ok &= check("Реакция: in the games, opens on its menu", st["screen"] == "react" and st["react"] == "0/-1/0/0", st)
_, st = run(react_go, 1.2)
ok &= check("...«Играть»: red, wait", st["react"] == "2/0/0/0", st)
_, st = run(react_go + " 1.0:e", 1.3)
ok &= check("...a tap before green is «Рано!»", st["react"] == "2/2/0/0", st)
_, st = run(react_go, 7.0)
ok &= check("...then green, waiting for the tap", st["react"] == "2/1/0/0", st)
ev = react_go + "".join(f" {6.0 + 5.5 * i:.1f}:e" for i in range(5))
_, st = run(ev, 6.0 + 5.5 * 5, "react_done")
ok &= check("...five rounds: the result and a record", st["react"].startswith("3/-1/5/") and int(st["react"].split("/")[3]) > 0, st)
pairs_go = "0.1:opairs 0.6:d233,126 0.65:u"  # «Найди пару», «Легко»
_, st = run("0.1:opairs", 1.0)
ok &= check("Найди пару: in the games, opens on its menu", st["screen"] == "pairs" and st["pairs"] == "0/0/0", st)
_, st = run(pairs_go, 1.2, "pairs_play")
rgbp = Image.open(os.path.join(tmp, "pairs_play.png")).convert("RGB")
backs = sum(1 for p in rgbp.getdata() if p == (0x58, 0x5C, 0xE0) or (abs(p[0] - 0x5E) < 8 and abs(p[1] - 0x5C) < 8 and abs(p[2] - 0xE6) < 10))
ok &= check("...«Легко»: eight cards face down", st["pairs"] == "2/0/0" and backs > 8 * 5000, (st, backs))
ev = pairs_go + "".join(f" {1.0 + 0.6 * i:.1f}:c{i} {1.3 + 0.6 * i:.1f}:ct{i}" for i in range(8))
_, st = run(ev, 7.0, "pairs_done")
ok &= check("...all four pairs in four moves: done", st["pairs"] == "3/4/4", st)
_, st = run("0.2:x", 2.0, "handsup")
rgbu = Image.open(os.path.join(tmp, "handsup.png")).convert("RGB")
hl = sum(1 for p in rgbu.crop((40, 300, 180, 440)).getdata() if min(p) > 200)
hr = sum(1 for p in rgbu.crop((286, 300, 426, 440)).getdata() if min(p) > 200)
ok &= check("«Руки вверх» / «пиу-пиу»: afraid, both hands up", st["reaction"] == "hands" and st["mood"] == "afraid" and hl > 1500 and hr > 1500, (st, hl, hr))
_, st = run("0.2:x", 3.6)
ok &= check("...still shaking after 3 s", st["mood"] == "afraid", st)
_, st = run("0.2:x", 5.5)
ok &= check("...then it passes", st["reaction"] != "hands", st)
_, st = run("0.2:r", 1.6, "beg")
rgbb = Image.open(os.path.join(tmp, "beg.png")).convert("RGB")
bub = sum(1 for p in rgbb.crop((193, 22, 273, 102)).getdata() if min(p) > 200)
ok &= check("hungry, he asks: a thought bubble with a food over his head, puppy eyes", st["reaction"] == "begging" and bub > 1500, (st, bub))
_, st = run("0.2:r 1.5:d233,62 1.55:u", 2.2)
ok &= check("...a tap on the bubble feeds him that food", st["reaction"] == "food", st)
_, st = run("0.1:T2", 18)
ok &= check("...and he asks by himself when hungry and looking at you", st["reaction"] == "begging", st)
_, st = run("", 18)
ok &= check("...but not when he is full", st["reaction"] != "begging", st)
_, st = run("0.5:w", 2.0, "night")
rgbn = Image.open(os.path.join(tmp, "night.png")).convert("RGB")
blanket = sum(1 for p in rgbn.crop((60, 380, 400, 440)).getdata() if p[2] > 150 and p[0] < 160)
ok &= check("a palm over the screen: tucked in - a blanket, eyes shut, «Спокойной ночи!»", st["reaction"] == "goodnight" and st["display"] == "1" and blanket > 5000, (st, blanket))
_, st = run("0.5:w", 4.5)
ok &= check("...then dark, and asleep for real (energy comes back)", st["display"] == "0" and st["asleep"] == "1", st)
_, st = run("0.5:w 5.0:a0.7,0,0.7", 5.5)
ok &= check("...lifting him lights the screen, he sleeps on", st["display"] == "1" and st["asleep"] == "1", st)
_, st = run("0.5:w 5.0:P", 5.5)
ok &= check("...a button wakes him", st["display"] == "1" and st["asleep"] == "0" and st["reaction"].startswith("woken"), st)
_, st = run("0.1:T10", 33)
ok &= check("late in the evening he yawns and asks to be put to bed", st["reaction"] == "yawn", st)
_, st = run("0.5:w 4.5:d233,233 4.55:u", 5.0)
ok &= check("...a touch afterwards wakes him", st["display"] == "1" and st["asleep"] == "0", st)
_, st = run("0.2:P", 0.8)
ok &= check("the menu starts at Pip", st["screen"] == "menu", st)
a1, _ = run("0.1:oaquarium", 1.0, "aq1")
a2, st = run("0.1:oaquarium", 2.5, "aq2")
from PIL import ImageChops
moved = sum(1 for v in ImageChops.difference(a1, a2).getdata() if v > 40)
ok &= check("aquarium: the fish swim (the picture changes)", st["screen"] == "aquarium" and moved > 2000, (st["screen"], moved))
_, st = run("0.1:oaquarium", 40)
ok &= check("aquarium holds the screen on", st["display"] == "1", st)
_, st = run("0.2:T13", 1.0)
ok &= check("01:00 -> asleep on its own", st["mood"] == "asleep" and st["asleep"] == "1", st)
_, st = run("0.2:T13 0.6:d233,233 0.65:u", 1.0)
ok &= check("poke at night wakes him up", st["reaction"] == "woken" and st["asleep"] == "0", st)
_, st = run("0.2:T21", 1.0)
ok &= check("a day of neglect shows in the mood", st["mood"] in ("angry", "furious", "annoyed", "belligerent", "lonely", "despondent", "hurt", "sad",
                                                                  "bored", "cynical", "gloomy", "nervous", "sick"), st)
_, st = run("0.2:nrage 0.4:A", 1.0)
ok &= check("A returns to the automatic mood", st["auto"] == "1" and st["mood"] != "rage", st)

# the mood tree: every branch from its real input. `why` is kind.which (ui/pet.h): 1 rare card, 2 body, 3 aftertaste,
# 4 need, 5 night, 6 situation, 7 palette. K<knob>=<v> sets a knob of the tree, as the debug page does.
def pokes(n, t=0.2):
    return " ".join(f"{t + i * 0.25:.2f}:d233,233 {t + i * 0.25 + 0.05:.2f}:u" for i in range(n))
_, st = run(pokes(6), 1.9)
ok &= check("poked on: the second fed-up is furious", st["reaction"] == "fed" and st["mood"] == "furious", st)
_, st = run(pokes(12), 3.4)
ok &= check("poked on and on: swearing", st["reaction"] == "fed" and st["mood"] == "swearing", st)
_, st = run(pokes(3), 5.0)
ok &= check("fed up wears off as a minute of annoyed (aftertaste)", st["mood"] == "annoyed" and st["why"] == "3.7", st)
_, st = run("0.05:Kmeet_like=200 0.06:Kmeet_shy=1 0.2:km", 2.0)
ok &= check("meet: liked, shy", st["reaction"] == "shy" and st["mood"] == "shy", st)
_, st = run("0.05:Kmeet_like=200 0.06:Kmeet_shy=0 0.2:km", 2.0)
ok &= check("meet: liked -> love", st["reaction"] == "likes" and st["mood"] == "love", st)
_, st = run("0.05:Kmeet_like=-100 0.06:Kmeet_wary=1 0.2:km", 2.0)
ok &= check("meet: disliked, wary -> suspicious", st["reaction"] == "wary" and st["mood"] == "suspicious", st)
_, st = run("0.05:Kmeet_like=-100 0.06:Kmeet_wary=0 0.2:km", 2.0)
ok &= check("meet: disliked -> angry", st["reaction"] == "dislikes" and st["mood"] == "angry", st)
_, st = run("0.05:Kmeet_like=-100 " + pokes(3) + " 1.2:km", 3.0)
ok &= check("meet while annoyed: disliked -> belligerent", st["mood"] == "belligerent", st)
_, st = run("0.1:V35 2.5:V95 2.9:V35", 3.2)
ok &= check("a bang (95 dB over a quiet room) -> shocked", st["reaction"] == "bang" and st["mood"] == "shocked", st)
_, st = run("0.1:V40 2.5:V80 2.9:V40", 3.2)
ok &= check("a smaller bang (80 dB) -> afraid", st["reaction"] == "bang" and st["mood"] == "afraid", st)
_, st = run("0.1:V35 2.5:V95 2.9:V35", 6.0)
ok &= check("after a bang he stays afraid a while (aftertaste)", st["mood"] == "afraid" and st["why"] == "3.3", st)
_, st = run("0.1:V35 2.5:Q 4:Q", 6.0)
ok &= check("blowing on the mic is no bang", st["base"] != "afraid", st)
_, st = run("0.2:a0,-1,0", 2.0)
ok &= check("held upside down -> puzzled", st["reaction"] == "upside" and st["mood"] == "puzzled", st)
_, st = run("0.2:a0,-1,0 2.0:a0,1,0", 2.6)
ok &= check("turned back over: puzzled no more", st["reaction"] != "upside" and st["mood"] != "puzzled", st)
_, st = run("0.3:a0,0,0 0.6:a0,1,0", 1.2)
ok &= check("dropped (free fall) -> shocked, then afraid", st["reaction"] == "dropped" and st["mood"] == "shocked" and st["base"] == "afraid", st)
_, st = run("0.2:a0,0,-1 1.6:a0,1,0 2.0:a0,0,-1 3.4:a0,1,0", 4.0)
ok &= check("put to bed and picked up twice in a row -> indignant", st["reaction"] == "woke" and st["mood"] == "indignant", st)
_, st = run("0.2:a0,0,-1 1.6:a0,1,0", 4.0)
ok &= check("just woken: sleepy for a while (situation)", st["mood"] == "sleepy" and st["why"] == "6.0", st)
_, st = run("0.1:H3 0.2:L2 0.4:N 0.5:N 0.6:N", 1.2)
ok &= check("three notifications at once -> dismayed", st["reaction"] == "flood" and st["mood"] == "dismayed" and st["why"] == "3.4", st)
_, st = run("0.1:H3 0.2:L2 0.4:N 6:N 12:N", 12.5)
ok &= check("notifications one by one: no flood", st["reaction"] != "flood" and st["base"] != "dismayed", st)
_, st = run("0.2:L2 0.4:C1 0.7:P", 1.2)
ok &= check("call answered -> he nods (yes)", st["reaction"] == "answered" and st["mood"] == "yes", st)
_, st = run("0.2:L2 0.4:C1 0.7:B", 1.2)
ok &= check("call declined -> he shakes his head (no)", st["reaction"] == "declined" and st["mood"] == "no", st)
_, st = run("0.2:L2 0.4:C1 0.8:C0", 1.4)
ok &= check("missed call -> puzzled", st["reaction"] == "missed" and st["mood"] == "puzzled", st)
_, st = run("0.2:L1 0.5:P", 1.0)
ok &= check("phone paired -> yes", st["reaction"] == "paired" and st["mood"] == "yes", st)
_, st = run("0.2:T6 0.6:d233,233 0.65:u", 1.2)
ok &= check("back after 6 h, loved enough -> glad (love, then happy for a while)",
            st["reaction"] == "glad" and st["mood"] == "love" and st["base"] == "happy", st)
_, st = run("0.2:T10 0.6:d233,233 0.65:u", 1.2)
ok &= check("back after 10 h, neglected -> sulks (hurt)", st["reaction"] == "sulks" and st["mood"] == "hurt" and st["why"] == "3.5", st)
stroke_late = " ".join(f"{1.05 + i * 0.05:.2f}:m{150 if i % 8 < 4 else 320},233" for i in range(70))
_, st = run("0.2:T10 0.6:d233,233 0.65:u 1.0:d150,233 " + stroke_late, 5.0)
ok &= check("sulking, stroked -> made up", st["why"] != "3.5", st)
for card in ("stoned", "pinkeye"):
    _, st = run(f"0.2:R{card}", 1.0)
    ok &= check(f"rare card -> {card}", st["mood"] == card and st["why"].startswith("1."), st)
_, st = run("0.1:J15", 1.0)
ok &= check("battery 15% -> nervous", st["mood"] == "nervous" and st["why"] == "2.3", st)
_, st = run("0.1:J3", 1.0)
ok &= check("battery 3% -> sick", st["mood"] == "sick" and st["why"] == "2.0", st)
_, st = run("0.1:J50 0.4:J50+ 0.6:T0.05", 6.0)
ok &= check("on the charger a while -> comfy", st["mood"] == "comfy" and st["why"] == "6.2", st)
_, st = run("0.2:W", 20.0)
ok &= check("out on a walk -> curious / amazed", st["mood"] in ("curious", "amazed") and st["why"] == "6.1", st)
_, st = run("0.3:F 0.6:F", 1.0)
ok &= check("fed twice when full -> disgusted", st["reaction"] == "enough" and st["mood"] == "disgusted", st)
_, st = run("0.2:T8 0.5:G", 1.0)
ok &= check("bored, offered a game -> yes", st["reaction"] == "play" and st["mood"] == "yes", st)
_, st = run("0.2:T8.5 " + " ".join(f"0.{3 + i}:F" for i in range(7)), 1.2)  # fed: hunger comes back within hours now
ok &= check("20:30 -> the evening palettes", st["why"].startswith("7.") and int(st["why"][2:]) >= 4, st)
def xo(turns):  # endless noughts and crosses with Pip: each turn taps cells in this order, the first free one counts
    ev, t = ["0.1:oxo"], 0.6
    for pri in turns:
        for c in map(int, pri):
            ev += [f"{t:.2f}:d{137 + c % 3 * 96},{137 + c // 3 * 96}", f"{t + 0.02:.2f}:u"]
            t += 0.04
        t += 0.8
    return run(" ".join(ev), round(t, 2))[1]
games = {}
for turns in (["715428360", "527461308", "380176542", "082634751"],
              ["385761204", "508623174", "053426187", "843025716", "836427105", "128704356"]):
    st = xo(turns)
    games[st["reaction"]] = st
    ok &= check(f"noughts and crosses: {st['reaction']} -> " + ("smug" if st["reaction"] == "won" else "no, then indignant"),
                (st["reaction"], st["mood"], st["base"]) in (("won", "smug", "smug"), ("lost", "no", "indignant")), st)
ok &= check("noughts and crosses: he both won and lost (if not, Pip's moves changed: pick new taps)", set(games) == {"won", "lost"}, games)
# yes / no: the eyes swing up and down / side to side
for name, axis in (("yes", 1), ("no", 0)):
    pos = [eyes(run(f"0:n{name}", 1.5 + i * 0.06, "sw")[0])[:2] for i in range(8)]
    swing = [max(p[k] for p in pos) - min(p[k] for p in pos) for k in (0, 1)]
    ok &= check(f"{name}: the eyes swing {'up and down' if axis else 'side to side'}", swing[axis] > 12 and swing[axis] > 2 * swing[1 - axis], swing)

# apps: navigation with a finger and the side buttons
flick0 = "0.5:d360,240 0.6:m300,240 0.7:m200,240 0.75:u"
flick = "0.01:H0 " + flick0  # Тишина (hidden in the Style app) keeps the honeycomb tests
_, st = run(flick, 1.2)
ok &= check("quick flick on Pip -> menu (not petting)", st["screen"] == "menu" and st["reaction"] != "pet", st)
_, st = run(flick + " 1.2:d233,233 1.25:u", 1.8)
ok &= check("honeycomb: tap the middle icon -> care", st["screen"] == "care", st)
_, st = run(flick + " 1.2:d171,125 1.25:u", 1.8)
ok &= check("honeycomb: tap a neighbour -> clock", st["screen"] == "clock", st)
_, st = run(flick + " 1.2:d330,330 1.3:m260,260 1.4:m180,180 1.45:u 2.2:P", 2.8)
ok &= check("honeycomb: pan, top button opens the app now in focus (not clock)", st["screen"] not in ("clock", "menu", "pip"), st)
_, st = run(flick + " 1.2:d40,233 1.25:u 1.35:d40,233 1.4:u", 1.9)
ok &= check("honeycomb: double tap on nothing -> Pip", st["screen"] == "pip", st)
_, st = run("0.01:H0 0.2:Y " + flick0 + " 1.2:d330,196 1.3:m250,196 1.4:m160,196 1.45:u 2:d233,196 2.05:u", 2.6)
ok &= check("carousel style still works: flick, tap -> clock", st["screen"] == "clock", st)
_, st = run(flick + " 1.2:d233,233 1.25:u 2:d233,150 2.05:m233,220 2.1:m233,300 2.15:u", 2.8)
ok &= check("swipe down in an app -> menu", st["screen"] == "menu", st)
_, st = run("0.2:P 0.7:P", 1.2)
ok &= check("top button: Pip -> menu -> the app in the middle", st["screen"] == "care", st)
_, st = run("0.2:oqr 0.6:B 1.2:B", 1.8)
ok &= check("bottom button: app -> menu -> Pip", st["screen"] == "pip", st)
_, st = run("0.3:B", 1.0)
ok &= check("bottom button on Pip -> the pocket lock: dark", st["display"] == "0", st)
_, st = run("0.3:B 0.8:d233,233 0.9:u 1.2:P 1.5:N 1.8:a0,0,-1 2.4:a0.7,0,0.7", 3.0)
ok &= check("...a touch, the top button, a notification, turning him over: still dark", st["display"] == "0" and st["screen"] == "pip", st)
_, st = run("0.3:B 0.6:W 3.2:W", 3.4)
ok &= check("...but steps still count", int(st["steps"]) > 0 and st["display"] == "0", st)
_, st = run("0.3:B 1.0:B", 1.4)
ok &= check("...the bottom button again: lit", st["display"] == "1" and st["screen"] == "pip", st)
_, st = run("0.2:ostopwatch 0.5:P 1.0:P 1.4:B", 1.8)
ok &= check("stopwatch keeps both buttons (start/lap, reset)", st["screen"] == "stopwatch", st)
_, st = run("0.2:otimer 0.6:d179,325 0.65:u", 3.0)
ok &= check("timer starts", st["screen"] == "timer", st)
_, st = run("0.01:H0 0.2:otimer 0.4:d62,320 0.5:m85,350 0.6:m100,372 0.7:u 0.9:d179,325 0.95:u", 64)  # knob to 1 min, start
ok &= check("1-minute timer rings: back to Pip, surprised", st["screen"] == "pip" and st["reaction"] == "time's", st)
_, st = run("0.3:S 1.0:S 1.8:S 2.5:S 3.3:S 4.0:S", 4.5)
ok &= check("shaken three times in a row -> dull for a while", st["mood"] == "dull" and st["reaction"] == "shaken", st)

# themes: picked in the Style app, the list menu, and every app opening in every theme
_, st = run("0.05:H3 0.2:ostyle 0.5:d233,194 0.55:u 0.9:P", 1.4)
ok &= check("Style app (Диагностика): tap Приборка, top button applies -> theme 1", st["theme"] == "1" and st["screen"] == "menu", st)
_, st = run("0.05:H1 0.2:ostyle 0.6:d233,200 0.65:u", 1.4)
ok &= check("Style app (Приборка): tap Диагностика -> theme 3; Тишина and Apple are not offered", st["theme"] == "3" and st["screen"] == "menu", st)
_, st = run("0.2:ostyle 0.6:d233,200 0.65:u 1.2:ostyle 1.5:d233,194 1.55:u 1.9:P 2.5:P", 3.0)
ok &= check("style back and forth from inside the Style app, then the menu opens the app in focus again", st["theme"] == "1" and st["screen"] == "style", st)
_, st = run("0.3:P", 0.8)
ok &= check("Приборка is the default style", st["theme"] == "1", st)
_, st = run("0.1:H1 " + flick0 + " 1.2:d233,233 1.25:u", 1.8)
ok &= check("Приборка list menu: tap the middle row -> care", st["screen"] == "care", st)
_, st = run("0.1:H1 " + flick0 + " 1.2:d233,300 1.25:m233,260 1.3:m233,244 1.6:u 2.2:d233,233 2.25:u", 2.8)
ok &= check("list menu: drag up a row, hold, let go, tap the middle -> clock", st["screen"] == "clock", st)
_, st = run("0.1:H3 0.2:P 0.5:d233,330 0.53:m233,280 0.56:m233,230 0.59:m233,180 0.6:u 2.2:P", 2.6)
ok &= check("list menu: a flick coasts several rows and lands on one", st["screen"] not in ("menu", "clock", "care", "qr"), st)
# the clock's faces: hold the face to pick one; swipe, tap / top keeps it, bottom leaves it as it was
hold = "0.05:H1 0.2:oclock 0.5:d233,233 1.3:u"
swipe = lambda t: f"{t}:d340,240 {t + .03:.2f}:m280,240 {t + .06:.2f}:m200,240 {t + .09:.2f}:m120,240 {t + .1:.2f}:u"
_, st = run(hold + " " + swipe(1.5) + " 2.2:d233,233 2.25:u", 2.6)
ok &= check("clock: hold, swipe left, tap -> the word face, still in the clock", st["face"] == "4" and st["screen"] == "clock", st)
_, st = run(hold + " " + swipe(1.5) + " 2.2:B", 2.6)
ok &= check("clock picker: bottom button leaves the face as it was", st["face"] == "-1" and st["screen"] == "clock", st)
_, st = run("0.05:I4 " + hold + " 1.5:d120,240 1.53:m180,240 1.56:m260,240 1.59:m340,240 1.6:u 2.2:P", 2.6)
ok &= check("clock picker: back to the theme's own face -> -1 (it follows the theme)", st["face"] == "-1", st)
_, st = run(hold + " 1.32:d233,150 1.35:m233,230 1.38:m233,310 1.41:m233,390 1.44:u", 2.2)
ok &= check("clock picker: swipe down leaves to the menu, no face picked", st["face"] == "-1" and st["screen"] == "menu", st)
_, st = run("0.05:H1 0.2:oclock 0.5:d233,233 0.9:u 1.2:P", 1.5)
ok &= check("clock: a short hold is no picker (the top button goes back)", st["screen"] == "menu", st)
for theme in (1, 3):
    faces, _ = zip(*[run(f"0.05:H{theme} 0.1:I{f} 0.2:oclock", 0.6, f"face{f}") for f in (-1, 0, 1, 2, 4)])
    same = [i for i in range(1, 5) for j in range(i) if faces[i].tobytes() == faces[j].tobytes() and not (theme == 1 and {i, j} == {0, 2})]
    ok &= check(f"theme {theme}: every face draws something of its own", not same and all(f.getbbox() for f in faces), same)
app_ids = ["bt", "clock", "aquarium", "fluid", "care", "qr", "noise", "badge", "games", "xo", "eight", "coin", "dice", "maze", "math", "react", "pairs", "timer", "stopwatch", "torch", "ball", "style", "notify", "music", "camera", "remote"]
# the maze: the physics on its own (perfect mazes, a steered ball gets out, nothing shakes it through a wall), then the app
r = subprocess.run([os.path.join(os.path.dirname(sim), "maze_test")], capture_output=True, text=True)
ok &= check("maze: perfect mazes, a steered ball gets out, never through a wall (maze_test)", r.returncode == 0, r.stderr.strip())
def blob(img):  # the ball: the only white thick enough for a 9x9 square (walls are 4-5 px)
    w = lambda x, y: img.getpixel((x, y)) > 200
    pts = [(x, y) for y in range(70, 400, 2) for x in range(70, 400, 2) if all(w(x + dx, y + dy) for dx in (-4, 0, 4) for dy in (-4, 0, 4))]
    return (sum(p[0] for p in pts) / len(pts), sum(p[1] for p in pts) / len(pts)) if pts else None
held = "0:a0,0.6,0.8 0.1:H1 0.3:omaze"
b0, b1 = blob(run(held, 0.9)[0]), blob(run(held + " 1.0:a0,0.9,0.43 2.0:a-0.4,0.82,0.4", 3.4)[0])
ok &= check("maze: tilt down, then right -> the ball rolls down and right", b0 and b1 and b1[1] > b0[1] + 30 and b1[0] > b0[0] + 30, (b0, b1))
_, st = run(held + " 1.0:P", 1.4)
ok &= check("maze: top button deals a new one, stays in the app", st["screen"] == "maze", st)
_, st = run("0.1:H1 0.3:ogames 0.8:B", 1.6)
ok &= check("games in the list menu: bottom button goes back to the menu, not to Pip", st["screen"] == "menu", st)
_, st = run("0.1:H1 0.3:odice 0.6:B", 1.4)
ok &= check("back out of a game lands in the list menu (on the games)", st["screen"] == "menu", st)
_, st = run("0.1:L2 0.4:N", 0.9)
ok &= check("a notification shows a banner (its text hidden by default)", st["screen"] == "banner", st)
_, st = run("0.1:L2 0.3:onotify 0.6:d233,86 0.65:u 0.9:B 1.3:N", 1.7)
ok &= check("privacy off: no banner, nothing kept", st["screen"] != "banner", st)
_, st = run("0.05:H1", 33)
ok &= check("left alone 30 s: the screen sleeps", st["display"] == "0", st)
_, st = run("0.05:H1 34:d233,233 34.1:u", 36)
ok &= check("asleep: a touch wakes him", st["display"] == "1", st)
_, st = run("0.05:H1 0:a0,0,1 34:a0,0.6,0.8", 36)
ok &= check("asleep: picked up (turned) wakes him", st["display"] == "1", st)
for g in ("ball", "xo", "maze"):
    _, st = run(f"0.05:H1 0.3:o{g}", 40)
    ok &= check(f"a game ({g}) holds the screen on", (st["display"], st["screen"]) == ("1", g), st)
_, st = run("0.05:H1 0.3:obadge", 36)
ok &= check("the badge holds him awake", (st["display"], st["screen"]) == ("1", "badge"), st)
img, st = run("0.3:Z", 40); img = img.convert("RGB")
ok &= check("updating: the notice stays lit until the reset", st["display"] == "1" and img.getpixel((233, 140)) == (0, 0, 0) and max(img.crop((120, 170, 346, 210)).getdata()) > (200, 200, 200), st)
for t in range(4):
    bad = []
    for a in app_ids:
        img, st = run(f"0.1:H{t} 0.3:o{a}", 0.9, "th")
        lit = sum(1 for y in range(0, 466, 6) for x in range(0, 466, 6) if abs(img.getpixel((x, y)) - img.getpixel((233, 8))) > 40)
        want = "menu" if a == "games" and t in (1, 3) else a  # in the list menu, "games" turns the list into the games
        if st["screen"] != want or lit < 20: bad.append((a, st["screen"], lit))
    ok &= check(f"theme {t}: all {len(app_ids)} apps open and draw something", not bad, bad)

# Диагностика: the terminal layouts drive the same apps through the buttons the hints promise
_, st = run("0.1:H3 0.2:P 0.5:d233,300 0.55:m233,260 0.6:m233,244 0.9:u 1.5:P", 1.9)
ok &= check("Диагностика list: drag up a row, top button opens the focused app -> clock", st["screen"] == "clock", st)
_, st = run("0.1:H3 0.2:ostopwatch 0.5:B", 0.9)
ok &= check("stopwatch at zero: bottom button leaves -> menu", st["screen"] == "menu", st)
_, st = run("0.1:H3 0.2:otimer 0.4:d243,40 0.45:m240,40 0.5:u 0.8:P", 63.5)
ok &= check("Диагностика timer: ring set to 1 min, top button starts, it rings", st["screen"] == "pip" and st["reaction"] == "time's", st)

# the iPhone (a fake one): pairing, the banner, calls, music and the camera send the right commands back
_, st = run("0.1:H3 0.2:L1", 0.6)
ok &= check("phone: pairing shows the code on top", st["screen"] == "pair", st)
_, st = run("0.1:H3 0.2:L1 0.5:P", 0.9)
ok &= check("phone: top button confirms the code -> pair_ok, back to Pip", st["phone"] == "pair_ok" and st["screen"] == "pip", st)
_, st = run("0.1:H3 0.2:L2 0.4:N", 0.8)
ok &= check("phone: a notification drops a banner over Pip", st["screen"] == "banner", st)
_, st = run("0.1:H3 0.2:L2 0.4:N", 7.0)
ok &= check("phone: the banner goes by itself after 6 s", st["screen"] == "pip", st)
_, st = run("0.1:H3 0.2:L2 0.4:N 0.8:P 1.3:P", 1.7)
ok &= check("phone: banner -> top opens it -> top again marks it read on the phone", st["phone"] == "note_dismiss" and st["screen"] == "notify", st)
_, st = run("0.1:H3 0.2:L2 0.4:N 0.5:N 0.6:N 0.8:onotify 1.2:B", 1.6)
ok &= check("phone: the notification list leaves with the bottom button", st["screen"] == "menu", st)
_, st = run("0.1:H3 0.2:L2 0.4:C1", 0.8)
ok &= check("phone: an incoming call takes the screen", st["screen"] == "call", st)
_, st = run("0.1:H3 0.2:L2 0.4:C1 0.7:B", 1.0)
ok &= check("phone: bottom button declines the call", st["phone"] == "call_decline" and st["screen"] == "pip", st)
_, st = run("0.1:H3 0.2:L2 0.3:M1 0.4:omusic 0.8:P", 1.1)
ok &= check("phone: music, top button -> play_pause", st["phone"] == "play_pause" and st["screen"] == "music", st)
_, st = run("0.1:H3 0.2:L2 0.3:M1 0.4:omusic 0.8:d330,240 0.83:m230,240 0.86:m120,240 0.9:u", 1.2)
ok &= check("phone: music, swipe left -> next track", st["phone"] == "next", st)
_, st = run("0.1:H3 0.2:L2 0.3:M1 0.4:omusic 0.8:d233,200 0.9:m233,240 1.0:m233,280 1.1:m233,320 1.2:u", 1.5)
ok &= check("phone: music, drag down turns the volume down and stays in the app", st["phone"] == "vol_down" and st["screen"] == "music", st)
_, st = run("0.1:H3 0.2:L2 0.4:ocamera 0.8:P", 4.2)
ok &= check("phone: camera, top button, 3 s countdown -> one shot", st["shots"] == "1" and st["screen"] == "camera", st)
_, st = run("0.1:H3 0.2:L2 0.4:ocamera 0.8:P 1.5:B", 4.2)
ok &= check("phone: camera, bottom button cancels the countdown", st["shots"] == "0", st)
# the slide remote: a computer pairs like the phone does, the buttons turn slides, a held finger aims the pointer
_, st = run("0.1:H1 0.3:oremote", 0.8)
ok &= check("remote without a computer: shows how to pair, the computer gets nothing", st["screen"] == "remote" and st["host"] == "off", st)
_, st = run("0.1:H1 0.3:oremote 0.6:P", 1.0)
ok &= check("remote without a computer: a button goes back to the menu, nothing is sent", st["screen"] == "menu" and st["clicks"] == "0", st)
_, st = run("0.1:H3 0.2:X1", 0.6)
ok &= check("remote: a computer asks to pair -> the code on top", st["screen"] == "pair" and st["host"] == "pairing", st)
_, st = run("0.1:H3 0.2:X1 0.5:P", 0.9)
ok &= check("remote: top button confirms the code -> the computer is on", st["host"] == "on" and st["screen"] == "pip", st)
_, st = run("0.1:H1 0.1:X2 0.3:oremote 0.6:P 0.9:P 1.2:B", 1.6)
ok &= check("remote: top button twice -> Page Down twice, bottom -> Page Up, no clicks, stays in the app",
            (st["nexts"], st["prevs"], st["clicks"], st["screen"]) == ("2", "1", "0", "remote"), st)
_, st = run("0.1:H1 0.1:X2 0.3:oremote 0.5:B1.2 0.6:g20,0,0 1.6:g0,0,0", 2.0)
ok &= check("remote: bottom held, Pip raised -> the page scrolls down, no Page Up", int(st["scroll"]) >= 5 and st["prevs"] == "0", st)
_, st = run("0.1:H1 0.1:X2 0.3:oremote 0.5:B1.2 0.6:g-20,0,0 1.6:g0,0,0", 2.0)
ok &= check("remote: bottom held, Pip lowered -> the page scrolls up", int(st["scroll"]) <= -5 and st["prevs"] == "0", st)
_, st = run("0:a0,0,1 0.1:H1 0.1:X2 0.3:oremote 0.5:B1.2 0.6:g20,0,0 1.6:g0,0,0", 2.0)
ok &= check("remote: flat in the palm, bottom held, top edge raised -> scrolls down too", int(st["scroll"]) >= 5, st)
_, st = run("0.1:H1 0.1:X2 0.3:oremote 0.5:B1.2", 2.0)
ok &= check("remote: bottom held still -> nothing at all (no Page Up, no scroll)", (st["prevs"], st["scroll"]) == ("0", "0"), st)
_, st = run("0.1:H1 0.1:X2 0.3:oremote 0.5:B0.15 0.55:g20,0,0 0.9:g0,0,0", 1.2)
ok &= check("remote: a quick press while the hand moves is still Page Up, not a scroll", (st["prevs"], st["scroll"]) == ("1", "0"), st)
_, st = run("0.1:H1 0.1:X2 0.3:oremote 0.5:d233,233 0.6:g0,-30,0 1.6:g0,0,0 1.9:u", 2.2)
ok &= check("remote: finger held, turn right -> the pointer goes right, no click", int(st["mx"]) > 300 and abs(int(st["my"])) < 20 and st["clicks"] == "0", st)
_, st = run("0.1:H1 0.1:X2 0.3:oremote 0.5:d233,233 0.6:g20,0,0 1.6:g0,0,0 1.9:u", 2.2)
ok &= check("remote: finger held, tip up -> the pointer goes up", int(st["my"]) < -200 and abs(int(st["mx"])) < 20, st)
_, st = run("0:a0,0,1 0.1:H1 0.1:X2 0.3:oremote 0.5:d233,233 0.6:g0,0,-30 1.6:g0,0,0 1.9:u", 2.2)
ok &= check("remote: flat in the palm, turned right about the vertical (z) -> the pointer goes right too", int(st["mx"]) > 300 and abs(int(st["my"])) < 20, st)
_, st = run("0:a0,0,1 0.1:H1 0.1:X2 0.3:oremote 0.5:d233,233 0.6:g20,0,0 1.6:g0,0,0 1.9:u", 2.2)
ok &= check("remote: flat in the palm, top edge tipped up -> the pointer goes up", int(st["my"]) < -200 and abs(int(st["mx"])) < 20, st)
_, st = run("0.1:H1 0.1:X2 0.3:oremote 0.4:g5,-4,3 2.4:d233,233 2.5:g5,-4,3 3.5:u", 3.8)
ok &= check("remote: the gyroscope's steady drift is learnt while no finger is down", abs(int(st["mx"])) < 40 and abs(int(st["my"])) < 40, st)
_, st = run("0.1:H1 0.1:X2 0.3:oremote 0.6:g0,-30,0 1.6:g0,0,0", 1.9)
ok &= check("remote: no finger, no pointer (the hand can wave freely)", st["mx"] == "0" and st["my"] == "0", st)
_, st = run("0.1:H1 0.1:X2 0.3:oremote 0.6:d233,233 0.7:u", 1.0)
ok &= check("remote: a short tap clicks", st["clicks"] == "1", st)
_, st = run("0.1:H1 0.1:X2 0.3:oremote 0.6:d233,233 0.65:u 0.75:d233,233 0.8:u", 1.2)
ok &= check("remote: a double tap is a double click, no drag", (st["clicks"], st["drags"]) == ("2", "0"), st)
_, st = run("0.1:H1 0.1:X2 0.3:oremote 0.6:d233,233 0.65:u 0.75:d233,233 1.1:g0,-30,0 1.8:g0,0,0", 2.0)
ok &= check("remote: tap, then hold and turn -> a drag: the button held while the pointer moves", (st["clicks"], st["drags"], st["held"]) == ("0", "1", "1") and int(st["mx"]) > 150, st)
_, st = run("0.1:H1 0.1:X2 0.3:oremote 0.6:d233,233 0.65:u 0.75:d233,233 1.1:g0,-30,0 1.8:g0,0,0 1.9:u", 2.2)
ok &= check("remote: the finger lifted ends the drag (the button let go)", (st["drags"], st["held"]) == ("1", "0"), st)
_, st = run("0.1:H1 0.1:X2 0.3:oremote 0.6:d233,150 0.65:m233,250 0.7:m233,350 0.75:u", 1.4)
ok &= check("remote: swipe down leaves the app", st["screen"] != "remote", st)
# the music app on a computer: the same gestures as media keys; with the phone here too a tap picks which one
_, st = run("0.1:H1 0.1:X2 0.3:omusic 0.6:P", 1.0)
ok &= check("music on a computer: top button -> play/pause media key", st["media"] == "play_pause" and st["screen"] == "music", st)
_, st = run("0.1:H1 0.1:X2 0.3:omusic 0.6:d330,240 0.63:m230,240 0.66:m120,240 0.7:u", 1.2)
ok &= check("music on a computer: swipe left -> next track key", st["media"] == "track_next", st)
_, st = run("0.1:H1 0.1:X2 0.3:omusic 0.6:d233,200 0.7:m233,240 0.8:m233,280 0.9:m233,320 1.0:u", 1.5)
ok &= check("music on a computer: drag down -> volume down key, stays in the app", st["media"] == "vol_down" and st["screen"] == "music", st)
_, st = run("0.1:H1 0.1:X2 0.15:L2 0.2:M1 0.3:omusic 0.6:P", 1.0)
ok &= check("music with the phone and a computer: the computer by default", st["media"] == "play_pause" and st["phone"] == "-", st)
_, st = run("0.1:H1 0.1:X2 0.15:L2 0.2:M1 0.3:omusic 0.6:d233,233 0.65:u 1.0:P", 1.4)
ok &= check("music with both: a tap -> the iPhone gets the next press", st["phone"] == "play_pause" and st["media"] == "-", st)
_, st = run("0.1:H1 0.1:X2 0.15:L2 0.2:M1 0.3:omusic 0.6:d233,233 0.65:u 1.0:d233,233 1.05:u 1.5:P", 1.9)
ok &= check("music with both: a second tap -> back to the computer", st["media"] == "play_pause" and st["phone"] == "-", st)
_, st = run("0.1:H1 0.1:X2 0.15:L2 0.2:M1 0.3:omusic 0.6:X0 0.9:P", 1.3)
ok &= check("music: the computer leaves -> the iPhone's music again", st["phone"] == "play_pause" and st["screen"] == "music", st)
for t in range(4):
    img, st = run(f"0.1:H{t} 0.1:X2 0.3:omusic", 0.8, "th")
    lit = sum(1 for y in range(0, 466, 6) for x in range(0, 466, 6) if abs(img.getpixel((x, y)) - img.getpixel((233, 8))) > 40)
    ok &= check(f"theme {t}: music on a computer draws", st["screen"] == "music" and lit > 20, (st["screen"], lit))
for t in range(4):
    img, st = run(f"0.1:H{t} 0.1:X2 0.3:oremote", 0.8, "th")
    lit = sum(1 for y in range(0, 466, 6) for x in range(0, 466, 6) if abs(img.getpixel((x, y)) - img.getpixel((233, 8))) > 40)
    ok &= check(f"theme {t}: the remote draws its pad with a computer on", st["screen"] == "remote" and lit > 20, (st["screen"], lit))
for t in (0, 2):
    bad = []
    for a in ("notify", "music", "camera"):
        img, st = run(f"0.1:H{t} 0.15:L2 0.25:M1 0.3:o{a} 0.5:N", 0.9, "th")  # in the list app a new one lands in the list
        lit = sum(1 for y in range(0, 466, 6) for x in range(0, 466, 6) if abs(img.getpixel((x, y)) - img.getpixel((233, 8))) > 40)
        if st["screen"] != (a if a == "notify" else "banner") or lit < 20: bad.append((a, st["screen"], lit))
    ok &= check(f"theme {t}: the phone apps draw with a phone connected (banners over the others)", not bad, bad)

# voice: the synth itself, and Pip speaking through the real paths
r = subprocess.run([os.path.join(os.path.dirname(sim), "voice_test")], capture_output=True, text=True)
ok &= check("voice: 16 sounds audible, ending, pitched right (voice_test)", r.returncode == 0, r.stderr.strip())
import wave, struct
def loudness(events, secs, windows):
    path = os.path.join(tmp, "v.wav")
    subprocess.run([sim, "--out", os.path.join(tmp, "v.png"), "--wav", path, "--secs", str(secs), "--events", events], check=True, capture_output=True)
    w = wave.open(path); d = struct.unpack(f"<{w.getnframes()}h", w.readframes(w.getnframes()))
    return [(sum(x * x for x in d[int(a * 16000):int(b * 16000)]) / max(1, int((b - a) * 16000))) ** .5 for a, b in windows]
quiet, poked = loudness("0.5:d233,233 0.55:u", 1.0, [(0, .45), (.5, .8)])
ok &= check("silent at rest, a poke says eep", quiet < 50 and poked > 1000, (quiet, poked))
rings = loudness("0.01:H0 0.2:otimer 0.4:d62,320 0.5:m85,350 0.6:m100,372 0.7:u 0.9:d179,325 0.95:u", 63, [(61.0, 62.5)])[0]
ok &= check("the timer sings when it rings", rings > 1000, rings)
ticks = loudness("0.1:H3 0.2:P 0.6:d233,330 0.63:m233,280 0.66:m233,230 0.69:m233,180 0.7:u", 2.0, [(0.3, 0.55), (0.6, 1.4)])
ok &= check("the menu wheel clicks as rows pass, silent before", ticks[0] < 50 and ticks[1] > 300, ticks)
curse = loudness("0:nswearing", 11, [(0, 0.5), (1.2, 4.8), (5.0, 5.5), (6.2, 9.8), (10.0, 10.5)])
ok &= check("swearing: one curse and its beep every 5 s, quiet between", min(curse[0::2]) > 1000 and max(curse[1::2]) < 50, curse)
muted = loudness("0.01:H0 0.2:ocare 0.5:d378,366 0.55:u 1:B 1.4:B 2:d233,233 2.05:u", 2.6, [(2.05, 2.4)])[0]
ok &= check("sound off in the care app mutes him", muted < 50, muted)

# Quick QR: every code on screen must scan back to its link (a phone camera's job, done by OpenCV)
try:
    import cv2
    links = re.findall(r'"(https?://[^"]+)"', open(os.path.join(os.path.dirname(__file__), "..", "ui", "profile.c")).read())  # the default links
    for theme in (0, 3):  # dark modules on white, and the terminal's background-coloured modules on its ink plate
        ev = f"0.1:H{theme} 0.2:oqr"
        for k in range(len(links)):
            path = os.path.join(tmp, f"qr{k}.png")
            subprocess.run([sim, "--out", path, "--secs", str(0.6 + k * 0.6), "--events", ev], check=True, capture_output=True)
            got = cv2.QRCodeDetector().detectAndDecode(cv2.imread(path))[0]
            ok &= check(f"theme {theme}: QR {k + 1} scans to {links[k]}", got == links[k], got)
            t = 0.6 + k * 0.6  # swipe left to the next code
            ev += f" {t:.2f}:d330,240 {t + .03:.2f}:m230,240 {t + .06:.2f}:m120,240 {t + .09:.2f}:u"
except ImportError:
    print("skip  QR scan check (no OpenCV)")

names = subprocess.run([sim, "--list"], check=True, capture_output=True, text=True).stdout.split()
ok &= check(f"{len(names)} moods, all with a table entry", len(names) >= 40, names)
for n in names:  # every mood shows up as itself and draws eyes (asleep is a thin line, still bright)
    img, st = run(f"0:n{n}", 2.0, "m")
    ok &= check(f"mood {n} renders", st["mood"] == n and eyes(img)[2] > 0, st)
print("ok" if ok else "FAILED")
sys.exit(0 if ok else 1)
