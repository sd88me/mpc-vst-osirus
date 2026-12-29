#!/usr/bin/env python3
"""Compare packaged PNG sizes and one RGBA surface per asset."""

import argparse
import json
from pathlib import Path
from struct import unpack


def inventory(skin):
    images = []
    for path in sorted(skin.rglob("*.png")):
        with path.open("rb") as image:
            header = image.read(24)
        if len(header) != 24 or header[:16] != b"\x89PNG\r\n\x1a\n\x00\x00\x00\x0dIHDR":
            raise ValueError(f"Invalid PNG header in {path}")
        width, height = unpack(">II", header[16:])
        images.append({"path": path.relative_to(skin).as_posix(), "width": width, "height": height,
                       "png_bytes": path.stat().st_size, "rgba_bytes": width * height * 4})
    if not images:
        raise ValueError(f"No PNGs found in {skin}")
    strips = [asset for asset in images if Path(asset["path"]).name.startswith("knob_galaxpel")]
    return {"skin": str(skin), "png_count": len(images), "png_bytes": sum(asset["png_bytes"] for asset in images),
            "rgba_bytes": sum(asset["rgba_bytes"] for asset in images),
            "knob_filmstrips": [{**asset, "square_frames": asset["height"] // asset["width"]}
                                for asset in strips if asset["width"] and asset["height"] % asset["width"] == 0],
            "largest_surfaces": sorted(images, key=lambda asset: asset["rgba_bytes"], reverse=True)[:5]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("skin", type=Path, nargs="+", help="one or more generated Plugin Skins directories")
    args = parser.parse_args()
    try:
        result = [inventory(skin) for skin in args.skin]
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
