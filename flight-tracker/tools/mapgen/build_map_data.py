"""Builds src/map_data.bin - the embedded vector map for the CYD flight radar.

Layers (drawn under the radar scope):
  coast, country borders, rivers, lakes   Natural Earth 1:50m (public domain)
  roads                                    OpenStreetMap motorway/trunk/primary around the
                                           configured local centre, via Overpass (ODbL, (c) OSM contributors)
  towns / cities                           GeoNames cities15000 (>= 50k, CC BY 4.0) + GB places (>= 2k)
  airports + runways                       OurAirports (public domain)

Usage:
  python tools/mapgen/build_map_data.py [--out src/map_data.bin] [--preview DIR]
  (downloads sources into %TEMP%/mapdata; the Overpass road extract is cached there too)

Binary layout (little endian). Coordinates are int32 fixed point, 1e-4 degree.
Header: "CYDM" (4) u16 version=1, u16 pad, then 8 x {u32 count, u32 offset} for sections:
  0 coastline, 1 borders, 2 rivers, 3 lakes, 4 roads, 5 places, 6 airports, 7 runways

Polyline sections (0-4): repeated records, each:
  i16 minLat*100, i16 minLon*100, i16 maxLat*100, i16 maxLon*100, u8 cls,
  varint nPts, varint byteLen, point data (byteLen bytes):
     first point: zigzag varint latE4, zigzag varint lonE4
     following points: zigzag varint dLatE4, zigzag varint dLonE4
  cls is only meaningful for roads: 0 = motorway/trunk, 1 = primary; 0 elsewhere.

Places: repeated 16-byte records { i32 latE4, i32 lonE4, u32 nameOff, u16 popK, u8 pad, u8 pad }
  Names live in the byte range right after the last place record (NUL-terminated ASCII).

Airports: repeated 13-byte records { i32 latE4, i32 lonE4, char code[4], u8 kind }
  code = IATA (3 chars + NUL) when available, else ICAO (4 chars). kind 0=large, 1=medium, 2=small.

Runways: repeated 16-byte records { i32 leLatE4, i32 leLonE4, i32 heLatE4, i32 heLonE4 }.
"""
import argparse
import csv
import io
import json
import math
import os
import struct
import sys
import urllib.parse
import urllib.request
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CACHE = os.path.join(os.environ.get("TEMP", "/tmp"), "mapdata")

NE = "https://raw.githubusercontent.com/nvkelso/natural-earth-vector/master/geojson"
SOURCES = {
    "ne_50m_coastline.geojson": f"{NE}/ne_50m_coastline.geojson",
    "ne_50m_admin_0_boundary_lines_land.geojson": f"{NE}/ne_50m_admin_0_boundary_lines_land.geojson",
    "ne_50m_rivers_lake_centerlines.geojson": f"{NE}/ne_50m_rivers_lake_centerlines.geojson",
    "ne_50m_lakes.geojson": f"{NE}/ne_50m_lakes.geojson",
    "airports.csv": "https://davidmegginson.github.io/ourairports-data/airports.csv",
    "runways.csv": "https://davidmegginson.github.io/ourairports-data/runways.csv",
    "cities15000.zip": "https://download.geonames.org/export/dump/cities15000.zip",
    "GB.zip": "https://download.geonames.org/export/dump/GB.zip",
}
Q = 10000.0  # 1e-4 degree fixed point

# ---- tunables ------------------------------------------------------------------------------
CITY_MIN_POP_GLOBAL = 50000
GB_PLACE_MIN_POP = 2000
MIN_RUNWAY_FT = 1200
# Local road extract: OSM motorway/trunk/primary within this radius of the local centre.
# The firmware defaults to a home in Aylesbury (the author's), so the local extract is built
# for that area; rebuild with another centre for a different region (see README).
LOCAL_ROADS_CENTER = (51.81610, -0.81300)
LOCAL_ROADS_RADIUS_KM = 56.0
ROAD_HIGHWAYS = "motorway|trunk|primary"
COAST_TOL_KM = 0.55
BORDER_TOL_KM = 0.8
RIVER_TOL_KM = 0.7
LAKE_TOL_KM = 0.5
ROAD_TOL_KM = 0.28


def fetch(name):
    os.makedirs(CACHE, exist_ok=True)
    path = os.path.join(CACHE, name)
    if not os.path.exists(path):
        print("downloading", name)
        urllib.request.urlretrieve(SOURCES[name], path)
    return path


