"""Builds the vertical YouTube Short of the design slide show (docs/design_slides) with ffmpeg.

Needs: Python 3 with pillow and numpy (py -m pip install pillow numpy), ffmpeg (winget install Gyan.FFmpeg), and the slide folder
(slide_02..11.png, anim.js, anim/) made by the design slide test (HL2_DESIGN_SLIDES).

    py docs/design_slides/make_short.py [output.mp4] [music.mp3]

With a music file the track is cut to the video's length, levelled (-16 LUFS), faded in over 1 s and out over 3 s and mixed in.
The panel positions below are the ones the slide generator in tests/widgets/design_sheet_tests.cpp draws; if a slide's layout changes, change them here.
"""
import glob, os, re, shutil, subprocess, sys, tempfile
import numpy as np
from PIL import Image, ImageDraw, ImageFont

S = os.path.dirname(os.path.abspath(__file__))
FF = shutil.which('ffmpeg') or (glob.glob(os.path.expandvars(r'%LOCALAPPDATA%\Microsoft\WinGet\Packages\Gyan.FFmpeg*\ffmpeg-*\bin\ffmpeg.exe')) or [None])[0]
if not FF:
    sys.exit('ffmpeg not found (winget install Gyan.FFmpeg)')
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.expanduser('~'), 'Desktop', 'Transmission One designs - YouTube Short.mp4')
MUSIC = sys.argv[2] if len(sys.argv) > 2 else None
WORK = tempfile.mkdtemp(prefix='t1_short_')
W, H = 1080, 1920
BG = (11, 12, 15)
GREEN = (0, 255, 120)
AMBER = (255, 176, 0)
WHITE = (240, 240, 240)
GREY = (154, 154, 162)

def font(size, bold=False):
    for name in (('segoeuib.ttf' if bold else 'segoeui.ttf'), 'arialbd.ttf' if bold else 'arial.ttf'):
        try:
            return ImageFont.truetype(os.path.join(r'C:\Windows\Fonts', name), size)
        except OSError:
            pass
    return ImageFont.load_default()

# animation tiles from anim.js
anim_text = open(os.path.join(S, 'anim.js'), encoding='utf-8').read()
TILES = {}
for m in re.finditer(r'"(slide_\d+\.png)":\[(.*?)\],(?="slide|\})', anim_text):
    tiles = []
    for t in re.finditer(r'\{x:(\d+),y:(\d+),w:(\d+),h:(\d+),dir:"([^"]+)",count:(\d+),fps:(\d+)\}', m.group(2)):
        x, y, w, h, d, c, f = t.groups()
        tiles.append(dict(x=int(x), y=int(y), w=int(w), h=int(h), dir=d, count=int(c), fps=int(f)))
    TILES[m.group(1)] = tiles

def R(x0, y0, x1, y1):
    return (x0, y0, x1, y1)

# (slide number, section title, content rect or tile index, caption rect)
P = []
def add(slide, title, content, cap, tile=None):
    P.append(dict(slide=slide, title=title, content=content, cap=cap, tile=tile))

# slide 2: dial, caption is inside the run under each tile
for i in range(6):
    t = TILES['slide_02.png'][i]
    add(2, 'Tuning dial', R(t['x'], t['y'], t['x'] + t['w'], t['y'] + t['h']), R(t['x'], t['y'] + t['h'], t['x'] + t['w'], t['y'] + t['h'] + 75), i)
caps3 = [R(164, 1827, 1005, 1878), R(1406, 1827, 2205, 1878), R(2604, 1827, 3407, 1878)]
for i in range(3):
    t = TILES['slide_03.png'][i]
    add(3, 'Rotator', R(t['x'], t['y'], t['x'] + t['w'], t['y'] + t['h']), caps3[i], i)
caps4 = [R(145, 1827, 1241, 1866), R(1347, 1827, 2441, 1877), R(2545, 1827, 3641, 1877)]
for i in range(3):
    t = TILES['slide_04.png'][i]
    add(4, 'Slices', R(t['x'], t['y'], t['x'] + t['w'], t['y'] + t['h']), caps4[i], i)
