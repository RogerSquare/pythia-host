#!/usr/bin/env python3
"""Draws Pythia Host's icons: the program's, the web console's and the built-in tray's.

The mark is the one on Pythia's Vision Pro icon, from the same numbers (that repository's
tools/make-icon.py, the 'vapour' look): three wisps of vapour rising to a single point, as lit
glass on a sea ground, teal into deep blue. The owner chose it on 2026-12-27 from four concepts
for "a more vision os looking icon ... better color selection"; before that it was gold on black
inside a thin ring. Here the ground is a square with rounded corners, as Windows icons are, where
the headset crops it round. Small sizes thicken the wisps, make the outer two more solid and
leave out the line of light along them, so that the mark still reads at 16 pixels.

    python scripts/fork/make-icons.py            # writes every file listed in main() below

The three state icons of the built-in tray carry a small badge: green while a device is
streaming, grey while a session is paused, red while the PC is locked.

Needs Pillow. Re-run after changing the drawing; the results are committed.
"""
import math
import os

from PIL import Image, ImageChops, ImageDraw, ImageFilter

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
WEB = os.path.join(ROOT, 'src_assets', 'common', 'assets', 'web', 'public', 'images')

# The ground, from its top left to its bottom right, and two lights on it: one above, one deep below.
SEA = ((0.00, (60, 214, 200)), (0.45, (28, 142, 214)), (1.00, (24, 62, 156)))
SEA_ANGLE = 70            # degrees: 90 runs straight down, 0 straight across
SEA_LIGHT = ((0.5, 0.2), (0.7, 0.55), (190, 255, 240), 0.45)    # centre, reach, colour, strength
SEA_DEEP = ((0.5, 1.0), (0.9, 0.5), (16, 30, 110), 0.55)
# The wisps, lit from above: top colour, foot colour, how solid, and the light along their middle.
OUTER_GLASS = ((236, 255, 252), (150, 226, 255), 0.62, 0.35)
CENTRE_GLASS = ((255, 255, 255), (214, 244, 255), 0.94, 0.60)
CORNER = 0.225            # the rounded corners, as a share of the side
EDGE = (14, 30, 96)       # round a badge, so that it stands clear of the mark
BADGES = {'playing': (70, 200, 130), 'pausing': (170, 176, 190), 'locked': (236, 84, 84)}

# The drawing, in a 1024 box. Each wisp is one cubic curve: start, two control points, end.
STROKE = 58
SCALE = 1.12
ORIGIN = (512, 532)
LEFT = ((392, 770), (312, 660), (472, 580), (392, 470))
CENTRE = ((512, 800), (422, 660), (602, 540), (512, 400))
RIGHT = ((632, 770), (552, 660), (712, 580), (632, 470))
DOT = ((512, 282), 46)

ICO_SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)


def look(size):
    """How the mark is drawn at a size: how much larger and thicker, how solid the outer wisps, and whether lit along the middle."""
    if size <= 24:
        return {'scale': 1.30, 'stroke': 1.30, 'outer': 0.86, 'ridge': False}
    if size <= 48:
        return {'scale': 1.20, 'stroke': 1.22, 'outer': 0.80, 'ridge': False}
    if size <= 64:
        return {'scale': 1.08, 'stroke': 1.12, 'outer': 0.72, 'ridge': True}
    return {'scale': 1.0, 'stroke': 1.0, 'outer': OUTER_GLASS[2], 'ridge': True}


def place(point, grow):
    scale = SCALE * grow
    return (point[0] - ORIGIN[0]) * scale + 512, (point[1] - ORIGIN[1]) * scale + 512


