#!/usr/bin/env python3
"""Build a lighter Galaxpel skin from a native Osirus Plugin Skins folder."""

import argparse
import hashlib
import json
import shutil
from functools import lru_cache
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont


CAPTION_FONT = Path(__file__).with_name("fonts") / "TitilliumWeb-SemiBold.ttf"


class RepeatedKeys(dict):
    """Round-trip the duplicate version fields in the native knob overlay."""

    def __init__(self, pairs):
        super().__init__(pairs)
        self.pairs = pairs

    def items(self):
        return self.pairs


def preserve_keys(pairs):
    obj = dict(pairs)
    return obj if len(obj) == len(pairs) else RepeatedKeys(pairs)


def page_regions(image):
    """Cut out large flat regions and keep the surrounding art at full resolution."""
    grid = 8
    min_flat_area = 12_288
    xs = [*range(0, image.width, grid), image.width]
    ys = [*range(0, image.height, grid), image.height]
    rows = []
    for top, bottom in zip(ys, ys[1:]):
        row = []
        for left, right in zip(xs, xs[1:]):
            colours = image.crop((left, top, right, bottom)).getcolors(1)
            row.append(colours[0][1] if colours else None)
        rows.append(row)

    def partition(left, top, right, bottom):
        best_area = min_flat_area - 1
        best = None
        for first_row in range(top, bottom):
            colours = rows[first_row][left:right]
            for last_row in range(first_row, bottom):
                if last_row > first_row:
                    colours = [a if a == b else None for a, b in zip(colours, rows[last_row][left:right])]
                if not any(colours):
                    break
                start = left
                for end, next_colour in enumerate(colours[1:] + [None], left + 1):
                    colour = colours[end - left - 1]
                    if colour == next_colour:
                        continue
                    area = (xs[end] - xs[start]) * (ys[last_row + 1] - ys[first_row])
                    if colour is not None and area > best_area:
                        best_area = area
                        best = (start, first_row, end, last_row + 1, colour)
                    start = end
        if best is None:
            yield (xs[left], ys[top], xs[right], ys[bottom]), None
            return

        x0, y0, x1, y1, colour = best
        yield (xs[x0], ys[y0], xs[x1], ys[y1]), colour
        for rect in ((left, top, right, y0), (left, y0, x0, y1), (x1, y0, right, y1), (left, y1, right, bottom)):
            if rect[0] < rect[2] and rect[1] < rect[3]:
                yield from partition(*rect)

    return partition(0, 0, len(xs) - 1, len(ys) - 1)


def menu_regions(image):
    """Keep rounded corners and the title as art, and draw the flat body natively."""
    width, height = image.size
    top, bottom = 44, height - 8
    if width <= 4 or bottom <= top:
        yield from page_regions(image)
        return
    interior = (2, top, width - 2, bottom)
    colours = image.crop(interior).getcolors(1)
    if not colours or colours[0][1][3] != 255:
        yield from page_regions(image)
        return

    yield (0, 0, width, top), None
    yield (0, bottom, width, height), None
    yield interior, colours[0][1]
    for left, right in ((0, 2), (width - 2, width)):
        rect = (left, top, right, bottom)
        edge = image.crop(rect).getcolors(1)
        yield rect, edge[0][1] if edge and edge[0][1][3] == 255 else None


def decoration(children, colour="0"):
    fill = {"version": 1, "colour": colour, "image": ""}
    return {
        "version": 2,
        "actions": [],
        "backgroundData": {"version": 1, "focussed": fill, "unfocussed": fill},
        "ignoreMousePresses": True,
        "disableCoarseDataWheel": False,
        "componentsData": children,
    }


def art_entry(rect, kind, data):
    left, top, right, bottom = rect
    return {
        "version": 2,
        "componentData": {"version": 1, "name": f"art {left} {top}", "type": kind, "data": data},
        "handle remapping": {"version": 1, "map": []},
        "bounds": {
            "version": 1, "acceptsHWFocus": "No", "showWhenDataModelInvalid": "Show", "whenVisible": "Always",
            "boundsType": "Absolute", "bounds": f"{left} {top} {right - left} {bottom - top}",
        },
    }


def image_data(name):
    return {"version": 2, "imageType": "Regular", "colour": "0", "image": name}


