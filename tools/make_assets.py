"""Builds the insect assets of Insects Around Lights (all drawn here, nothing taken from the game but the mesh template).
The textures are only written with --textures (uncompressed): the shipped ones are BC7 versions of them.


  res/textures/InsectsAroundLights/Moth.dds     atlas 256 x 128: 2 cells of 128, the RIGHT wing pair of a moth each (fore and
                                            hind wing, half the body at the hinge = the cell's left edge); cell 0 pale
                                            cream moth, cell 1 brown moth with an eye spot. Alpha tested.
  res/textures/InsectsAroundLights/Glow.dds     64 x 64 firefly glow: white yellow core, yellow green halo (alpha = brightness)
  res/textures/InsectsAroundLights/Flat_n.dds   4 x 4 flat normal map (the lit shader wants one)
  res/meshes/InsectsAroundLights/Insects.nif    MothWingR0/MothWingL0 (pale), MothWingR1/MothWingL1 (brown): one wing each,
                                            hinged on the body's axis (x = 0), body along +Y (head forward), front up
                                            = +Z, the left wing mirrors the right one's texture. The DLL hangs a
                                            pair under a node per moth and turns each wing about Y to flap.
                                            Firefly: a flat glow card (the DLL turns it to the camera), additive, own
                                            emittance.

Lit (the flame they circle lights them), double sided, no shadows cast.

usage: python make_assets.py [preview.png]   (numpy, pillow, nifgen from the Blender Niftools addon)
"""
import os
import struct
import sys
import warnings
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gamefiles  # noqa: E402

NIFGEN = os.environ.get("NIFGEN", str(Path(os.environ["APPDATA"]) / "Blender Foundation/Blender/4.4/scripts/addons/io_scene_niftools/dependencies"))
sys.path.insert(0, NIFGEN)
warnings.filterwarnings("ignore")
from nifgen.formats.nif import NifFile  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
TEXTURES = ROOT / "res" / "textures" / "InsectsAroundLights"
MESHES = ROOT / "res" / "meshes" / "InsectsAroundLights"
TEMPLATE = r"meshes\architecture\riften\clutter\rtleaves01.nif"  # a lit, alpha tested BSTriShape with vertex colors

CELL = 128
WING_W = 2.5        # hinge to tip, game units (a moth spans 2 x this)
WING_H = 2.5        # front to back of the cell
GLOW_SIZE = 5.0     # firefly card
ALPHA_REF = 110

rng = np.random.default_rng(7)


# ---------------------------------------------------------------- textures

def dds(levels):
    """uncompressed B8G8R8A8 dds with the given mip chain"""
    h, w = levels[0].shape[:2]
    pixel_format = struct.pack("<II4sIIIII", 32, 0x41, b"\0\0\0\0", 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)
    header = struct.pack("<IIIIIII", 124, 0x2100F, h, w, w * 4, 0, len(levels)) + b"\0" * 44 + pixel_format
    header += struct.pack("<IIIII", 0x401008, 0, 0, 0, 0)
    body = bytearray()
    for lv in levels:
        px = np.clip(np.round(lv * 255), 0, 255).astype(np.uint8)
        body += px[..., [2, 1, 0, 3]].tobytes()
    return b"DDS " + header + bytes(body)


def mips(img, coverage_ref=None):
    """mip chain of an (h, w, 4) image, colors averaged by alpha; with coverage_ref the alpha of each level is
    scaled so the alpha tested coverage stays the same (small moths don't vanish in the distance)"""
    levels = [img]
    cur = img
    base_cov = (img[..., 3] > coverage_ref).mean() if coverage_ref is not None else 0
    while cur.shape[0] > 1 or cur.shape[1] > 1:
        a = cur[..., 3:4]
        pre = np.concatenate([cur[..., :3] * a, a], axis=2)
        if pre.shape[0] > 1:
            pre = (pre[0::2] + pre[1::2]) / 2
        if pre.shape[1] > 1:
            pre = (pre[:, 0::2] + pre[:, 1::2]) / 2
        a = pre[..., 3]
        rgb = np.where(a[..., None] > 1e-4, pre[..., :3] / np.maximum(a[..., None], 1e-4), 0)
        if coverage_ref is not None and base_cov > 0 and a.size > 4:
            lo, hi = 1.0, 4.0
            for _ in range(16):
                mid = (lo + hi) / 2
                if (np.clip(a * mid, 0, 1) > coverage_ref).mean() < base_cov:
                    lo = mid
                else:
                    hi = mid
            a = np.clip(a * (lo + hi) / 2, 0, 1)
        cur = np.concatenate([np.clip(rgb, 0, 1), a[..., None]], axis=2)
        levels.append(cur)
    return levels