def mix(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


def ramp(stops, t):
    t = min(1.0, max(0.0, t))
    for (p0, c0), (p1, c1) in zip(stops, stops[1:]):
        if t <= p1:
            return mix(c0, c1, (t - p0) / (p1 - p0))
    return stops[-1][1]


def straight(stops, angle, work):
    """A gradient straight across the square: 90 runs top to bottom."""
    small = 128
    img = Image.new('RGB', (small, small))
    px = img.load()
    ca, sa = math.cos(math.radians(angle)), math.sin(math.radians(angle))
    span = abs(ca) + abs(sa)
    for y in range(small):
        for x in range(small):
            t = ((x / (small - 1) - 0.5) * ca + (y / (small - 1) - 0.5) * sa) / span + 0.5
            px[x, y] = tuple(round(v) for v in ramp(stops, t))
    return img.resize((work, work), Image.BICUBIC)


def soft_light(centre, reach, colour, strength, work):
    """A soft round light as a clear layer: full at its centre, gone at its reach."""
    small = 128
    alpha = Image.new('L', (small, small))
    px = alpha.load()
    for y in range(small):
        for x in range(small):
            d = math.hypot((x / small - centre[0]) / reach[0], (y / small - centre[1]) / reach[1])
            t = max(0.0, 1.0 - d)
            px[x, y] = round(255 * strength * t * t * (3 - 2 * t))
    layer = Image.new('RGBA', (work, work), colour + (255,))
    layer.putalpha(alpha.resize((work, work), Image.BICUBIC))
    return layer


def wisps(curves, dot, work, grow, thick, width=1.0):
    """The given wisps as a mask. Stamped as overlapping discs, for round ends and no notches."""
    unit = work / 1024.0
    img = Image.new('L', (work, work), 0)
    pen = ImageDraw.Draw(img)
    r = STROKE / 2 * SCALE * grow * thick * width * unit
    for curve in curves:
        (x0, y0), (x1, y1), (x2, y2), (x3, y3) = [place(p, grow) for p in curve]
        steps = 600
        for i in range(steps + 1):
            t = i / steps
            a, b, c, d = (1 - t) ** 3, 3 * (1 - t) ** 2 * t, 3 * (1 - t) * t ** 2, t ** 3
            x = (a * x0 + b * x1 + c * x2 + d * x3) * unit
            y = (a * y0 + b * y1 + c * y2 + d * y3) * unit
            pen.ellipse((x - r, y - r, x + r, y + r), fill=255)
    if dot:
        (cx, cy), rr = place(dot[0], grow), dot[1] * SCALE * grow * min(thick, 1.5) * width * unit
        pen.ellipse((cx * unit - rr, cy * unit - rr, cx * unit + rr, cy * unit + rr), fill=255)
    return img


def glass(curves, dot, kind, solid, ridge, work, grow, thick):
    top, foot, _, line = kind
    mask = wisps(curves, dot, work, grow, thick)
    layer = straight(((0, top), (1, foot)), 90, work).convert('RGBA')
    layer.putalpha(mask.point(lambda v: round(v * solid)))
    if ridge:
        core = wisps(curves, dot, work, grow, thick, width=0.30).filter(ImageFilter.GaussianBlur(work * 0.010))
        core = ImageChops.multiply(core, mask).point(lambda v: round(v * line))
        light = Image.new('RGBA', (work, work), (255, 255, 255, 255))
        light.putalpha(core)
        layer.alpha_composite(light)
    return layer


def draw(size, badge=None, plate=True):
    """The icon at one size. Drawn large and shrunk, for smooth edges."""
    over = 8 if size <= 64 else 4 if size <= 256 else 2
    work = size * over
    how = look(size)
    img = Image.new('RGBA', (work, work), (0, 0, 0, 0))
    if plate:
        ground = straight(SEA, SEA_ANGLE, work).convert('RGBA')
        ground.alpha_composite(soft_light(*SEA_LIGHT, work))
        ground.alpha_composite(soft_light(*SEA_DEEP, work))
        shape = Image.new('L', (work, work), 0)
        ImageDraw.Draw(shape).rounded_rectangle((0, 0, work - 1, work - 1), radius=work * CORNER, fill=255)
        ground.putalpha(shape)
        img = ground
    grow, thick = how['scale'], how['stroke']
    img.alpha_composite(glass((LEFT, RIGHT), None, OUTER_GLASS, how['outer'], how['ridge'], work, grow, thick))
    img.alpha_composite(glass((CENTRE,), DOT, CENTRE_GLASS, CENTRE_GLASS[2] if how['ridge'] else 1.0, how['ridge'], work, grow, thick))
    if badge:
        # Bottom right, with a deep edge so it stands clear of the mark.
        pen = ImageDraw.Draw(img)
        radius = work * (0.21 if size <= 32 else 0.17)
        centre = work - radius - work * 0.02
        edge = radius * 1.28
        pen.ellipse((centre - edge, centre - edge, centre + edge, centre + edge), fill=EDGE + (255,))
        pen.ellipse((centre - radius, centre - radius, centre + radius, centre + radius), fill=BADGES[badge] + (255,))
    return img.resize((size, size), Image.LANCZOS)


def ico(path, badge=None):
    images = [draw(size, badge) for size in ICO_SIZES]
    largest = images[-1]
    largest.save(path, format='ICO', sizes=[(s, s) for s in ICO_SIZES], append_images=images[:-1])


def svg(path, badge=None, plate=True):
    """The same drawing as a vector file, at the full-size look."""
    def d(curve):
        (x0, y0), (x1, y1), (x2, y2), (x3, y3) = [place(p, 1.0) for p in curve]
        return f'M{x0:.1f} {y0:.1f}C{x1:.1f} {y1:.1f} {x2:.1f} {y2:.1f} {x3:.1f} {y3:.1f}'

    def rgb(colour):
        return '#%02x%02x%02x' % tuple(round(v) for v in colour)

    def light(name, spec):
        (cx, cy), (rx, ry), colour, strength = spec
        return (f'<radialGradient id="{name}" cx="0.5" cy="0.5" r="0.5">'
                f'<stop offset="0" stop-color="{rgb(colour)}" stop-opacity="{strength}"/>'
                f'<stop offset="0.5" stop-color="{rgb(colour)}" stop-opacity="{strength / 2:.3f}"/>'
                f'<stop offset="1" stop-color="{rgb(colour)}" stop-opacity="0"/></radialGradient>',
                f'<ellipse cx="{cx * 1024:.1f}" cy="{cy * 1024:.1f}" rx="{rx * 1024:.1f}" ry="{ry * 1024:.1f}" fill="url(#{name})"/>')

    ca, sa = math.cos(math.radians(SEA_ANGLE)), math.sin(math.radians(SEA_ANGLE))
    half = (abs(ca) + abs(sa)) / 2 * 1024
    stops = ''.join(f'<stop offset="{p}" stop-color="{rgb(c)}"/>' for p, c in SEA)
    lit, deep = light('lit', SEA_LIGHT), light('deep', SEA_DEEP)
    (cx, cy), r = place(DOT[0], 1.0), DOT[1] * SCALE
    parts = ['<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 1024">', '<defs>',
             f'<linearGradient id="sea" gradientUnits="userSpaceOnUse" x1="{512 - ca * half:.1f}" y1="{512 - sa * half:.1f}" x2="{512 + ca * half:.1f}" y2="{512 + sa * half:.1f}">{stops}</linearGradient>',
             lit[0], deep[0],
             f'<linearGradient id="outer" gradientUnits="userSpaceOnUse" x1="0" y1="0" x2="0" y2="1024"><stop offset="0" stop-color="{rgb(OUTER_GLASS[0])}"/><stop offset="1" stop-color="{rgb(OUTER_GLASS[1])}"/></linearGradient>',
             f'<linearGradient id="centre" gradientUnits="userSpaceOnUse" x1="0" y1="0" x2="0" y2="1024"><stop offset="0" stop-color="{rgb(CENTRE_GLASS[0])}"/><stop offset="1" stop-color="{rgb(CENTRE_GLASS[1])}"/></linearGradient>',
             f'<clipPath id="plate"><rect width="1024" height="1024" rx="{1024 * CORNER:.1f}"/></clipPath>', '</defs>']
    if plate:
        parts.append(f'<g clip-path="url(#plate)"><rect width="1024" height="1024" fill="url(#sea)"/>{lit[1]}{deep[1]}</g>')
    width = STROKE * SCALE
    parts.append(f'<g fill="none" stroke="url(#outer)" stroke-width="{width:.1f}" stroke-linecap="round" opacity="{OUTER_GLASS[2]}">')
    parts.extend(f'<path d="{d(curve)}"/>' for curve in (LEFT, RIGHT))
    parts.append('</g>')
    parts.append(f'<g opacity="{CENTRE_GLASS[2]}"><path d="{d(CENTRE)}" fill="none" stroke="url(#centre)" stroke-width="{width:.1f}" stroke-linecap="round"/>'
                 f'<circle cx="{cx:.1f}" cy="{cy:.1f}" r="{r:.1f}" fill="url(#centre)"/></g>')
    if badge:
        parts.append(f'<circle cx="830" cy="830" r="222" fill="{rgb(EDGE)}"/><circle cx="830" cy="830" r="174" fill="{rgb(BADGES[badge])}"/>')
    parts.append('</svg>')
    with open(path, 'w', encoding='utf-8', newline='\n') as out:
        out.write('\n'.join(parts) + '\n')


def main():
    os.makedirs(WEB, exist_ok=True)
    # The program and the installer.
    ico(os.path.join(ROOT, 'pythia-host.ico'))
    draw(1024).save(os.path.join(ROOT, 'pythia-host.png'))
    svg(os.path.join(ROOT, 'pythia-host.svg'))
    # The web console: its tab icon and the mark beside its name.
    ico(os.path.join(WEB, 'pythia-host.ico'))
    draw(16).save(os.path.join(WEB, 'logo-pythia-host-16.png'))
    draw(90).save(os.path.join(WEB, 'logo-pythia-host-45.png'))     # shown 45 high, drawn at twice that
    svg(os.path.join(WEB, 'logo-pythia-host.svg'))
    # The built-in tray's three states.
    for state in BADGES:
        ico(os.path.join(WEB, f'pythia-host-{state}.ico'), state)
        draw(16, state).save(os.path.join(WEB, f'pythia-host-{state}-16.png'))
        draw(90, state).save(os.path.join(WEB, f'pythia-host-{state}-45.png'))
        draw(1024, state).save(os.path.join(WEB, f'pythia-host-{state}.png'))
        svg(os.path.join(WEB, f'pythia-host-{state}.svg'), state)
    print('icons written')


if __name__ == '__main__':
    main()
