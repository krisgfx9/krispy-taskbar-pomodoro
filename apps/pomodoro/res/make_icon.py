"""Draws res/app.ico for Pomodoro in BatteryHub's style: a white timer ring with a red arc for the time left and a small
tomato leaf on top, on the same dark slate tile with a pale border as the other Krispy apps. Needs Python 3 and Pillow.
Each size is drawn 8x larger and scaled down for smooth edges; Pillow stores every size as PNG (a small exe).
"""
import os
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
SIZES = [16, 20, 24, 32, 40, 48, 64, 256]
SUPER = 8
PLATE, BORDER, WHITE = (36, 45, 60, 255), (143, 157, 180, 255), (255, 255, 255, 255)
RED, GREEN = (239, 83, 80, 255), (102, 187, 106, 255)


def plate(n):
    """BatteryHub's tile (apps/batteryhub/res/make_icon.py): dark slate, rounded, a pale border."""
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    m = round(n * 0.032)
    ImageDraw.Draw(img).rounded_rectangle((m, m, n - m - 1, n - m - 1), radius=round(n * 0.21), fill=PLATE,
                                          outline=BORDER, width=max(1, round(n * 0.045)))
    return img


def draw(size):
    n = size * SUPER
    img = plate(n)
    d = ImageDraw.Draw(img)
    u = n / 32.0
    cx, cy, r, w = 16 * u, 17.4 * u, 9.6 * u, 3.0 * u
    box = [cx - r, cy - r, cx + r, cy + r]
    d.ellipse(box, outline=WHITE, width=round(w))                       # the dial
    d.arc(box, start=-90, end=150, fill=RED, width=round(w))            # time left, from 12 o'clock
    d.line([(cx, cy), (cx, cy - r * 0.55)], fill=WHITE, width=round(2.2 * u))  # the hand
    d.ellipse([cx - 1.9 * u, cy - 1.9 * u, cx + 1.9 * u, cy + 1.9 * u], fill=WHITE)
    # the tomato's leaf above the dial
    d.ellipse([11.0 * u, 3.6 * u, 16.4 * u, 6.8 * u], fill=GREEN)
    d.ellipse([15.6 * u, 3.6 * u, 21.0 * u, 6.8 * u], fill=GREEN)
    return img.resize((size, size), Image.LANCZOS)


def main():
    frames = [draw(s) for s in SIZES]
    frames[-1].save(os.path.join(HERE, "app.ico"), format="ICO", sizes=[(s, s) for s in SIZES], append_images=frames[:-1])
    print("wrote app.ico")


if __name__ == "__main__":
    main()
