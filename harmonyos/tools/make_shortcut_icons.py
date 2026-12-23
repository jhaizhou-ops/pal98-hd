"""画图标长按菜单的四个小图标，规格照 HarmonyOS 自带的菜单图标：
没有底色，单色细线，圆头。桌面会把透明底的图标放大约 1.28 倍、裁成圆形，再垫一层淡圆底
（华为自己的备忘录、相机也这样），所以图形只画在中间：24 格里约占 11.8 格，线宽 0.85。
浅色模式用黑线（resources/base），深色模式用白线（resources/dark）。

    python harmonyos/tools/make_shortcut_icons.py
"""
import math
import os
from PIL import Image, ImageDraw

SIZE, SS, GRID, W, FIT = 192, 8, 24.0, 0.85, 0.765
U = SIZE * SS / GRID
RES = os.path.join(os.path.dirname(__file__), '..', 'entry', 'src', 'main', 'resources')


class Pen:
    def __init__(self):
        self.mask = Image.new('L', (SIZE * SS, SIZE * SS), 0)
        self.d = ImageDraw.Draw(self.mask)

    def line(self, *pts):
        p = [((12 + (x - 12) * FIT) * U, (12 + (y - 12) * FIT) * U) for x, y in pts]
        self.d.line(p, fill=255, width=round(W * U))
        r = W * U / 2
        for x, y in p:
            self.d.ellipse((x - r, y - r, x + r, y + r), fill=255)

    def arc(self, cx, cy, r, a0, a1):
        n = max(8, int(abs(a1 - a0) / 2))
        self.line(*[(cx + r * math.cos(math.radians(a0 + (a1 - a0) * i / n)),
                     cy + r * math.sin(math.radians(a0 + (a1 - a0) * i / n))) for i in range(n + 1)])


def tray(p):
    p.line((4.9, 14.6), (4.9, 17.3))
    p.arc(6.9, 17.3, 2.0, 180, 90)
    p.line((6.9, 19.3), (17.1, 19.3))
    p.arc(17.1, 17.3, 2.0, 90, 0)
    p.line((19.1, 17.3), (19.1, 14.6))


def resume(p):
    p.arc(12, 12, 7.7, 0, 360)
    p.line((10.2, 8.9), (15.2, 12), (10.2, 15.1), (10.2, 8.9))


def export(p):
    tray(p)
    p.line((12, 15.1), (12, 4.9))
    p.line((8.3, 8.6), (12, 4.9), (15.7, 8.6))


def import_(p):
    tray(p)
    p.line((12, 4.9), (12, 15.1))
    p.line((8.3, 11.4), (12, 15.1), (15.7, 11.4))


def swap(p):
    p.line((4.9, 9.0), (19.1, 9.0))
    p.line((15.6, 5.5), (19.1, 9.0))
    p.line((19.1, 15.0), (4.9, 15.0))
    p.line((8.4, 18.5), (4.9, 15.0))


for name, draw in (('continue', resume), ('export', export), ('import', import_), ('reimport', swap)):
    pen = Pen()
    draw(pen)
    mask = pen.mask.resize((SIZE, SIZE), Image.LANCZOS)
    for folder, color in (('base', 0), ('dark', 255)):
        out = os.path.join(RES, folder, 'media')
        os.makedirs(out, exist_ok=True)
        im = Image.new('RGBA', (SIZE, SIZE), (color, color, color, 0))
        im.putalpha(mask.point(lambda v: round(v * 0.95)))
        im.save(os.path.join(out, f'shortcut_{name}.png'))
