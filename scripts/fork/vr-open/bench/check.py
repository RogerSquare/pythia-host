"""Does what the headset does with encode_bench's video, and measures how much of the picture survives.

  python check.py picture                 draws the test picture (picture.rgba)
  python check.py measure <run> [<run>]   decodes run.bin, unsqueezes it with run.json, compares with the picture

The unsqueezing is the same sum as ALVR's headset shader (graphics/resources/stream.wgsl).
PSNR: higher is closer to the picture; above about 35 dB is hard to tell apart.
"""
import concurrent.futures
import glob
import json
import pathlib
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = pathlib.Path(__file__).parent
# The one first on the path is too old to read AV1.
FFMPEG = glob.glob(str(pathlib.Path.home() / "AppData/Local/Microsoft/WinGet/Packages/yt-dlp.FFmpeg*/ffmpeg*/bin/ffmpeg.exe"))[0]
EYE = (2560, 2400)
ROOM = 512  # how far the picture slides during a run
SIZE = (EYE[0] + ROOM, EYE[1])


def picture():
    """Detail everywhere: text, thin lines and colour, over a soft background, so a loss shows wherever it is."""
    w, h = SIZE
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    base = np.stack([60 + 90 * x / w, 70 + 80 * y / h, 120 + 70 * np.sin(x / 260) * np.cos(y / 210)], -1)
    img = Image.fromarray(base.clip(0, 255).astype(np.uint8), "RGB")
    d = ImageDraw.Draw(img)
    font = ImageFont.truetype("C:/Windows/Fonts/consola.ttf", 26)
    for j in range(0, h, 160):
        for i in range(0, w, 320):
            d.text((i + 12, j + 10), f"x{i} y{j} abc", font=font, fill=(240, 240, 235))
            for k in range(10):  # lines 2 px wide, 2 px apart
                d.line([(i + 14 + k * 4, j + 60), (i + 14 + k * 4, j + 130)], fill=(235, 235, 235), width=2)
                d.line([(i + 90, j + 62 + k * 6), (i + 180, j + 62 + k * 6)], fill=(20, 20, 30), width=2)
            d.ellipse([i + 210, j + 60, i + 290, j + 140], fill=((i * 7) % 255, (j * 5) % 255, 90), outline=(250, 250, 250))
    a = np.dstack([np.asarray(img), np.full((h, w), 255, np.uint8)])
    a.tofile(HERE / "picture.rgba")
    img.save(HERE / "picture.png")
    print("picture", w, h)


def decode(run, codec, w, h, frames):
    """The frames asked for, as RGB."""
    pick = "+".join(f"eq(n\\,{n})" for n in frames)
    raw = subprocess.run(
        [FFMPEG, "-v", "error", "-f", {"av1": "obu"}.get(codec, codec), "-i", f"{run}.bin", "-vf",
         f"select='{pick}',scale=in_range=full:in_color_matrix=bt709:out_range=full:flags=bicubic+accurate_rnd,format=rgb24",
         "-fps_mode", "passthrough", "-f", "rawvideo", "-"], stdout=subprocess.PIPE, check=True).stdout
    # Some encoders pad the picture to their block size; ffmpeg crops it back, so this is exact.
    return np.frombuffer(raw, np.uint8).reshape(-1, h, w, 3).astype(np.float32)


def sample(img, u, v):
    """Bilinear, u and v from 0 to 1, clamped at the edges, as a graphics card does it."""
    h, w = img.shape[:2]
    x, y = np.clip(u * w - 0.5, 0, w - 1), np.clip(v * h - 0.5, 0, h - 1)
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    x1, y1 = np.minimum(x0 + 1, w - 1), np.minimum(y0 + 1, h - 1)
    fx, fy = (x - x0)[None, :, None], (y - y0)[:, None, None]
    top = img[y0][:, x0] * (1 - fx) + img[y0][:, x1] * fx
    low = img[y1][:, x0] * (1 - fx) + img[y1][:, x1] * fx
    return top * (1 - fy) + low * fy


def unsqueeze_axis(uv, size, shift, ratio, view_ratio):
    """One axis of stream.wgsl; returns where to look in the squeezed picture."""
    c0 = (1 - size) / 2
    c1 = (ratio - 1) * c0 * (shift + 1) / ratio
    c2 = (ratio - 1) * size + 1
    lo_c, hi_c = c0 * (shift + 1), c0 * (shift - 1) + 1  # the sharp area, in the finished picture
    lo_e, hi_e = lo_c / c2, c0 * (shift - 1) / c2 + 1    # the same, in the squeezed picture

    def forward(e):  # CompressAxis in CompressAxisAlignedPixelShader.hlsl
        centre = e * c2 / ratio + c1
        g1, g2 = e / max(lo_e, 1e-6), (1 - e) / max(1 - hi_e, 1e-6)
        return np.where(e < lo_e, g1 * centre + (1 - g1) * e * c2,
                        np.where(e > hi_e, g2 * centre + (1 - g2) * ((e - 1) * c2 + 1), centre))

    # Turned round by table, which needs no second copy of the shader's algebra.
    table = np.linspace(0, 1, 40001)
    return np.interp(uv, forward(table), table) * view_ratio, (lo_c, hi_c)