caps5 = [R(120, 1827, 1819, 1877), R(1920, 1827, 3619, 1866)]
for i in range(2):
    t = TILES['slide_05.png'][i]
    add(5, 'Caption HUD', R(t['x'], t['y'], t['x'] + t['w'], t['y'] + t['h']), caps5[i], i)
add(6, 'PureSignal meter', R(120, 387, 1479, 506), R(120, 648, 1479, 695))
add(6, 'PureSignal meter', R(1941, 394, 3253, 588), R(1941, 781, 3253, 820))
add(6, 'PureSignal meter', R(120, 1278, 1479, 1675), R(120, 1894, 1479, 1943))
add(6, 'PureSignal meter', R(1941, 1294, 3253, 1661), R(1941, 1979, 3253, 2019))
for c in range(3):
    x0 = (120, 1320, 2520)[c]
    add(7, "Where I'm Heard", R(x0, 430, x0 + 1149, 1179), R(x0, 1306, x0 + 1149, 1357))
add(8, 'Lists and tables', R(120, 380, 1063, 891), R(120, 1050, 1063, 1098))
add(8, 'Lists and tables', R(1350, 380, 2293, 891), R(1350, 1047, 2293, 1086))
add(8, 'Lists and tables', R(2580, 380, 3523, 891), R(2580, 1050, 3523, 1097))
add(8, 'Lists and tables', R(120, 1180, 1063, 1691), R(120, 1847, 1063, 1886))
add(8, 'Lists and tables', R(1350, 1180, 2293, 1691), R(1350, 1847, 2293, 1898))
add(9, 'Antenna switch, ATR-1000, Stats', R(120, 380, 1063, 891), R(120, 1047, 1063, 1097))
add(9, 'Antenna switch, ATR-1000, Stats', R(1350, 380, 2350, 891), R(1350, 1047, 2350, 1086))
add(9, 'Antenna switch, ATR-1000, Stats', R(2580, 380, 3523, 779), R(2580, 1047, 3523, 1086))
add(9, 'Antenna switch, ATR-1000, Stats', R(120, 1180, 1063, 1691), R(120, 1849, 1063, 1898))
add(9, 'Antenna switch, ATR-1000, Stats', R(1350, 1180, 2350, 1691), R(1350, 1847, 2350, 1898))
for c, x0 in enumerate((120, 1350, 2580)):
    add(10, 'Favourites, Reminders, Logbook', R(x0, 330, x0 + 940, 1393), R(x0, 1687, x0 + 940, 1738))
sl11 = [(R(120, 380, 1063, 891), R(120, 1047, 1063, 1097)), (R(1350, 380, 2293, 891), R(1350, 1047, 2293, 1086)), (R(2580, 380, 3527, 891), R(2580, 1047, 3527, 1098)),
        (R(120, 1180, 1063, 1691), R(120, 1847, 1063, 1898)), (R(1350, 1180, 2293, 1691), R(1350, 1847, 2293, 1897)), (R(2580, 1180, 3527, 1691), R(2580, 1847, 3527, 1898))]
for c, k in sl11:
    add(11, 'SWR charts and maps', c, k)

# group counters per slide
count = {}
for p in P:
    count[p['slide']] = count.get(p['slide'], 0) + 1
seen = {}
for p in P:
    seen[p['slide']] = seen.get(p['slide'], 0) + 1
    p['n'] = seen[p['slide']]
    p['of'] = count[p['slide']]

slides = {}
def slide_img(n):
    if n not in slides:
        slides[n] = Image.open(os.path.join(S, f'slide_{n:02d}.png')).convert('RGB')
    return slides[n]

def trim(im, thr=30):
    a = np.asarray(im.convert('RGB')).astype(int)
    d = np.abs(a - np.array(BG)).sum(axis=2) > thr
    ys, xs = np.where(d)
    if len(xs) == 0:
        return im
    return im.crop((xs.min(), ys.min(), xs.max() + 1, ys.max() + 1))

