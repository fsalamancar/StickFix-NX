"""Builds the StickFix NX logo, README banner and the 256x256 homebrew icon.

Usage (macOS, needs Google Chrome and ImageMagick):
    python3 assets/build_assets.py
Outputs: assets/logo.svg, assets/banner.svg, assets/logo.png, assets/banner.png, icon.jpg
"""
import subprocess
from pathlib import Path

ASSETS = Path(__file__).resolve().parent
ROOT = ASSETS.parent
CHROME = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"

CYAN = "#2EE6D6"
PINK = "#FF3D7F"
GREEN = "#3BF59B"

DEFS = f"""
  <defs>
    <linearGradient id="bg" x1="0" y1="0" x2="1" y2="1">
      <stop offset="0" stop-color="#0B1020"/>
      <stop offset="1" stop-color="#1D1145"/>
    </linearGradient>
    <radialGradient id="glow" cx="0.5" cy="0.5" r="0.5">
      <stop offset="0" stop-color="{CYAN}" stop-opacity="0.28"/>
      <stop offset="1" stop-color="{CYAN}" stop-opacity="0"/>
    </radialGradient>
    <radialGradient id="well" cx="0.5" cy="0.42" r="0.6">
      <stop offset="0" stop-color="#1B2346"/>
      <stop offset="1" stop-color="#0A0E1D"/>
    </radialGradient>
    <radialGradient id="cap" cx="0.36" cy="0.3" r="0.8">
      <stop offset="0" stop-color="#5A67A8"/>
      <stop offset="0.55" stop-color="#2A3266"/>
      <stop offset="1" stop-color="#151A38"/>
    </radialGradient>
    <radialGradient id="capTop" cx="0.5" cy="0.65" r="0.6">
      <stop offset="0" stop-color="#3A4688"/>
      <stop offset="1" stop-color="#1A2048"/>
    </radialGradient>
    <linearGradient id="badge" x1="0" y1="0" x2="1" y2="1">
      <stop offset="0" stop-color="{CYAN}"/>
      <stop offset="1" stop-color="{GREEN}"/>
    </linearGradient>
    <linearGradient id="nx" x1="0" y1="0" x2="1" y2="0">
      <stop offset="0" stop-color="{CYAN}"/>
      <stop offset="1" stop-color="{GREEN}"/>
    </linearGradient>
    <filter id="soft" x="-50%" y="-50%" width="200%" height="200%">
      <feGaussianBlur stdDeviation="6" result="b"/>
      <feMerge><feMergeNode in="b"/><feMergeNode in="SourceGraphic"/></feMerge>
    </filter>
    <filter id="shadow" x="-50%" y="-50%" width="200%" height="200%">
      <feDropShadow dx="0" dy="10" stdDeviation="12" flood-color="#000" flood-opacity="0.55"/>
    </filter>
  </defs>"""

# Stick artwork in a 512x512 box (no background).
ART = f"""
  <circle cx="256" cy="256" r="210" fill="url(#glow)"/>
  <circle cx="256" cy="256" r="172" fill="#10162C" stroke="#2C365E" stroke-width="6"/>
  <circle cx="256" cy="256" r="150" fill="url(#well)"/>
  <g stroke="{CYAN}" stroke-opacity="0.22" stroke-width="2">
    <line x1="256" y1="118" x2="256" y2="394"/>
    <line x1="118" y1="256" x2="394" y2="256"/>
  </g>
  <circle cx="256" cy="256" r="92" fill="{CYAN}" fill-opacity="0.07"/>
  <circle cx="256" cy="256" r="92" fill="none" stroke="{CYAN}" stroke-width="6"
          stroke-dasharray="16 11" stroke-linecap="round" filter="url(#soft)"/>
  <!-- drift ghost: where the worn stick wanted to go -->
  <circle cx="256" cy="348" r="44" fill="{PINK}" fill-opacity="0.16" stroke="{PINK}"
          stroke-width="4" stroke-dasharray="7 7" stroke-opacity="0.9"/>
  <g stroke="{PINK}" stroke-width="5" stroke-linecap="round" fill="none" stroke-opacity="0.85">
    <path d="M256 378 L256 328"/>
    <path d="M243 341 L256 328 L269 341"/>
  </g>
  <!-- the stick cap, back in the center -->
  <g filter="url(#shadow)">
    <circle cx="256" cy="256" r="58" fill="url(#cap)" stroke="#7C8BD6" stroke-width="3"/>
    <circle cx="256" cy="256" r="44" fill="url(#capTop)"/>
    <circle cx="256" cy="256" r="51" fill="none" stroke="#8D9BE0" stroke-opacity="0.35"
            stroke-width="3" stroke-dasharray="3 6"/>
  </g>
  <circle cx="256" cy="256" r="5" fill="{CYAN}"/>
  <!-- fixed badge -->
  <g filter="url(#shadow)">
    <circle cx="372" cy="372" r="50" fill="url(#badge)"/>
    <path d="M350 373 L366 389 L396 357" fill="none" stroke="#0B1020" stroke-width="11"
          stroke-linecap="round" stroke-linejoin="round"/>
  </g>"""