@lru_cache(maxsize=16)
def caption_font(height):
    # Match the scale used by make_tui.py's Titillium preview.
    return ImageFont.truetype(str(CAPTION_FONT), max(1, int(height * 0.66 * 1.25)))


def build(source, destination):
    tui = json.loads((source / "TUI.json").read_text(encoding="utf-8"), object_pairs_hook=preserve_keys)
    page_data = tui["pageData"]
    definitions = page_data["componentDefinitions"]["localComponentDefinitions"]
    new_definitions = {}
    replaced = {}
    destination.mkdir(parents=True, exist_ok=True)
    if any(destination.iterdir()):
        raise ValueError(f"Destination must be empty: {destination}")

    def save_art(image, prefix):
        digest = hashlib.sha256(image.tobytes()).hexdigest()[:24]
        name = f"{prefix}_{image.width}x{image.height}_{digest}.png"
        file = destination / name
        if not file.exists():
            image.save(file)
        return name

    def replace_backdrop(entry):
        data = entry["componentData"]
        original = data["data"]["image"]
        if original in replaced:
            data.update(type=replaced[original], data={"version": 1, "handleName": "Invalid"})
            return
        with Image.open(source / original) as source_image:
            image = source_image.convert("RGBA")
        children = []
        regions = menu_regions(image) if data["name"] == "panel" else page_regions(image)
        for rect, colour in regions:
            if colour is not None and colour[3] == 255:
                r, g, b, a = colour
                argb = f"{a:02x}{r:02x}{g:02x}{b:02x}"
                kind = f"galaxpel fill {argb}"
                new_definitions.setdefault(kind, decoration([], argb))
                children.append(art_entry(rect, kind, {"version": 1, "handleName": "Invalid"}))
            else:
                name = save_art(image.crop(rect), "art")
                children.append(art_entry(rect, "Image", image_data(name)))

        kind = f"galaxpel backdrop {Path(original).stem}"
        new_definitions[kind] = decoration(children)
        replaced[original] = kind
        data.update(type=kind, data={"version": 1, "handleName": "Invalid"})

    def replace_caption(entry):
        # MPC does not render fixed Label text with handle Invalid; keep the label's hit area transparent.
        data = entry["componentData"]
        original = data["data"]
        x, y, width, height = map(int, entry["bounds"]["bounds"].split())
        style = original["textStyle"]
        argb = style["colour"]
        colour = tuple(bytes.fromhex(argb[2:] + argb[:2]))
        image = Image.new("RGBA", (width, height))
        ImageDraw.Draw(image).text((width / 2, height / 2), original["text"], font=caption_font(style["font"]["height"]),
                                   fill=colour, anchor="mm")
        bbox = image.getbbox()
        if bbox is None:
            return
        left, top, right, bottom = bbox
        name = save_art(image.crop(bbox), "caption")
        data.update(type="Image", data=image_data(name))
        entry["bounds"]["bounds"] = f"{x + left} {y + top} {right - left} {bottom - top}"

    for tab in page_data["tabs"]:
        for entry in tab["componentDefinition"]["componentsData"]:
            data = entry["componentData"]
            if data["type"] == "Image" and data["name"] in ("bg", "kb panel"):
                replace_backdrop(entry)
    for definition in definitions:
        if not (definition["key"].startswith(("list_", "menu ")) or definition["key"] == "favourite keyboard"):
            continue
        for entry in definition["value"]["componentsData"]:
            data = entry["componentData"]
            if data["type"] == "Image" and data["name"] in ("panel", "kb panel"):
                replace_backdrop(entry)
            elif definition["key"].endswith("_captions") and data["type"] == "Label" and data["data"]["type"] == "Text":
                replace_caption(entry)

    if not replaced:
        raise ValueError("No native Osirus backdrops found")
    definitions.extend({"key": key, "value": value} for key, value in new_definitions.items())

    for path in source.iterdir():
        if path.is_file() and path.name != "TUI.json" and path.name not in replaced:
            shutil.copyfile(path, destination / path.name)
    (destination / "TUI.json").write_text(json.dumps(tui, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"Rebuilt {len(replaced)} backdrops in {destination}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="native Osirus Plugin Skins folder")
    parser.add_argument("destination", type=Path, help="new or empty output folder")
    args = parser.parse_args()
    build(args.source, args.destination)


if __name__ == "__main__":
    main()
