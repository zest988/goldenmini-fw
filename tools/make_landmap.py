#!/usr/bin/env python3
"""Rasterize Natural Earth 1:110m land (public domain) into ats-mini/LandMap.h.

Usage: python3 tools/make_landmap.py ne_110m_land.geojson
Source: https://github.com/nvkelso/natural-earth-vector (geojson/ne_110m_land.geojson)
"""
import json, pathlib, sys
from PIL import Image, ImageDraw

W, H = 720, 360   # 0.5 degree cells
data = json.load(open(sys.argv[1]))
im = Image.new("1", (W, H), 0)
draw = ImageDraw.Draw(im)
project = lambda ring: [((lon + 180) / 360 * W, (90 - lat) / 180 * H) for lon, lat in ring]
for f in data["features"]:
    g = f["geometry"]
    for poly in (g["coordinates"] if g["type"] == "MultiPolygon" else [g["coordinates"]]):
        draw.polygon(project(poly[0]), fill=1)
        for hole in poly[1:]:
            draw.polygon(project(hole), fill=0)
bits = im.tobytes()
rows = "\n".join("  " + ",".join("0x%02X" % b for b in bits[i:i + 24]) + "," for i in range(0, len(bits), 24))
out = pathlib.Path(__file__).resolve().parent.parent / "ats-mini" / "LandMap.h"
out.write_text(f"""// World land mask, 0.5 degree cells (720 x 360), equirectangular from 180W/90N.
// Generated from Natural Earth 1:110m land (public domain) by tools/make_landmap.py.
#ifndef LAND_MAP_H
#define LAND_MAP_H

#include <stdint.h>

static constexpr int LAND_W = {W}, LAND_H = {H};
static const uint8_t LAND_BITS[{len(bits)}] = {{
{rows}
}};

static inline bool landAt(float lat, float lon)
{{
  int x = (int)((lon + 180.0f) * 2.0f), y = (int)((90.0f - lat) * 2.0f);
  if(x < 0) x += LAND_W;
  if(x >= LAND_W) x -= LAND_W;
  if(y < 0 || y >= LAND_H) return false;
  return LAND_BITS[y * (LAND_W / 8) + (x >> 3)] & (0x80 >> (x & 7));
}}

#endif
""")
print("wrote", out)