def logo_svg(rounded: bool) -> str:
    rx = 104 if rounded else 0
    return f"""<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512" viewBox="0 0 512 512">{DEFS}
  <rect width="512" height="512" rx="{rx}" fill="url(#bg)"/>{ART}
</svg>
"""


def banner_svg() -> str:
    font = "'SF Pro Display','Helvetica Neue',Helvetica,Arial,sans-serif"
    chips = ["Measures drift", "Raises the dead zone", "Full backup + restore"]
    chip_svg, x = [], 470
    for label in chips:
        w = 22 + 11.2 * len(label)
        chip_svg.append(
            f'<rect x="{x}" y="292" width="{w:.0f}" height="44" rx="22" fill="{CYAN}" fill-opacity="0.08" '
            f'stroke="{CYAN}" stroke-opacity="0.55" stroke-width="2"/>'
            f'<text x="{x + w / 2:.0f}" y="321" text-anchor="middle" font-family="{font}" font-size="20" '
            f'font-weight="600" fill="#CFE9F2">{label}</text>')
        x += w + 16
    return f"""<svg xmlns="http://www.w3.org/2000/svg" width="1280" height="420" viewBox="0 0 1280 420">{DEFS}
  <clipPath id="card"><rect width="1280" height="420" rx="32"/></clipPath>
  <rect width="1280" height="420" rx="32" fill="url(#bg)"/>
  <circle cx="1180" cy="40" r="260" fill="url(#glow)" opacity="0.6" clip-path="url(#card)"/>
  <g transform="translate(40 34) scale(0.68)">{ART}
  </g>
  <text x="466" y="176" font-family="{font}" font-size="104" font-weight="800" fill="#FFFFFF"
        letter-spacing="-2">StickFix <tspan fill="url(#nx)">NX</tspan></text>
  <text x="470" y="240" font-family="{font}" font-size="27" font-weight="500" fill="#A9B4D8">
    Measure and fix Joy-Con stick drift, right on your Switch.</text>
  {''.join(chip_svg)}
</svg>
"""


def render(svg: Path, png: Path, w: int, h: int, scale: int = 2) -> None:
    subprocess.run([CHROME, "--headless=new", "--disable-gpu", "--hide-scrollbars",
                    f"--force-device-scale-factor={scale}", "--default-background-color=00000000",
                    f"--window-size={w},{h}", f"--screenshot={png}", svg.as_uri()],
                   check=True, capture_output=True)


def main() -> None:
    (ASSETS / "logo.svg").write_text(logo_svg(rounded=True))
    (ASSETS / "banner.svg").write_text(banner_svg())
    square = ASSETS / "_icon_square.svg"
    square.write_text(logo_svg(rounded=False))
    render(ASSETS / "logo.svg", ASSETS / "logo.png", 512, 512)
    render(ASSETS / "banner.svg", ASSETS / "banner.png", 1280, 420)
    tmp = ASSETS / "_icon_square.png"
    render(square, tmp, 512, 512)
    subprocess.run(["magick", str(tmp), "-resize", "256x256", "-quality", "95",
                    "-background", "#0B1020", "-flatten", str(ROOT / "icon.jpg")], check=True)
    for p in (square, tmp):
        p.unlink()
    print("wrote logo.svg/png, banner.svg/png, icon.jpg")


if __name__ == "__main__":
    main()