def fbm(h, w, octaves=4, seed=0):
    r = np.random.default_rng(seed)
    out = np.zeros((h, w))
    amp, total = 1.0, 0.0
    for o in range(octaves):
        n = 4 * 2 ** o
        grid = r.random((n + 1, n + 1))
        img = Image.fromarray((grid * 255).astype(np.uint8)).resize((w, h), Image.BICUBIC)
        out += np.asarray(img, dtype=float) / 255 * amp
        total += amp
        amp *= 0.5
    return out / total


def poly_mask(points, size, ss=4, smooth=1.5):
    img = Image.new("L", (size * ss, size * ss), 0)
    ImageDraw.Draw(img).polygon([(u * size * ss, v * size * ss) for u, v in points], fill=255)
    img = img.filter(ImageFilter.GaussianBlur(smooth * ss)).resize((size, size), Image.LANCZOS)
    return np.asarray(img, dtype=float) / 255


def ellipse_mask(size, cu, cv, ru, rv):
    v, u = np.mgrid[0:size, 0:size] + 0.5
    d = ((u / size - cu) / ru) ** 2 + ((v / size - cv) / rv) ** 2
    return np.clip((1.0 - d) * 6, 0, 1)


FORE = [(0.04, 0.30), (0.30, 0.22), (0.62, 0.19), (0.90, 0.20), (0.97, 0.27), (0.93, 0.40), (0.80, 0.52),
        (0.60, 0.58), (0.35, 0.56), (0.12, 0.52)]
HIND = [(0.05, 0.47), (0.30, 0.52), (0.55, 0.58), (0.68, 0.66), (0.62, 0.78), (0.46, 0.88), (0.26, 0.90),
        (0.10, 0.80), (0.04, 0.66)]


def veins(size, origin, tips, width=1.0):
    img = Image.new("L", (size * 4, size * 4), 0)
    d = ImageDraw.Draw(img)
    for t in tips:
        d.line([(origin[0] * size * 4, origin[1] * size * 4), (t[0] * size * 4, t[1] * size * 4)], fill=255, width=int(4 * width))
    img = img.filter(ImageFilter.GaussianBlur(2)).resize((size, size), Image.LANCZOS)
    return np.asarray(img, dtype=float) / 255


