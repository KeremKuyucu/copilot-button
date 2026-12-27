"""Logoyu ve tanıtım görselini üretir (Chrome ve Pillow gerekir).

    python scripts/build-images.py

resources/logo.ico, installer/logo.bmp ve build/store/site.jpg dosyalarını yazar.
Görseldeki hareketler include/Config.hpp içindeki varsayılanlardan okunur.
"""
import pathlib
import re
import subprocess
import tempfile

from PIL import Image

ROOT = pathlib.Path(__file__).resolve().parent.parent
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"

# Bas, bas, basılı tut
GLYPH = """<circle cx="60" cy="114" r="20"/><circle cx="112" cy="114" r="20"/>
<rect x="146" y="94" width="70" height="40" rx="20"/>"""
# 16-24 piksel: 16'lık ızgaraya oturan sade hali
GLYPH_SMALL = """<rect x="32" y="80" width="64" height="64" rx="32"/>
<rect x="112" y="80" width="112" height="64" rx="32"/>"""

ACTIONS = {
    "MicMute": ("Mute microphone", '<path d="M12 3a3 3 0 0 0-3 3v5a3 3 0 0 0 6 0V6a3 3 0 0 0-3-3zM6 11a6 6 0 0 0 12 0M12 17v4M4 3l16 18"/>'),
    "PlayPause": ("Play / pause", '<path d="M4 5l9 7-9 7zM16 5v14M20 5v14"/>'),
    "NextTrack": ("Next track", '<path d="M5 5l11 7-11 7zM19 5v14"/>'),
    "PinWindow": ("Pin window", '<path d="M9 3h6l-1 7 4 4H6l4-4zM12 14v7"/>'),
    "CustomApp": ("Open an app", '<path d="M4 4h16v16H4zM4 9h16"/>'),
}


def logo(small=False):
    side, face, radius = (256, 224, 56) if small else (248, 220, 58)
    edge = 256 - side
    return f"""<svg class="logo" xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256"><defs>
<linearGradient id="top" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#2FE3F0"/><stop offset="1" stop-color="#1F6BFF"/></linearGradient>
<linearGradient id="side"><stop offset="0" stop-color="#0B7F9E"/><stop offset="1" stop-color="#123C9C"/></linearGradient></defs>
<rect x="{edge}" y="32" width="{side - edge}" height="{side - 32}" rx="{radius}" fill="url(#side)"/>
<rect x="{edge}" y="{edge}" width="{side - edge}" height="{face - edge}" rx="{radius}" fill="url(#top)"/>
<g fill="#fff">{GLYPH_SMALL if small else GLYPH}</g></svg>"""


def render(html, width, height):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        tmp = pathlib.Path(tmp)
        (tmp / "page.html").write_text("<!doctype html><meta charset=utf-8>" + html, "utf-8")
        subprocess.run([
            CHROME, "--headless=new", "--hide-scrollbars", "--default-background-color=00000000",
            f"--window-size={width},{height}", f"--user-data-dir={tmp / 'profile'}",
            f"--screenshot={tmp / 'shot.png'}", (tmp / "page.html").as_uri(),
        ], check=True, capture_output=True, timeout=60)
        return Image.open(tmp / "shot.png").convert("RGBA").copy()


def render_logo(small=False):
    return render(f"<style>body{{margin:0}}.logo{{display:block;width:1024px}}</style>{logo(small)}", 1024, 1024)


def gestures():
    config = (ROOT / "include/Config.hpp").read_text("utf-8")
    rows = []
    for i, name in enumerate(("action1", "action2", "action3", "action4", "holdAction")):
        action = re.search(rf"\b{name}\s*=\s*Action::(\w+)", config)[1]
        label, icon = ACTIONS[action]
        taps = '<b class="hold"></b>' if name == "holdAction" else "<b></b>" * (i + 1)
        rows.append(f'<li><div>{taps}</div><svg viewBox="0 0 24 24">{icon}</svg>{label}</li>')
    return "".join(rows)


def site():
    # Kartlar kenarları kırpar: içerik x=230-1690 arasında kalmalı
    return f"""<style>
*{{margin:0;padding:0;box-sizing:border-box}}
body{{width:1920px;height:1080px;position:relative;overflow:hidden;font-family:"Segoe UI";color:#fff;
  background:radial-gradient(circle at 26% 42%,#12608A,#0B2F5C 42%,#070F22 88%)}}
.logo{{position:absolute;left:320px;top:255px;width:360px;filter:drop-shadow(0 34px 60px #0009)}}
h1{{position:absolute;left:180px;top:690px;width:640px;text-align:center;font:900 78px/1 "Segoe UI Black";letter-spacing:-.03em}}
/* MicOverlay.cpp ile aynı ölçü ve renkler */
.overlay{{position:absolute;left:960px;top:195px;height:74px;padding:0 30px;display:flex;align-items:center;gap:20px;border-radius:12px;
  background:#0E131F;border:2px solid #EF4444;color:#FCA5A5;font-size:29px;font-weight:700;box-shadow:0 18px 40px #0008}}
.overlay i{{width:27px;height:27px;border-radius:50%;background:#EF4444}}
ul{{position:absolute;left:960px;top:305px;width:700px;display:grid;gap:18px;list-style:none}}
li{{height:100px;padding-left:36px;display:flex;align-items:center;border-radius:26px;font-size:38px;font-weight:600;
  background:#0A1426cc;box-shadow:0 0 0 1.5px #7DE7F533,0 18px 40px #0006}}
li div{{width:150px;display:flex;gap:10px}}
li b{{width:20px;height:20px;border-radius:10px;background:#36E0F0;box-shadow:0 0 16px #36E0F0}}
li b.hold{{width:110px}}
li svg{{width:44px;margin-right:32px;fill:none;stroke:#fff;stroke-width:1.8;stroke-linejoin:round;stroke-linecap:round}}
</style>{logo()}<h1>Copilot Button</h1><div class="overlay"><i></i>MICROPHONE MUTED</div><ul>{gestures()}</ul>"""


def main():
    big, small = render_logo(), render_logo(small=True)
    icons = [(small if s <= 24 else big).resize((s, s), Image.LANCZOS) for s in (16, 24, 32, 48, 64, 128, 256)]
    icons[-1].save(ROOT / "resources/logo.ico", sizes=[i.size for i in icons], append_images=icons[:-1])

    wizard = Image.new("RGBA", (138, 138), "white")
    wizard.alpha_composite(big.resize((138, 138), Image.LANCZOS))
    wizard.convert("RGB").save(ROOT / "installer/logo.bmp")

    out = ROOT / "build/store/site.jpg"
    out.parent.mkdir(parents=True, exist_ok=True)
    render(site(), 1920, 1080).convert("RGB").save(out, quality=92, optimize=True)
    print("hazır:", out)


if __name__ == "__main__":
    main()
