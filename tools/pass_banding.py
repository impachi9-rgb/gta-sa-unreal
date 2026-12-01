"""Measures banding after every render pass of an r.DumpGPU dump (bug 156).

tools/run_pass_dump.ps1 dumps one frame with every RDG pass and the textures it wrote, each in
its own pixel format. This script decodes the screen-sized colour buffers in pass order (scene
colour after the base pass, translucency, the post process scene colour, M_GtaDisplayDecode,
the tonemapper, the post process materials after it, the back buffer) and measures how smooth
each is inside the given boxes. Every value is brought to display 8-bit code units (0..255 of the
display encoding) so the passes compare: buffers before M_GtaDisplayDecode hold display-encoded
colour (tools/ue_display_space.py), between the decode and the tonemapper linear light (shown
sRGB-encoded), after the tonemapper display-encoded colour again. The last row, "display 8-bit",
is the back buffer rounded to 8 bits as the desktop shows it.

Per box and channel:
  quantum  the buffer format's step at the box's mean value, in 8-bit codes (format only:
           R11G11B10 floats have 6 or 5 mantissa bits, so display-encoded colour above 0.5
           steps by 2 or 4 codes);
  step     median non-zero difference of neighbouring pixels, in codes (the step one sees);
  stairs   RMS of the box's mean profile along its gradient around a smooth local fit, in codes:
           a staircase of steps s gives about 0.29 s, a smooth or well dithered gradient near 0
           (the profile averages the box across the gradient, so dither noise mostly cancels);
  missing  share of integer codes between the box's minimum and maximum no pixel takes;
  rings    median of |box blurred by 1.5 px - box blurred by 8 px|, in codes: contour steps in
           any direction (rings round a glow), with dither noise mostly blurred away; the
           median ignores the few object edges in the box.

    python tools/pass_banding.py <dump folder> --box name=x0,y0,x1,y1 [--box ...] [--all]
"""
import argparse
import json
import os

import numpy as np

COLOUR_FORMATS = {"PF_FloatRGBA", "PF_FloatR11G11B10", "PF_FloatRGB", "PF_A2B10G10R10",
                  "PF_B8G8R8A8", "PF_R8G8B8A8", "PF_A32B32G32R32F", "PF_R8G8B8"}
# Mantissa bits of each channel, for the quantum column (None: fixed point of n bits).
MANTISSA = {"PF_FloatRGBA": (10, 10, 10), "PF_FloatR11G11B10": (6, 6, 5), "PF_FloatRGB": (6, 6, 5),
            "PF_A32B32G32R32F": (23, 23, 23)}
FIXED = {"PF_A2B10G10R10": 10, "PF_B8G8R8A8": 8, "PF_R8G8B8A8": 8, "PF_R8G8B8": 8}


def load_json_stream(path):
    text = open(path, encoding="utf-8").read()
    decoder = json.JSONDecoder()
    index, items = 0, []
    while True:
        while index < len(text) and text[index] in " \r\n\t,":
            index += 1
        if index >= len(text):
            return items
        item, index = decoder.raw_decode(text, index)
        items.append(item)


def unpack_float(bits, mantissa, exponent=5):
    """Unsigned small float (R11G11B10 channels): exponent bias 15, no sign."""
    m = (bits & ((1 << mantissa) - 1)).astype(np.float64)
    e = (bits >> mantissa).astype(np.int64)
    normal = (1.0 + m / (1 << mantissa)) * np.exp2(e - 15.0)
    sub = m / (1 << mantissa) * np.exp2(-14.0)
    return np.where(e == 0, sub, normal)


def decode(path, fmt, width, height):
    raw = np.fromfile(path, dtype=np.uint8)
    if fmt == "PF_FloatRGBA":
        return raw.view(np.float16).reshape(height, width, 4)[..., :3].astype(np.float64)
    if fmt == "PF_A32B32G32R32F":
        return raw.view(np.float32).reshape(height, width, 4)[..., :3].astype(np.float64)
    if fmt in ("PF_FloatR11G11B10", "PF_FloatRGB"):
        v = raw.view(np.uint32).reshape(height, width)
        return np.stack([unpack_float(v & 0x7FF, 6), unpack_float((v >> 11) & 0x7FF, 6),
                         unpack_float((v >> 22) & 0x3FF, 5)], axis=-1)
    if fmt == "PF_A2B10G10R10":
        v = raw.view(np.uint32).reshape(height, width)
        return np.stack([(v & 0x3FF), ((v >> 10) & 0x3FF), ((v >> 20) & 0x3FF)], axis=-1) / 1023.0
    if fmt in ("PF_B8G8R8A8",):
        v = raw.reshape(height, width, 4)
        return v[..., [2, 1, 0]] / 255.0
    if fmt == "PF_R8G8B8A8":
        return raw.reshape(height, width, 4)[..., :3] / 255.0
    if fmt == "PF_R8G8B8":
        return raw.reshape(height, width, 3) / 255.0
    raise ValueError(fmt)