def fit(im, mw, mh, upscale=True):
    s = min(mw / im.width, mh / im.height)
    if not upscale:
        s = min(s, 1.0)
    return im.resize((max(1, int(im.width * s)), max(1, int(im.height * s))), Image.LANCZOS)

def centered_text(d, y, text, f, fill, width=W, maxw=980):
    while d.textlength(text, font=f) > maxw and f.size > 20:
        f = font(f.size - 2, 'b' in getattr(f, 'path', '').lower())
    d.text(((width - d.textlength(text, font=f)) / 2, y), text, font=f, fill=fill)

TOTAL = len(P) + 2
def base_canvas(idx, header, subheader, chip=None):
    im = Image.new('RGB', (W, H), BG)
    d = ImageDraw.Draw(im)
    centered_text(d, 80, header, font(78, True), WHITE)
    centered_text(d, 190, subheader, font(46), AMBER)
    if chip:
        f = font(40, True)
        tw = d.textlength(chip, font=f)
        x0 = (W - tw) / 2 - 28
        d.rounded_rectangle((x0, 275, x0 + tw + 56, 340), radius=32, outline=GREEN, width=3)
        d.text((x0 + 28, 281), chip, font=f, fill=GREEN)
    d.text((40, 1815), 'Transmission One SDR', font=font(34, True), fill=GREY)
    tw = d.textlength('40 looks  -  20+ windows', font=font(34))
    d.text((W - 40 - tw, 1815), '40 looks  -  20+ windows', font=font(34), fill=GREY)
    d.rounded_rectangle((40, 1880, W - 40, 1892), radius=6, fill=(52, 52, 58))
    d.rounded_rectangle((40, 1880, 40 + (W - 80) * (idx + 1) / TOTAL, 1892), radius=6, fill=GREEN)
    return im

def ffmpeg(args):
    r = subprocess.run([FF, '-y', '-loglevel', 'error'] + args, capture_output=True, text=True)
    if r.returncode:
        print(r.stderr)
        sys.exit(1)

clips = []
def clip_static(path_png, seconds, name):
    out = os.path.join(WORK, name + '.mp4')
    ffmpeg(['-loop', '1', '-framerate', '30', '-i', path_png, '-t', str(seconds), '-vf', 'format=yuv420p', '-c:v', 'libx264', '-crf', '17', '-r', '30', out])
    clips.append(out)

# intro
im = base_canvas(0, 'Transmission One SDR Software', 'Every window, your way')
d = ImageDraw.Draw(im)
y = 440
for big, small in (('40', 'looks to choose from'), ('20+', 'windows and HUDs'), ('1', 'right-click to change any of them')):
    centered_text(d, y, big, font(210, True), GREEN)
    centered_text(d, y + 235, small, font(52), WHITE)
    y += 395
centered_text(d, 1660, 'Classic stays the default. Your choice is remembered.', font(40), GREY)
centered_text(d, 1715, 'by 68CT080', font(60, True), GREEN)
path = os.path.join(WORK, 'intro.png')
im.save(path)
clip_static(path, 4.5, 'c000')