def moth_cell(variant):
    s = CELL
    fore = poly_mask(FORE, s)
    hind = poly_mask(HIND, s)
    body = np.maximum.reduce([ellipse_mask(s, 0.0, 0.42, 0.075, 0.14), ellipse_mask(s, 0.0, 0.67, 0.055, 0.21),
                              ellipse_mask(s, 0.0, 0.25, 0.05, 0.05)])
    wings = np.maximum(fore, hind)
    alpha = np.maximum(wings, body)
    noise = fbm(s, s, 5, seed=11 + variant) - 0.5
    fine = fbm(s, s, 2, seed=31 + variant) - 0.5
    v, u = (np.mgrid[0:s, 0:s] + 0.5) / s
    # how far inside the wing outline (for the darker margins)
    inner = np.asarray(Image.fromarray((wings * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(4)), dtype=float) / 255
    margin = np.clip((0.85 - inner) * 2.5, 0, 1) * (wings > 0.3)
    vein = np.maximum(veins(s, (0.04, 0.36), [(0.95, 0.26), (0.9, 0.38), (0.8, 0.5), (0.6, 0.57)], 0.7) * fore,
                      veins(s, (0.04, 0.55), [(0.6, 0.65), (0.5, 0.84), (0.3, 0.88)], 0.6) * hind)
    if variant == 0:  # pale cream moth
        base = np.array([0.80, 0.76, 0.64])
        rgb = base[None, None] * (1 + noise[..., None] * 0.25 + fine[..., None] * 0.12)
        rgb *= 1 - 0.28 * margin[..., None]
        rgb *= 1 - 0.22 * vein[..., None]
        rgb = np.where((hind > fore)[..., None], rgb * 1.05, rgb)  # hind wings a touch lighter
        band = np.clip(1 - np.abs((u * 0.9 + v * 0.4) - 0.78) * 14, 0, 1) * fore
        rgb *= 1 - 0.18 * band[..., None]
        body_rgb = np.array([0.72, 0.66, 0.52])
    else:  # brown moth with an eye spot on the hind wing
        base = np.array([0.46, 0.36, 0.25])
        rgb = base[None, None] * (1 + noise[..., None] * 0.35 + fine[..., None] * 0.15)
        bands = (np.clip(1 - np.abs((u + v * 0.35) - 0.42) * 12, 0, 1) + np.clip(1 - np.abs((u + v * 0.35) - 0.78) * 12, 0, 1)) * fore
        rgb *= 1 - 0.35 * bands[..., None]
        rgb *= 1 - 0.35 * margin[..., None]
        rgb *= 1 - 0.25 * vein[..., None]
        eye_d = np.sqrt(((u - 0.38) / 0.11) ** 2 + ((v - 0.72) / 0.1) ** 2)
        ring = np.clip(1 - np.abs(eye_d - 0.75) * 5, 0, 1) * hind
        center = np.clip(1 - eye_d * 2.2, 0, 1) * hind
        rgb = rgb * (1 - 0.6 * ring[..., None]) + np.array([0.80, 0.66, 0.42]) * center[..., None] * 0.7
        body_rgb = np.array([0.38, 0.29, 0.20])
    body_shade = body_rgb[None, None] * (0.85 + 0.3 * fine[..., None]) * (1 - 0.35 * np.clip(u / 0.07, 0, 1))[..., None]
    rgb = np.where((body > wings * 0.9)[..., None], body_shade, rgb)
    return np.concatenate([np.clip(rgb, 0, 1), alpha[..., None]], axis=2)


def build_moth():
    cells = [moth_cell(0), moth_cell(1)]
    img = np.concatenate(cells, axis=1)
    # colors under the cut out parts: the nearest wing color (no dark fringe in the mips)
    a = img[..., 3]
    rgb = img[..., :3].copy()
    known = a > 0.3
    for _ in range(24):
        blurred = np.stack([np.asarray(Image.fromarray((rgb[..., c] * known * 255).astype(np.uint8)).filter(ImageFilter.BoxBlur(1)), dtype=float) / 255 for c in range(3)], axis=2)
        cnt = np.asarray(Image.fromarray((known * 255).astype(np.uint8)).filter(ImageFilter.BoxBlur(1)), dtype=float) / 255
        fill = (~known) & (cnt > 0.05)
        rgb[fill] = blurred[fill] / cnt[fill][..., None]
        known = known | fill
    img = np.concatenate([rgb, a[..., None]], axis=2)
    return img


def build_glow():
    s = 64
    v, u = (np.mgrid[0:s, 0:s] + 0.5) / s
    r = np.sqrt((u - 0.5) ** 2 + (v - 0.5) ** 2) / 0.5
    core = np.exp(-(r / 0.16) ** 2)
    halo = np.exp(-(r / 0.45) ** 2) * 0.55
    alpha = np.clip(core + halo, 0, 1) * np.clip((1 - r) * 4, 0, 1)
    core_c = np.array([1.0, 1.0, 0.82])
    halo_c = np.array([0.72, 1.0, 0.28])
    w = np.clip(core / np.maximum(core + halo, 1e-4), 0, 1)[..., None]
    rgb = core_c * w + halo_c * (1 - w)
    return np.concatenate([rgb, alpha[..., None]], axis=2)


def build_textures(write):
    moth = build_moth()
    glow = build_glow()
    if not write:
        return moth, glow
    TEXTURES.mkdir(parents=True, exist_ok=True)
    flat = np.zeros((4, 4, 4)) + np.array([0.5, 0.5, 1.0, 0.0])
    (TEXTURES / "Moth.dds").write_bytes(dds(mips(moth, ALPHA_REF / 255)))
    (TEXTURES / "Glow.dds").write_bytes(dds(mips(glow)))
    (TEXTURES / "Flat_n.dds").write_bytes(dds([flat, flat[:2, :2], flat[:1, :1]]))
    return moth, glow


# ---------------------------------------------------------------- meshes

def wing_vertices(cell, left):
    """one wing: x from the hinge (0) out to WING_W (mirrored for the left one), y = front (+) to back, a little
    droop towards the tip"""
    u0, u1 = cell / 2, (cell + 1) / 2
    verts = []
    for v in (0.0, 0.5, 1.0):
        for t in (0.0, 0.5, 1.0):
            x = t * WING_W * (-1 if left else 1)
            y = (0.5 - v) * WING_H
            z = -0.12 * t * t
            n = np.array([0.24 * t * (-1 if left else 1), 0.0, 1.0])
            n /= np.linalg.norm(n)
            du = np.array([-1.0 if left else 1.0, 0.0, 0.0])
            dv = np.cross(n, du) * -1.0
            verts.append((np.array([x, y, z]), n, dv, du, (u0 + t * (u1 - u0), v), (255, 255, 255, 255)))
    tris = []
    for j in range(2):
        for i in range(2):
            a, b, c, d = j * 3 + i, j * 3 + i + 1, (j + 1) * 3 + i, (j + 1) * 3 + i + 1
            tris += [(a, d, b), (a, c, d)] if left else [(a, b, d), (a, d, c)]
    return verts, tris


def glow_vertices():
    h = GLOW_SIZE / 2
    verts = []
    for v in (0.0, 1.0):
        for u in (0.0, 1.0):
            verts.append((np.array([(u - 0.5) * 2 * h, (0.5 - v) * 2 * h, 0.0]), np.array([0.0, 0.0, 1.0]), np.array([0.0, -1.0, 0.0]),
                          np.array([1.0, 0.0, 0.0]), (u, v), (255, 255, 255, 255)))
    return verts, [(0, 1, 3), (0, 3, 2)]


def set_vec(v, values):
    for name, value in zip(("x", "y", "z", "w"), values):
        setattr(v, name, float(value))


def set_identity(m):
    m.m_11, m.m_21, m.m_31 = 1.0, 0.0, 0.0
    m.m_12, m.m_22, m.m_32 = 0.0, 1.0, 0.0
    m.m_13, m.m_23, m.m_33 = 0.0, 0.0, 1.0


def set_flags(field, value):
    t = type(field)
    return t.from_value(value) if hasattr(t, "from_value") else value


def template_shape():
    return next(b for b in NifFile.from_path(str(gamefiles.get(TEMPLATE))).blocks if type(b).__name__ == "BSTriShape")


FLAT_N = r"textures\InsectsAroundLights\Flat_n.dds"
MATERIALS = {
    "moth": r"textures\InsectsAroundLights\Moth.dds",
    "glow": r"textures\InsectsAroundLights\Glow.dds",
}


def make_material(shape, key):
    shader, alpha = shape.shader_property, shape.alpha_property
    glow = key == "glow"
    # flags 1: receive shadows (moths), own emit (glow), z test; flags 2: z write (moths), no fade, double sided, vertex colors
    shader.shader_flags_1 = set_flags(shader.shader_flags_1, ((1 << 22) if glow else (1 << 8)) | (1 << 31))
    shader.shader_flags_2 = set_flags(shader.shader_flags_2, (0 if glow else 1 << 0) | (1 << 3) | (1 << 4) | (1 << 5))
    shader.texture_set.textures[0] = MATERIALS[key]
    shader.texture_set.textures[1] = FLAT_N
    shader.alpha = 1.0
    shader.glossiness = 10.0
    shader.specular_strength = 0.0
    if glow:
        set_vec(shader.emissive_color, (1, 1, 1))
        shader.emissive_multiple = 1.6
        alpha.flags = set_flags(alpha.flags, 0x120D)  # blend src alpha / ONE (additive), discard empty texels
        alpha.threshold = 2
    else:
        set_vec(shader.emissive_color, (0, 0, 0))
        shader.emissive_multiple = 0.0
        alpha.flags = set_flags(alpha.flags, 0x12EC)  # alpha test (greater), no blending
        alpha.threshold = ALPHA_REF
    return shader, alpha


def write_nif(path, specs):
    """specs: (name, vertices, triangles, material key); one shared material per key"""
    nif = NifFile.from_path(str(gamefiles.get(TEMPLATE)))
    root = nif.roots[0]
    first = next(b for b in nif.blocks if type(b).__name__ == "BSTriShape")
    materials = {}
    shapes = []
    for name, verts, tris, key in specs:
        shape = first if not shapes else template_shape()
        if key not in materials:
            materials[key] = make_material(shape, key)
        shape.shader_property, shape.alpha_property = materials[key]
        shape.name = name
        shape.flags = 14
        set_identity(shape.rotation)
        set_vec(shape.translation, (0, 0, 0))
        shape.scale = 1.0
        shape.num_vertices = len(verts)
        shape.num_triangles = len(tris)
        shape.data_size = shape.num_vertices * 32 + shape.num_triangles * 6
        shape.reset_field("vertex_data")
        shape.reset_field("triangles")
        P = np.array([v[0] for v in verts])
        for i, (p, n, t, b, uv, color) in enumerate(verts):
            out = shape.vertex_data[i]
            set_vec(out.vertex, p)
            set_vec(out.normal, n)
            set_vec(out.tangent, t)
            out.bitangent_x, out.bitangent_y, out.bitangent_z = (float(x) for x in b)
            out.uv.u, out.uv.v = float(uv[0]), float(uv[1])
            out.vertex_colors.r, out.vertex_colors.g, out.vertex_colors.b, out.vertex_colors.a = color
        for i, tri in enumerate(tris):
            t = shape.triangles[i]
            t.v_1, t.v_2, t.v_3 = tri
        c = P.mean(axis=0)
        set_vec(shape.bounding_sphere.center, c)
        shape.bounding_sphere.radius = float(np.max(np.linalg.norm(P - c, axis=1)))
        shapes.append(shape)

    root.name = path.name
    root.flags = 14
    root.num_children = len(shapes)
    root.reset_field("children")
    for i, s in enumerate(shapes):
        root.children[i] = s
    adopt(nif)
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "wb") as stream:
        nif.write(stream)
    return len(shapes)