def psnr(a, b):
    return 10 * np.log10(255 ** 2 / max(float(np.mean((a - b) ** 2)), 1e-9))


def finished(info, squeezed, centres):
    """Both eyes, as the headset would show them, and where the sharp area is in each."""
    ew, eh = info["eye"]
    uu, vv = (np.arange(ew) + 0.5) / ew, (np.arange(eh) + 0.5) / eh
    eyes, areas = [], []
    for eye in (0, 1):
        half = squeezed.shape[1] // 2
        src = squeezed[:, eye * half:(eye + 1) * half]
        if not info["foveated"]:
            eyes.append(src)
            areas.append((0.3, 0.7, 0.3, 0.7))
            continue
        sx, sy = centres[eye]
        look = 1 - uu if eye else uu  # the right eye is squeezed mirrored
        x, (x0, x1) = unsqueeze_axis(look, info["center_size"][0], sx, info["edge_ratio"][0], info["view_ratio"][0])
        y, (y0, y1) = unsqueeze_axis(vv, info["center_size"][1], sy, info["edge_ratio"][1], info["view_ratio"][1])
        eyes.append(sample(src, 1 - x if eye else x, y))
        areas.append((1 - x1, 1 - x0, y0, y1) if eye else (x0, x1, y0, y1))
    return eyes, areas