for idx, p in enumerate(P, start=1):
    sl = slide_img(p['slide'])
    cap = trim(sl.crop(p['cap']))
    animated = p['tile'] is not None
    t = TILES['slide_%02d.png' % p['slide']][p['tile']] if animated else None
    header = p['title']
    sub = 'Right-click the window  >  Look'
    chip = 'Look %d of %d' % (p['n'], p['of'])
    if not animated:
        content = sl.crop(p['content'])
        panel = fit(content, 1000, 1100)
        canvas = base_canvas(idx, header, sub, chip)
        canvas.paste(panel, ((W - panel.width) // 2, 400 + (1100 - panel.height) // 2))
        c = fit(cap, 980, 110)
        canvas.paste(c, ((W - c.width) // 2, 1560 + (110 - c.height) // 2))
        path = os.path.join(WORK, 'p%03d.png' % idx)
        canvas.save(path)
        clip_static(path, 2.8, 'c%03d' % idx)
    else:
        fdir = os.path.join(WORK, 'a%03d' % idx)
        os.makedirs(fdir, exist_ok=True)
        base = sl.crop(p['content'])
        frames = int(round(4.0 * t['fps']))
        tmpl = base_canvas(idx, header, sub, chip)
        c = fit(cap, 980, 110)
        tmpl.paste(c, ((W - c.width) // 2, 1560 + (110 - c.height) // 2))
        for k in range(frames):
            fr = Image.open(os.path.join(S, t['dir'], 'f_%03d.png' % (k % t['count']))).convert('RGBA')
            frame = base.copy()
            fr = fr.resize((t['w'], t['h']), Image.LANCZOS)
            frame.paste(fr, (0, 0), fr)
            panel = fit(frame, 1000, 1100)
            canvas = tmpl.copy()
            canvas.paste(panel, ((W - panel.width) // 2, 400 + (1100 - panel.height) // 2))
            canvas.save(os.path.join(fdir, 'f_%03d.png' % k))
        out = os.path.join(WORK, 'c%03d.mp4' % idx)
        ffmpeg(['-framerate', str(t['fps']), '-i', os.path.join(fdir, 'f_%03d.png'), '-vf', 'fps=30,format=yuv420p', '-c:v', 'libx264', '-crf', '17', '-r', '30', out])
        clips.append(out)
        shutil.rmtree(fdir)
    print('shot', idx, p['slide'], p['n'], flush=True)

# outro
im = base_canvas(TOTAL - 1, 'Make it yours', 'Right-click any window')
d = ImageDraw.Draw(im)
y = 560
for line, col, size in (('Pick a Look.', GREEN, 120), ('Switch back any time.', WHITE, 70), ('Classic stays the default.', WHITE, 70), ('Your choice is remembered', WHITE, 70), ('for every window.', WHITE, 70)):
    centered_text(d, y, line, font(size, True), col)
    y += size + 70
centered_text(d, 1480, 'Transmission One SDR Software', font(72, True), GREEN)
centered_text(d, 1600, 'by 68CT080', font(56, True), WHITE)
path = os.path.join(WORK, 'outro.png')
im.save(path)
clip_static(path, 5.0, 'c999')

lst = os.path.join(WORK, 'list.txt')
with open(lst, 'w') as f:
    for c in clips:
        f.write("file '%s'\n" % c.replace('\\', '/'))
if not MUSIC:
    ffmpeg(['-f', 'concat', '-safe', '0', '-i', lst, '-c', 'copy', '-movflags', '+faststart', OUT])
else:
    silent = os.path.join(WORK, 'silent.mp4')
    ffmpeg(['-f', 'concat', '-safe', '0', '-i', lst, '-c', 'copy', silent])
    probe = subprocess.run([FF, '-hide_banner', '-i', silent], capture_output=True, text=True).stderr
    h, m, sec = re.search(r'Duration: (\d+):(\d+):([\d.]+)', probe).groups()
    length = round(int(h) * 3600 + int(m) * 60 + float(sec), 2)
    ffmpeg(['-i', silent, '-i', MUSIC, '-filter_complex',
            '[1:a]atrim=0:%s,asetpts=PTS-STARTPTS,loudnorm=I=-16:TP=-1.5:LRA=11,afade=t=in:st=0:d=1,afade=t=out:st=%s:d=3[a]' % (length, round(length - 3, 2)),
            '-map', '0:v', '-map', '[a]', '-c:v', 'copy', '-c:a', 'aac', '-ar', '48000', '-b:a', '192k', '-shortest', '-movflags', '+faststart', OUT])
shutil.rmtree(WORK, ignore_errors=True)
print('done', OUT, os.path.getsize(OUT) / 1e6, 'MB')
