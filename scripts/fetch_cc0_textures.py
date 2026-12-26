#!/usr/bin/env python3
"""Reproducibly fetch and optimize curated CC0 1.0 PBR textures from ambientCG.

Outputs 1024x1024 sRGB albedo JPGs under textures/*.jpg (automatically downscaled
at runtime on lower-tier devices via TerrainMeshGpuConverter::toRgba8Texture:
512px Android TV, 1024px Android phone / balanced desktop).
"""

import io
import json
import os
import urllib.request
import zipfile
from PIL import Image, ImageEnhance

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEX_DIR = os.path.join(REPO_ROOT, "textures")
UA = {"User-Agent": "KinetiqoTrainerAssetFetcher/1.0"}

# (output_name, ambientCG_id, rgb_tint_multiplier, contrast_boost)
ASSETS = [
    ("asphalt_road", "Asphalt012", None, None),
    ("gravel_road", "Gravel023", (0.70, 0.67, 0.62), None),
    ("dirt_trail", "Ground037", None, None),
    ("grass_meadow", "Grass001", None, 1.05),
    ("field_crop", "Grass008", (1.06, 1.00, 0.86), 1.04),
    ("forest_floor", "Ground068", None, None),
    ("rock_cliff", "Rock030", (1.06, 1.04, 1.00), 1.08),
    ("building_roof", "RoofingTiles012A", None, 1.18),
    ("building_roof_slate", "RoofingTiles002", (1.15, 1.15, 1.18), 1.08),
    ("tree_bark", "Bark001", (0.72, 0.60, 0.48), 1.05),
]


def fetch_maps(asset_id: str) -> tuple[Image.Image, Image.Image]:
    api = f"https://ambientcg.com/api/v2/full_json?id={asset_id}&include=downloadData"
    with urllib.request.urlopen(urllib.request.Request(api, headers=UA), timeout=30) as resp:
        found = json.loads(resp.read().decode("utf-8")).get("foundAssets", [])
    if not found:
        raise RuntimeError(f"ambientCG asset not found: {asset_id}")
    downloads = found[0]["downloadFolders"]["default"]["downloadFiletypeCategories"]["zip"]["downloads"]
    pick = next((d for d in downloads if d["attribute"] == "1K-JPG"), downloads[0])
    with urllib.request.urlopen(urllib.request.Request(pick["downloadLink"], headers=UA), timeout=60) as resp:
        blob = resp.read()
    color_img = None
    normal_img = None
    with zipfile.ZipFile(io.BytesIO(blob)) as zf:
        for entry in zf.namelist():
            if entry.endswith("_Color.jpg"):
                color_img = Image.open(io.BytesIO(zf.read(entry))).convert("RGB")
            elif entry.endswith("_NormalGL.jpg"):
                normal_img = Image.open(io.BytesIO(zf.read(entry))).convert("RGB")
    if color_img is None or normal_img is None:
        raise RuntimeError(f"Missing _Color.jpg or _NormalGL.jpg in {asset_id} archive")
    return color_img, normal_img


def apply_tint(im: Image.Image, r: float, g: float, b: float) -> Image.Image:
    cr, cg, cb = im.split()
    cr = cr.point(lambda v: min(255, int(v * r + 0.5)))
    cg = cg.point(lambda v: min(255, int(v * g + 0.5)))
    cb = cb.point(lambda v: min(255, int(v * b + 0.5)))
    return Image.merge("RGB", (cr, cg, cb))


def main() -> None:
    os.makedirs(TEX_DIR, exist_ok=True)
    for out_name, asset_id, tint, contrast in ASSETS:
        raw_color, raw_normal = fetch_maps(asset_id)
        im = raw_color.resize((1024, 1024), Image.LANCZOS)
        if tint:
            im = apply_tint(im, *tint)
        if contrast:
            im = ImageEnhance.Contrast(im).enhance(contrast)
        dest = os.path.join(TEX_DIR, f"{out_name}.png")
        im.quantize(
            colors=256,
            method=Image.Quantize.FASTOCTREE,
            dither=Image.Dither.FLOYDSTEINBERG,
        ).save(dest, "PNG", optimize=True)
        norm_dest = os.path.join(TEX_DIR, f"{out_name}_normal.png")
        raw_normal.resize((512, 512), Image.LANCZOS).quantize(
            colors=128,
            method=Image.Quantize.FASTOCTREE,
            dither=Image.Dither.NONE,
        ).save(norm_dest, "PNG", optimize=True)
        print(
            f"{out_name}.png ({os.path.getsize(dest) // 1024} KB) + "
            f"{out_name}_normal.png ({os.path.getsize(norm_dest) // 1024} KB) <- {asset_id}"
        )


if __name__ == "__main__":
    main()