def measure_loop(run, headset):
    """A recording of the stand-in headset (loop/src/headset.rs), with the PC half's notes beside it."""
    info = json.load(open(f"{run}-pc.json"))
    info["frames"] = headset["frames"]
    n = len(info["frames"])
    (ew, eh), (w, h) = info["eye"], (info["encoded_eye"][0] * 2, info["encoded_eye"][1])
    pick = [n // 4, n // 2, 3 * n // 4]
    whole = np.fromfile(HERE / "picture.rgba", np.uint8).reshape(SIZE[1], SIZE[0], 4)[..., :3].astype(np.float32)
    got = decode(run, info["codec"], w, h, pick)
    assert len(got) == len(pick), f"{run}: {len(got)} of {len(pick)} frames came out"
    quality = []
    for f, squeezed in zip(pick, got):
        frame = info["frames"][f]
        slide = info["slides"][frame["ts"]]
        eyes, areas = finished(info, squeezed, frame["centres"])
        for shown, (x0, x1, y0, y1) in zip(eyes, areas):
            box = np.s_[int(y0 * eh) + 4:int(y1 * eh) - 4, int(x0 * ew) + 4:int(x1 * ew) - 4]
            quality.append(psnr(shown[box], whole[:eh, slide:slide + ew][box]))
    # Is the spot the eyes rest on inside the sharp area of the frame that has just arrived?
    size, inside, wait, jump, seen = info["center_size"], [], [], None, True
    first = info["frames"][0]["at"] // headset["rest_ms"]
    for frame in info["frames"]:
        if frame["at"] // headset["rest_ms"] == first:
            continue  # the stream began somewhere in this rest
        if not frame["centres"]:
            inside.append(False)
            continue
        ok = all((1 - size[a]) / 2 * (frame["centres"][0][a] + 1) - 0.005 <= frame["look"][a]
                 <= (1 - size[a]) / 2 * (frame["centres"][0][a] - 1) + 1 + 0.005 for a in (0, 1))
        inside.append(ok)
        rest = int(frame["at"] // headset["rest_ms"])
        if rest != jump:  # the first frame after the eyes moved
            jump, seen = rest, False
        if ok and not seen:
            seen = True
            wait.append(frame["at"] - rest * headset["rest_ms"])
    ms, enc = sorted(f["ms"] for f in info["frames"]), sorted(info["encode_ms"].values())
    wait.sort()
    span = (info["frames"][-1]["at"] - info["frames"][0]["at"]) / 1000
    return (f"{pathlib.Path(run).name:18} {info['device'][:26]:26} {info['encoder']:18} {info['codec']:5} {n} frames, {(n - 1) / span:.1f}/s, "
            f"{sum(f['bytes'] for f in info['frames']) * 8e-6 / span:.0f} Mbit/s, {100 * w * h / (ew * 2 * eh):.0f}% of the picture sent; "
            f"encoding {enc[len(enc) // 2]:.1f} ms; head to headset {ms[n // 2]:.1f} ms (slowest 1% {ms[int(n * .99)]:.1f}); "
            f"sharp area {min(quality):.1f} dB or better; the eyes' spot is sharp in {100 * np.mean(inside):.0f}% of frames, "
            f"after a jump in {wait[len(wait) // 2]:.0f} ms (slowest {wait[-1]:.0f}, {len(wait)} jumps)")


def measure(run):
    info = json.load(open(f"{run}.json"))
    if "rest_ms" in info:
        return measure_loop(run, info)
    if info["failure"]:
        return f"{run} FAILED: {info['failure']}"
    ew, eh = info["eye"]
    w, h = info["encoded_eye"][0] * 2, info["encoded_eye"][1]
    n = len(info["frames"])
    pick = [n // 4, n // 2, 3 * n // 4, n - 1]
    whole = np.fromfile(HERE / "picture.rgba", np.uint8).reshape(SIZE[1], SIZE[0], 4)[..., :3].astype(np.float32)
    got = decode(run, info["codec"], w, h, pick)
    assert len(got) == len(pick), f"{run}: {len(got)} of {len(pick)} frames came out"
    inside, outside, stale = [], [], []
    for f, squeezed in zip(pick, got):
        slide = (f * 4) % (info["in"][0] - ew)
        want = whole[:eh, slide:slide + ew]
        eyes, areas = finished(info, squeezed, info["frames"][f]["centres"])
        for shown, (x0, x1, y0, y1) in zip(eyes, areas):
            box = np.zeros((eh, ew), bool)
            box[int(y0 * eh) + 4:int(y1 * eh) - 4, int(x0 * ew) + 4:int(x1 * ew) - 4] = True
            inside.append(psnr(shown[box], want[box]))
            outside.append(psnr(shown[~box], want[~box]))
        if info["foveated"]:  # what a wrong place would cost: the place from 5 frames before
            for shown in finished(info, squeezed, info["frames"][f - 5]["centres"])[0]:
                stale.append(psnr(shown, want))
    last = np.hstack(eyes).clip(0, 255).astype(np.uint8)
    im = Image.fromarray(last)
    d = ImageDraw.Draw(im)
    if info["foveated"]:
        for e, (x0, x1, y0, y1) in enumerate(areas):
            d.rectangle([(e + x0) * ew, y0 * eh, (e + x1) * ew, y1 * eh], outline=(255, 60, 60), width=6)
    im.save(f"{run}-shown.png")
    Image.fromarray(got[-1].clip(0, 255).astype(np.uint8)).save(f"{run}-sent.png")
    ms = sorted(f["ms"] for f in info["frames"][5:])
    rate = sum(f["bytes"] for f in info["frames"]) * 8 / 1e6 / (n / 90)
    places = len({tuple(f["centres"][0]) for f in info["frames"]})
    return (f"{pathlib.Path(run).name:22} {info['device'][:26]:26} {info['encoder']:18} {info['codec']:5} sent {w}x{h} "
          f"({100 * w * h / (ew * 2 * eh):.0f}% of the picture) {rate:4.0f} Mbit/s  frame {ms[len(ms) // 2]:5.1f} ms, "
          f"slowest 1% {ms[int(len(ms) * .99)]:5.1f} ms  places {places}  sharp area {np.mean(inside):.1f} dB, "
          f"edges {np.mean(outside):.1f} dB" + (f", whole with a late place {np.mean(stale):.1f} dB" if stale else ""))


def shown(run, like):
    """Four frames of a recording made with SteamVR, as the headset would show them, for a person to look at: the
    sharp area in red, the spot the eyes rest on in green. `like` is a run of loop/run.sh with the same settings."""
    headset, info = json.load(open(f"{run}.json")), json.load(open(f"{like}-pc.json"))
    frames, (ew, eh) = headset["frames"], info["eye"]
    w, h, n = info["encoded_eye"][0] * 2, info["encoded_eye"][1], len(frames)
    pick = [n // 5, 2 * n // 5, 3 * n // 5, 4 * n // 5]
    rows = []
    for f, squeezed in zip(pick, decode(run, info["codec"], w, h, pick)):
        eyes, areas = finished(info, squeezed, frames[f]["centres"])
        im = Image.fromarray(np.hstack(eyes).clip(0, 255).astype(np.uint8))
        im.save(f"{run}-shown-{f}.png")
        d = ImageDraw.Draw(im)
        for e, (x0, x1, y0, y1) in enumerate(areas):
            d.rectangle([(e + x0) * ew, y0 * eh, (e + x1) * ew, y1 * eh], outline=(255, 60, 60), width=8)
        x, y = frames[f]["look"][0] * ew, frames[f]["look"][1] * eh
        d.ellipse([x - 30, y - 30, x + 30, y + 30], outline=(60, 255, 90), width=10)
        rows.append(np.asarray(im.resize((ew * 2 // 4, eh // 4))))
    Image.fromarray(np.vstack([np.hstack(rows[:2]), np.hstack(rows[2:])])).save(f"{run}-shown.png")
    ms = sorted(f["ms"] for f in frames[n // 5:])
    span = (frames[-1]["at"] - frames[n // 5]["at"]) / 1000
    print(f"{pathlib.Path(run).name}: {(n - n // 5 - 1) / span:.1f} frames/s, {sum(f['bytes'] for f in frames[n // 5:]) * 8e-6 / span:.0f} Mbit/s, "
          f"head to headset {ms[len(ms) // 2]:.1f} ms (slowest 1% {ms[int(len(ms) * .99)]:.1f}), after the first fifth; frames {pick} in {run}-shown.png")


if __name__ == "__main__":
    if sys.argv[1] == "shown":
        shown(*sys.argv[2:])
    elif sys.argv[1] == "picture":
        picture()
    else:
        with concurrent.futures.ProcessPoolExecutor(4) as pool:
            for line in pool.map(measure, sys.argv[2:]):
                print(line)