def srgb_encode(linear):
    linear = np.clip(linear, 0.0, None)
    return np.where(linear <= 0.0031308, linear * 12.92, 1.055 * np.power(linear, 1 / 2.4) - 0.055)


def quantum(fmt, value, channel, linear):
    """The format's step near value (stored units), in display 8-bit codes."""
    if fmt in FIXED:
        step = 1.0 / ((1 << FIXED[fmt]) - 1)
    else:
        bits = MANTISSA[fmt][channel]
        v = max(value, 1e-4)
        step = 2.0 ** (np.floor(np.log2(v)) - bits)
    if linear:
        # Display codes per stored unit: the slope of the sRGB encoding at value.
        slope = (srgb_encode(value + 1e-4) - srgb_encode(value)) / 1e-4
        step *= slope
    return step * 255.0


def smooth_fit_residual(profile, half=12):
    """RMS of profile minus a local quadratic fit over +-half samples."""
    n = len(profile)
    if n < 2 * half + 3:
        return float("nan")
    x = np.arange(-half, half + 1, dtype=np.float64)
    basis = np.stack([np.ones_like(x), x, x * x], axis=1)
    project = np.linalg.pinv(basis)[0]  # weights giving the fitted value at the centre
    fitted = np.convolve(profile, project[::-1], mode="valid")
    residual = profile[half:n - half] - fitted
    return float(np.sqrt(np.mean(residual ** 2)))


def measure(codes, fmt, stored, linear):
    """codes: HxWx3 display 8-bit code values; stored: the same box in stored units."""
    out = []
    for c in range(3):
        a = codes[..., c]
        dx = np.abs(np.diff(a, axis=1)).ravel()
        dy = np.abs(np.diff(a, axis=0)).ravel()
        d = np.concatenate([dx, dy])
        nz = d[d > 1e-6]
        step = float(np.median(nz)) if nz.size else 0.0
        rows, cols = a.mean(axis=1), a.mean(axis=0)
        profile = rows if np.ptp(rows) >= np.ptp(cols) else cols
        stairs = smooth_fit_residual(profile)
        rounded = np.rint(a).astype(int)
        lo, hi = rounded.min(), rounded.max()
        used = np.unique(rounded).size
        missing = 1.0 - used / (hi - lo + 1)
        q = quantum(fmt, float(stored[..., c].mean()), c, linear) if fmt else 1.0
        rings = float(np.median(np.abs(blur(a, 1.5) - blur(a, 8.0))))
        out.append((q, step, stairs, missing, float(a.mean()), rings))
    return out


def blur(a, sigma):
    radius = int(3 * sigma)
    k = np.exp(-0.5 * (np.arange(-radius, radius + 1) / sigma) ** 2)
    k /= k.sum()
    pad = np.pad(a, radius, mode="edge")
    rows = np.apply_along_axis(lambda r: np.convolve(r, k, mode="valid"), 1, pad)
    return np.apply_along_axis(lambda c: np.convolve(c, k, mode="valid"), 0, rows)