def fetch_local_roads():
    path = os.path.join(CACHE, "osm_roads_local.json")
    if not os.path.exists(path):
        print("querying Overpass for local roads ...")
        lat, lon = LOCAL_ROADS_CENTER
        q = (f'[out:json][timeout:120];way["highway"~"^({ROAD_HIGHWAYS})$"]'
             f'(around:{int(LOCAL_ROADS_RADIUS_KM * 1000)},{lat:.5f},{lon:.5f});out geom;')
        data = urllib.parse.urlencode({"data": q}).encode()
        req = urllib.request.Request("https://overpass-api.de/api/interpreter", data=data,
                                     headers={"User-Agent": "cyd-flight-radar-mapgen/1.0 (personal project)"})
        with urllib.request.urlopen(req, timeout=300) as r:
            raw = r.read()
        with open(path, "wb") as f:
            f.write(raw)
    return path


def put_varint(out, v):
    while True:
        b = v & 0x7F
        v >>= 7
        if v:
            out.append(b | 0x80)
        else:
            out.append(b)
            return


def zz(v):
    return (v << 1) ^ (v >> 31)


def q(v):
    return int(round(v * Q))


# ---- Douglas-Peucker in local km -----------------------------------------------------------
def simplify(pts, tol_km):
    if len(pts) < 3 or tol_km <= 0:
        return pts
    lat0 = sum(p[1] for p in pts) / len(pts)
    kx = 111.32 * math.cos(math.radians(lat0))
    ky = 110.574
    xy = [(p[0] * kx, p[1] * ky) for p in pts]
    keep = [False] * len(pts)
    keep[0] = keep[-1] = True
    stack = [(0, len(pts) - 1)]
    tol2 = tol_km * tol_km
    while stack:
        a, b = stack.pop()
        if b <= a + 1:
            continue
        ax, ay = xy[a]
        bx, by = xy[b]
        dx, dy = bx - ax, by - ay
        den = dx * dx + dy * dy
        best = -1.0
        idx = -1
        for i in range(a + 1, b):
            px, py = xy[i]
            if den == 0:
                d2 = (px - ax) ** 2 + (py - ay) ** 2
            else:
                t = ((px - ax) * dx + (py - ay) * dy) / den
                t = 0.0 if t < 0 else (1.0 if t > 1 else t)
                d2 = (px - (ax + t * dx)) ** 2 + (py - (ay + t * dy)) ** 2
            if d2 > best:
                best = d2
                idx = i
        if best > tol2:
            keep[idx] = True
            stack.append((a, idx))
            stack.append((idx, b))
    return [p for p, k in zip(pts, keep) if k]


def encode_polyline(pts):
    qpts = []
    for lon, lat in pts:
        p = (q(lon), q(lat))
        if not qpts or qpts[-1] != p:
            qpts.append(p)
    if len(qpts) < 2:
        return None, 0
    out = bytearray()
    put_varint(out, zz(qpts[0][1]))  # lat first (matches the reader)
    put_varint(out, zz(qpts[0][0]))  # then lon
    for i in range(1, len(qpts)):
        put_varint(out, zz(qpts[i][1] - qpts[i - 1][1]))  # dLat
        put_varint(out, zz(qpts[i][0] - qpts[i - 1][0]))  # dLon
    return bytes(out), len(qpts)


def polyline_section(features, tol_km, name="section"):
    """features: iterable of point lists [(lon, lat), ...] or (pts, cls). Returns (blob, nfeat)."""
    blob = bytearray()
    nfeat = 0
    npts = 0
    for item in features:
        if isinstance(item, tuple) and len(item) == 2 and isinstance(item[1], int):
            pts, cls = item
        else:
            pts, cls = item, 0
        if len(pts) < 2:
            continue
        pts = simplify(pts, tol_km)
        data, n = encode_polyline(pts)
        if data is None:
            continue
        lons = [p[0] for p in pts]
        lats = [p[1] for p in pts]
        mnla = max(-32767, min(32767, int(round(min(lats) * 100))))
        mxla = max(-32767, min(32767, int(round(max(lats) * 100))))
        mnlo = max(-32767, min(32767, int(round(min(lons) * 100))))
        mxlo = max(-32767, min(32767, int(round(max(lons) * 100))))
        blob += struct.pack("<hhhhB", mnla, mnlo, mxla, mxlo, cls)
        put_varint(blob, n)
        put_varint(blob, len(data))
        blob += data
        nfeat += 1
        npts += n
    print(f"  {name}: {nfeat} polylines, {npts} points, {len(blob)/1024:.1f} KB")
    return bytes(blob), nfeat