def adopt(nif):
    """Blocks taken from other copies of the template still point at them as their context (refs are written through it)."""
    blocks, index, types, type_index = [], {}, [], {}
    nif.blocks = blocks
    for r in nif.roots:
        nif._makeBlockList(r, index, types, type_index)
    seen = set()
    block_ids = {id(b) for b in nif.blocks}

    def visit(obj, top=False):
        if id(obj) in seen or (not top and id(obj) in block_ids):
            return
        seen.add(id(obj))
        if not hasattr(obj, "_context") or not hasattr(type(obj), "_get_filtered_attribute_list"):
            return
        obj._context = nif
        try:
            fields = list(type(obj)._get_filtered_attribute_list(obj, include_abstract=False))
        except TypeError:
            return
        for name, *_ in fields:
            value = getattr(obj, name, None)
            if value is None or isinstance(value, (int, float, str, bytes, np.ndarray)):
                continue
            if type(value).__name__ == "Array" or isinstance(value, (list, tuple)):
                if hasattr(value, "_context"):
                    value._context = nif
                for item in value:
                    if item is not None and not isinstance(item, (int, float, str, bytes, np.ndarray)):
                        visit(item)
            else:
                visit(value)

    for b in list(nif.blocks):
        visit(b, top=True)


def main():
    # the shipped textures are the user's BC7 versions of these: only --textures overwrites them (uncompressed)
    write_textures = "--textures" in sys.argv
    if write_textures:
        sys.argv.remove("--textures")
    moth, glow = build_textures(write_textures)
    specs = []
    for cell in range(2):
        for left in (False, True):
            verts, tris = wing_vertices(cell, left)
            specs.append((f"MothWing{'L' if left else 'R'}{cell}", verts, tris, "moth"))
    verts, tris = glow_vertices()
    specs.append(("Firefly", verts, tris, "glow"))
    count = write_nif(MESHES / "Insects.nif", specs)
    print(f"{'textures -> ' + str(TEXTURES) + ', ' if write_textures else ''}{count} shapes -> Insects.nif")
    if len(sys.argv) > 1:
        # preview: both moths with their mirrored left wings, on a dark background, and the glow
        bg = np.array([0.08, 0.09, 0.12])
        rows = []
        for cell in range(2):
            right = moth[:, cell * CELL:(cell + 1) * CELL]
            full = np.concatenate([right[:, ::-1], right], axis=1)
            a = (full[..., 3:4] > ALPHA_REF / 255).astype(float)
            rows.append(full[..., :3] * a + bg * (1 - a))
        g = np.array(Image.fromarray((glow * 255).astype(np.uint8)).resize((CELL, CELL), Image.BICUBIC), dtype=float) / 255
        glow_rgb = bg + g[..., :3] * g[..., 3:4] * 1.6
        glow_row = np.concatenate([glow_rgb, np.zeros((CELL, CELL, 3)) + bg], axis=1)
        img = np.concatenate(rows + [glow_row], axis=0)
        Image.fromarray((np.clip(img, 0, 1) * 255).astype(np.uint8)).resize((CELL * 4, CELL * 6), Image.NEAREST).save(sys.argv[1])


if __name__ == "__main__":
    main()