def write_highpass(path, codes):
    """The box's green channel minus its 12 px blur, x16 around grey: steps show as lines."""
    from PIL import Image
    g = codes[..., 1]
    hp = np.clip((g - blur(g, 12.0)) * 16.0 + 128.0, 0, 255).astype(np.uint8)
    Image.fromarray(hp, "L").save(path)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("dump")
    parser.add_argument("--box", action="append", default=[], help="name=x0,y0,x1,y1")
    parser.add_argument("--all", action="store_true", help="every version, not only the last of each pass")
    parser.add_argument("--png", help="write each pass's box, high-passed and stretched, to <prefix>-<box>-<pass>.png")
    args = parser.parse_args()
    dump = args.dump
    if not os.path.isdir(os.path.join(dump, "Base")):
        subdirs = [os.path.join(dump, d) for d in os.listdir(dump) if os.path.isdir(os.path.join(dump, d, "Base"))]
        dump = sorted(subdirs)[-1]
    passes = load_json_stream(os.path.join(dump, "Base", "Passes.json"))
    descs = {r["UniqueResourceName"]: r for r in load_json_stream(os.path.join(dump, "Base", "ResourceDescs.json"))}
    files = os.listdir(os.path.join(dump, "Resources"))
    by_version = {}
    for name in files:
        parts = name.split(".")
        version = [p for p in parts if p.startswith("v")][-1][1:]
        by_version.setdefault((parts[0], version), name)
    screen = max((r["ExtentX"], r["ExtentY"]) for r in descs.values() if r.get("Name") == "SceneColor")
    boxes = []
    for text in args.box:
        name, coords = text.split("=")
        boxes.append((name, tuple(int(v) for v in coords.split(","))))
    if not boxes:
        w, h = screen
        boxes = [("top", (int(w * 0.05), 0, int(w * 0.7), int(h * 0.25)))]

    space = "encoded"
    rows = []
    for p in passes:
        name = p["EventName"]
        if name.startswith("M_GtaDisplayDecode"):
            space_after = "linear"
        elif name.startswith("Tonemap"):
            space_after = "encoded"
        else:
            space_after = space
        for res in p.get("OutputResources", []):
            base = res.split(".")[0]
            desc = descs.get(base)
            if not desc or desc["Format"] not in COLOUR_FORMATS or desc["NumSamples"] != 1:
                continue
            if (desc["ExtentX"], desc["ExtentY"]) != screen or desc["Name"] == "RenderTarget":
                continue
            file = by_version.get((base, p["Pointer"]))
            if not file:
                continue
            rows.append((p["Id"], name, desc["Name"], desc["Format"], space_after,
                         os.path.join(dump, "Resources", file)))
        space = space_after
    if not args.all:
        # Keep the last pass writing each resource name in a run (e.g. one SceneColor resolve).
        seen = {}
        for row in rows:
            seen[(row[2], row[1].split(" ")[0])] = row
        rows = sorted(seen.values(), key=lambda r: r[0])

    for box_name, (x0, y0, x1, y1) in boxes:
        print(f"== {box_name} box {x0},{y0}-{x1},{y1} (display 8-bit codes; R G B)")
        print(f"{'pass':44} {'buffer':30} {'format':18} {'quantum':>17} {'step':>14} {'stairs':>17} {'missing':>14} {'rings':>17}  mean")
        last = None
        for pass_id, event, res_name, fmt, sp, path in rows:
            data = decode(path, fmt, *screen)
            stored = data[y0:y1, x0:x1]
            linear = sp == "linear"
            codes = (srgb_encode(stored) if linear else stored) * 255.0
            m = measure(codes, fmt, stored, linear)
            if args.png:
                write_highpass(f"{args.png}-{box_name}-{pass_id:03d}.png", codes)
            print(f"{pass_id:>3} {event[:40]:40} {res_name[:30]:30} {fmt[3:]:18} "
                  + " ".join(f"{v[0]:5.2f}" for v in m) + " "
                  + " ".join(f"{v[1]:4.1f}" for v in m) + " "
                  + " ".join(f"{v[2]:5.2f}" for v in m) + " "
                  + " ".join(f"{v[3]:4.2f}" for v in m) + " "
                  + " ".join(f"{v[5]:5.3f}" for v in m) + "  "
                  + " ".join(f"{v[4]:5.1f}" for v in m))
            if res_name == "ViewFamilyTexture":
                last = stored
        if last is not None:
            codes = np.rint(last * 255.0)
            m = measure(codes, "PF_B8G8R8A8", codes / 255.0, False)
            print(f"{'':3} {'display 8-bit (back buffer rounded)':40} {'':30} {'B8G8R8A8':18} "
                  + " ".join(f"{v[0]:5.2f}" for v in m) + " "
                  + " ".join(f"{v[1]:4.1f}" for v in m) + " "
                  + " ".join(f"{v[2]:5.2f}" for v in m) + " "
                  + " ".join(f"{v[3]:4.2f}" for v in m) + " "
                  + " ".join(f"{v[5]:5.3f}" for v in m) + "  "
                  + " ".join(f"{v[4]:5.1f}" for v in m))


if __name__ == "__main__":
    main()