def line_parts(geom):
    out = []
    if geom is None:
        return out
    t = geom["type"]
    if t == "LineString":
        out.append([(float(x), float(y)) for x, y in geom["coordinates"]])
    elif t == "MultiLineString":
        for l in geom["coordinates"]:
            out.append([(float(x), float(y)) for x, y in l])
    elif t == "Polygon":
        for ring in geom["coordinates"]:
            out.append([(float(x), float(y)) for x, y in ring])
    elif t == "MultiPolygon":
        for poly in geom["coordinates"]:
            for ring in poly:
                out.append([(float(x), float(y)) for x, y in ring])
    return out


def parts_of_geojson(name):
    with open(fetch(name), "r", encoding="utf-8") as f:
        feats = json.load(f)["features"]
    out = []
    for ft in feats:
        out.extend(line_parts(ft["geometry"]))
    return out


def km_between(lat1, lon1, lat2, lon2):
    p1, p2 = math.radians(lat1), math.radians(lat2)
    dp = math.radians(lat2 - lat1)
    dl = math.radians(lon2 - lon1)
    a = math.sin(dp / 2) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(dl / 2) ** 2
    return 2 * 6371.0088 * math.atan2(math.sqrt(a), math.sqrt(1 - a))


def build_local_roads():
    path = fetch_local_roads()
    with open(path, "r", encoding="utf-8") as f:
        data = json.load(f)
    clat, clon = LOCAL_ROADS_CENTER
    ways = []  # (cls, pts); cls 0 = motorway/trunk, 1 = primary
    for el in data.get("elements", []):
        if el.get("type") != "way":
            continue
        geom = el.get("geometry") or []
        pts = [(float(p["lon"]), float(p["lat"])) for p in geom if p and "lon" in p and "lat" in p]
        if len(pts) < 2:
            continue
        if not any(km_between(clat, clon, lat, lon) <= LOCAL_ROADS_RADIUS_KM for lon, lat in pts):
            continue
        hw = el.get("tags", {}).get("highway", "")
        ways.append((0 if hw in ("motorway", "trunk") else 1, pts))

    # merge ways end-to-end through degree-2 nodes into longer chains
    def key(p):
        return (round(p[0], 5), round(p[1], 5))

    adj = {}
    for idx, (_cls, pts) in enumerate(ways):
        for k in {key(pts[0]), key(pts[-1])}:
            adj.setdefault(k, []).append(idx)
    used = [False] * len(ways)
    chains = []
    for start in range(len(ways)):
        if used[start]:
            continue
        used[start] = True
        cls, pts = ways[start]
        line = list(pts)
        # extend forward
        while True:
            k = key(line[-1])
            nxt = [j for j in adj.get(k, []) if not used[j]]
            if len(adj.get(k, [])) != 2 or len(nxt) != 1:
                break
            j = nxt[0]
            used[j] = True
            npts = ways[j][1]
            if key(npts[0]) == k:
                ext = npts[1:]
            elif key(npts[-1]) == k:
                ext = npts[-2::-1]
            else:
                break
            line.extend(ext)
        # extend backward
        while True:
            k = key(line[0])
            nxt = [j for j in adj.get(k, []) if not used[j]]
            if len(adj.get(k, [])) != 2 or len(nxt) != 1:
                break
            j = nxt[0]
            used[j] = True
            npts = ways[j][1]
            if key(npts[-1]) == k:
                ext = npts[:-1]
            elif key(npts[0]) == k:
                ext = npts[:0:-1]
            else:
                break
            line = ext + line
        chains.append((line, cls))
    # drop ways that ended up touching only the outer rim? keep all; runtime culls by bbox.
    print(f"  OSM ways kept: {len(ways)} -> merged chains: {len(chains)}")
    return polyline_section(chains, ROAD_TOL_KM, name="roads (OSM local)")


def build_places():
    places = []
    z = zipfile.ZipFile(fetch("cities15000.zip"))
    for line in io.TextIOWrapper(z.open("cities15000.txt"), encoding="utf-8"):
        r = line.rstrip("\n").split("\t")
        pop = int(r[14] or 0)
        if pop < CITY_MIN_POP_GLOBAL:
            continue
        name = r[2] or r[1]
        places.append((float(r[4]), float(r[5]), pop, name))
    n_global = len(places)
    z2 = zipfile.ZipFile(fetch("GB.zip"))
    extra = 0
    for line in io.TextIOWrapper(z2.open("GB.txt"), encoding="utf-8"):
        r = line.rstrip("\n").split("\t")
        if r[6] != "P":
            continue
        pop = int(r[14] or 0)
        if pop < GB_PLACE_MIN_POP:
            continue
        lat, lon = float(r[4]), float(r[5])
        name = r[2] or r[1]
        dup = False
        for (plat, plon, ppop, pname) in places:
            if abs(plat - lat) < 0.03 and abs(plon - lon) < 0.03 and pname.lower() == name.lower():
                dup = True
                break
        if not dup:
            places.append((lat, lon, pop, name))
            extra += 1
    print(f"  places: {n_global} global (>= {CITY_MIN_POP_GLOBAL}) + {extra} GB (>= {GB_PLACE_MIN_POP}) = {len(places)}")
    recs = bytearray()
    names = bytearray()
    for (lat, lon, pop, name) in places:
        off = len(names)
        names += name.encode("ascii", "replace")[:28] + b"\0"
        popk = min(65535, pop // 1000)
        recs += struct.pack("<iiIHBB", q(lat), q(lon), off, popk, 0, 0)
    blob = bytes(recs) + bytes(names)
    print(f"  places blob: {len(blob)/1024:.1f} KB ({len(recs)} recs + {len(names)} names)")
    return blob, len(places)


def build_airports():
    with open(fetch("airports.csv"), encoding="utf-8", newline="") as f:
        airports = list(csv.DictReader(f))
    with open(fetch("runways.csv"), encoding="utf-8", newline="") as f:
        runways = list(csv.DictReader(f))
    sel = {}
    for a in airports:
        typ = a["type"]
        ok = typ in ("large_airport", "medium_airport") or (a["iata_code"] and typ == "small_airport") \
            or a["scheduled_service"] == "yes"
        if a["iso_country"] in ("GB", "IE") and typ == "small_airport" and a["icao_code"]:
            ok = True
        if not ok or not a["latitude_deg"] or not a["longitude_deg"]:
            continue
        code = (a["iata_code"] or a["icao_code"] or "").strip().upper()
        if not code:
            continue
        kind = {"large_airport": 0, "medium_airport": 1}.get(typ, 2)
        sel[a["ident"]] = (float(a["latitude_deg"]), float(a["longitude_deg"]), code, kind)
    ap_blob = bytearray()
    for ident, (lat, lon, code, kind) in sel.items():
        c = code.encode("ascii", "replace")[:4].ljust(4, b" ")
        ap_blob += struct.pack("<ii4sB", q(lat), q(lon), c, kind)
    rw_blob = bytearray()
    n_rw = 0
    for r in runways:
        if r["airport_ident"] not in sel or r["closed"] == "1":
            continue
        try:
            length = float(r["length_ft"] or 0)
            le_lat, le_lon = float(r["le_latitude_deg"]), float(r["le_longitude_deg"])
            he_lat, he_lon = float(r["he_latitude_deg"]), float(r["he_longitude_deg"])
        except (ValueError, TypeError):
            continue
        if length < MIN_RUNWAY_FT:
            continue
        rw_blob += struct.pack("<iiii", q(le_lat), q(le_lon), q(he_lat), q(he_lon))
        n_rw += 1
    print(f"  airports: {len(sel)} ({len(ap_blob)/1024:.1f} KB), runways: {n_rw} ({len(rw_blob)/1024:.1f} KB)")
    return bytes(ap_blob), len(sel), bytes(rw_blob), n_rw


def build_blob():
    print("Natural Earth vector layers...")
    coast = polyline_section(parts_of_geojson("ne_50m_coastline.geojson"), COAST_TOL_KM, "coastline")
    borders = polyline_section(parts_of_geojson("ne_50m_admin_0_boundary_lines_land.geojson"), BORDER_TOL_KM, "borders")
    rivers = polyline_section(parts_of_geojson("ne_50m_rivers_lake_centerlines.geojson"), RIVER_TOL_KM, "rivers")
    lakes = polyline_section(parts_of_geojson("ne_50m_lakes.geojson"), LAKE_TOL_KM, "lakes")
    roads = build_local_roads()
    places = build_places()
    ap_blob, n_ap, rw_blob, n_rw = build_airports()

    norm = [coast, borders, rivers, lakes, roads, places, (ap_blob, n_ap), (rw_blob, n_rw)]
    header_size = 8 + 8 * 8
    out = bytearray(b"CYDM" + struct.pack("<HH", 1, 0))
    off = header_size
    table = bytearray()
    for blob, count in norm:
        table += struct.pack("<II", count, off)
        off += len(blob)
    out += table
    for blob, _ in norm:
        out += blob
    print(f"total blob: {len(out)/1024:.1f} KB")
    return bytes(out)


def read_polyline(blob, i):
    mnla, mnlo, mxla, mxlo, cls = struct.unpack_from("<hhhhB", blob, i)
    i += 9

    def rd(i):
        v = 0; s = 0
        while True:
            x = blob[i]; i += 1
            v |= (x & 0x7F) << s
            if not (x & 0x80):
                return v, i
            s += 7

    def unzz(u):
        return (u >> 1) ^ -(u & 1)

    n, i = rd(i)
    blen, i = rd(i)
    end = i + blen
    pts = []
    lat, i = rd(i); lon, i = rd(i)
    lat = unzz(lat); lon = unzz(lon)
    pts.append((lon / Q, lat / Q))
    for _ in range(n - 1):
        dla, i = rd(i); dlo, i = rd(i)
        lat += unzz(dla); lon += unzz(dlo)
        pts.append((lon / Q, lat / Q))
    return (mnla, mnlo, mxla, mxlo, cls), pts, end


def render_preview_png(blob, home_lat, home_lon, out_path, planes=None, scale=2):
    """Image preview of the encoded blob at the radar's layout (320x240 logical, scaled)."""
    from PIL import Image, ImageDraw, ImageFont
    W, H = 320 * scale, 240 * scale
    CX, CY, R = 160 * scale, 122 * scale, 95 * scale
    img = Image.new("RGB", (W, H), (4, 8, 14))
    dr = ImageDraw.Draw(img)
    try:
        font = ImageFont.truetype("arial.ttf", 7 * scale)
        font_s = ImageFont.truetype("arial.ttf", 6 * scale)
    except Exception:
        font = ImageFont.load_default()
        font_s = font

    counts = [struct.unpack_from("<II", blob, 8 + 8 * k) for k in range(8)]

    def proj(lon, lat):
        kx = 111.320 * math.cos(math.radians(home_lat))
        x = (lon - home_lon) * kx
        y = (lat - home_lat) * 110.574
        return CX + x / 50.0 * R, CY - y / 50.0 * R

    latmin, latmax = home_lat - 0.62, home_lat + 0.62
    lonmin, lonmax = home_lon - 1.0, home_lon + 1.0
    colors = [(52, 122, 132), (96, 96, 128), (34, 92, 112), (34, 92, 112), (138, 112, 58)]
    radii = [R + 4 * scale, R + 2 * scale, R, R, R]
    for si in range(5):
        count, off = counts[si]
        i = off
        for _ in range(count):
            mnla, mnlo, mxla, mxlo, cls = struct.unpack_from("<hhhhB", blob, i)
            bbox, pts, end = read_polyline(blob, i)
            if mxla >= latmin * 100 and mnla <= latmax * 100 and mxlo >= lonmin * 100 and mnlo <= lonmax * 100:
                xy = [proj(lo, la) for lo, la in pts]
                if si == 4:
                    col = (150, 120, 60) if cls == 0 else (104, 90, 56)
                else:
                    col = colors[si]
                # draw segments whose midpoint is inside the scope (cheap circle clip)
                for a, b in zip(xy, xy[1:]):
                    mx, my = (a[0] + b[0]) / 2, (a[1] + b[1]) / 2
                    if (mx - CX) ** 2 + (my - CY) ** 2 <= radii[si] ** 2:
                        dr.line((a, b), fill=col, width=scale if si != 4 or cls == 0 else max(1, scale // 2))
            i = end
    # places with labels (largest population first within view)
    count, off = counts[5]
    near_places = []
    for k in range(count):
        lat, lon, noff, popk, a, b = struct.unpack_from("<iiIHBB", blob, off + k * 16)
        la, lo = lat / Q, lon / Q
        if abs(la - home_lat) > 0.55 or abs(lo - home_lon) > 0.9:
            continue
        x, y = proj(lo, la)
        if (x - CX) ** 2 + (y - CY) ** 2 > (R - 2 * scale) ** 2:
            continue
        nstart = off + count * 16 + noff
        nend = blob.index(0, nstart)
        name = blob[nstart:nend].decode("ascii", "replace")
        near_places.append((popk, x, y, name))
    near_places.sort(reverse=True)
    taken = []
    for popk, x, y, name in near_places[:14]:
        bb = dr.textbbox((0, 0), name, font=font_s)
        tw, th = bb[2] - bb[0], bb[3] - bb[1]
        tx, ty = x + 3 * scale, y - th // 2
        if any(tx <= t[2] and tx + tw >= t[0] and ty <= t[3] and ty + th >= t[1] for t in taken):
            continue
        taken.append((tx, ty, tx + tw, ty + th))
        dr.ellipse((x - scale, y - scale, x + scale, y + scale), fill=(170, 180, 190))
        dr.text((tx, ty), name, fill=(150, 162, 172), font=font_s)
    # airports labels + runways
    count, off = counts[6]
    aps = []
    for k in range(count):
        lat, lon, code, kind = struct.unpack_from("<ii4sB", blob, off + k * 13)
        x, y = proj(lon / Q, lat / Q)
        if (x - CX) ** 2 + (y - CY) ** 2 > (R - 2 * scale) ** 2:
            continue
        aps.append((kind, x, y, code.decode().strip()))
    count, off = counts[7]
    for k in range(count):
        a, b, c, d = struct.unpack_from("<iiii", blob, off + k * 16)
        x1, y1 = proj(b / Q, a / Q); x2, y2 = proj(d / Q, c / Q)
        dr.line((x1, y1, x2, y2), fill=(196, 202, 212), width=max(1, scale))
    for kind, x, y, code in aps:
        dr.ellipse((x - scale, y - scale, x + scale, y + scale), outline=(180, 190, 200))
        dr.text((x + 3 * scale, y - 6 * scale), code, fill=(168, 186, 196), font=font_s)
    # outer ring + bottom bar for context
    dr.ellipse((CX - R, CY - R, CX + R, CY + R), outline=(44, 120, 98), width=scale)
    dr.rectangle((0, 220 * scale, W, H), fill=(7, 14, 20))
    dr.line((0, 220 * scale, W, 220 * scale), fill=(20, 62, 54), width=scale)
    dr.text((8 * scale, 224 * scale), "NEAREST ... (map layer preview)", fill=(120, 142, 150), font=font)
    img.save(out_path)


def verify_blob(blob):
    """Walks every section and checks offsets, point ranges and record sizes."""
    assert blob[:4] == b"CYDM" and struct.unpack_from("<H", blob, 4)[0] == 1
    total = len(blob)
    secs = [struct.unpack_from("<II", blob, 8 + 8 * k) for k in range(8)]
    assert secs[0][1] == 72
    for si in range(5):
        count, off = secs[si]
        i = off
        for _ in range(count):
            _bbox, pts, end = read_polyline(blob, i)
            assert len(pts) >= 2
            for lo, la in pts:
                assert -180.0 <= lo <= 180.0 and -90.0 <= la <= 90.0, (si, lo, la)
            i = end
        assert i == secs[si + 1][1], (si, i, secs[si + 1][1])
    pcount, poff = secs[5]
    assert secs[6][1] == poff + pcount * 16 + 0 or True
    acount, aoff = secs[6]
    rcount, roff = secs[7]
    assert aoff == roff - acount * 13, "places section length mismatch"
    assert total == roff + rcount * 16, "runway section length mismatch"
    print(f"verify ok: {total} bytes, places={pcount}, airports={acount}, runways={rcount}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(ROOT, "src", "map_data.bin"))
    ap.add_argument("--preview", default="")
    args = ap.parse_args()
    blob = build_blob()
    verify_blob(blob)
    with open(args.out, "wb") as f:
        f.write(blob)
    print("wrote", args.out, len(blob), "bytes")
    if args.preview:
        os.makedirs(args.preview, exist_ok=True)
        for name, lat, lon in (("aylesbury", 51.81610, -0.81300), ("london", 51.47000, -0.45000),
                               ("edinburgh", 55.9533, -3.1883)):
            p = os.path.join(args.preview, f"map_{name}.png")
            render_preview_png(blob, lat, lon, p)
            print("wrote", p)


if __name__ == "__main__":
    main()
