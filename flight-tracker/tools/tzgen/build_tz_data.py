"""Builds src/tz_data.bin - the embedded time zone lookup blob for the CYD flight radar.

Converts a latitude/longitude to a time zone and its POSIX TZ rule, so the firmware can call
configTzTime() automatically after a location is entered (DST included, no network service).

Sources:
  zone boundaries   timezone-boundary-builder "same since 1970" (zone1970.tab grouping),
                    https://github.com/evansiroky/timezone-boundary-builder (ODbL; data from
                    OpenStreetMap, (c) OpenStreetMap contributors)
  POSIX TZ rules    IANA time zone database, from the TZif footers in the PyPI `tzdata` wheel
                    (public domain)

Usage:
  python tools/tzgen/build_tz_data.py [--out src/tz_data.bin] [--tol-km 1.0]
  (downloads are cached in %TEMP%/tzdata)

Blob layout (little endian):
  header 32 bytes:
    0  "CYDT"
    4  u16 version (1)
    6  u16 zone count
    8  u32 zone table offset (32)
    12 u32 strings offset
    16 u32 strings length
    20 u32 total size
    24 u32 zone boundary release (year*10 + letter, e.g. 2026f -> 20266)
    28 u32 reserved
  zone table: zone count * 24 bytes
    int16 minLat, minLon, maxLat, maxLon   (degrees * 100; bbox of all rings)
    u32 rings offset (absolute)
    u32 name offset (absolute, NUL-terminated IANA name)
    u32 posix offset (absolute, NUL-terminated POSIX TZ string)
    u16 ring count
    u16 reserved
  ring record:
    int16 minLat, minLon, maxLat, maxLon   (degrees * 100; padded by 1 unit)
    varint point count (>= 3, ring closed implicitly)
    varint payload byte length
    payload: zigzag varint qLat0, qLon0 (degrees * 1000), then per point zigzag varint
             dLat, dLon. A point is inside a zone if the number of its rings containing it
             (even-odd ray casting) is odd.
"""
import argparse
import io
import json
import math
import os
import struct
import sys
import urllib.request
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CACHE = os.path.join(os.environ.get("TEMP", "/tmp"), "tzdata")

BOUNDARY_RELEASE = "2026f"
BOUNDARY_URL = ("https://github.com/evansiroky/timezone-boundary-builder/releases/download/"
                f"{BOUNDARY_RELEASE}/timezones-1970.geojson.zip")
BOUNDARY_ZIP = f"timezones-1970-{BOUNDARY_RELEASE}.geojson.zip"
TZDATA_PYPI = "https://pypi.org/pypi/tzdata/json"

Q = 1000          # payload coordinate units per degree (0.001 deg)
BBOX_Q = 100      # bbox units per degree (0.01 deg)
DEFAULT_TOL_KM = 1.0


def fetch(url, name):
    os.makedirs(CACHE, exist_ok=True)
    path = os.path.join(CACHE, name)
    if not os.path.exists(path):
        print(f"downloading {url}")
        req = urllib.request.Request(url, headers={"User-Agent": "cyd-flight-tracker-tzgen/1.0"})
        with urllib.request.urlopen(req, timeout=240) as r, open(path, "wb") as f:
            while True:
                chunk = r.read(1 << 16)
                if not chunk:
                    break
                f.write(chunk)
    return path


def fetch_tzdata_wheel():
    with urllib.request.urlopen(TZDATA_PYPI, timeout=60) as r:
        meta = json.load(r)
    version = meta["info"]["version"]
    wheel = None
    for u in meta["urls"]:
        if u["filename"].endswith(".whl"):
            wheel = u
            break
    if wheel is None:
        raise RuntimeError("no tzdata wheel found on PyPI")
    return fetch(wheel["url"], wheel["filename"]), version


def posix_rules(zip_path):
    """tzid -> POSIX TZ string, read from the trailing footer of each TZif file."""
    out = {}
    with zipfile.ZipFile(zip_path) as z:
        for name in z.namelist():
            prefix = "tzdata/zoneinfo/"
            if not name.startswith(prefix) or name.endswith("/") or "__pycache__" in name:
                continue
            tzid = name[len(prefix):]
            if tzid in ("leapseconds", "tzdata.zi", "SECURITY"):
                continue
            data = z.read(name)
            if not data.startswith(b"TZif"):
                continue
            parts = data.split(b"\n")
            if len(parts) >= 2 and parts[-1] == b"":
                rule = parts[-2].decode("ascii")
                if rule:
                    out[tzid] = rule
    return out


def simplify_closed(ring, tol_km):
    """Douglas-Peucker on a closed ring (first == last), distances in local km."""
    n = len(ring)
    if n < 6 or tol_km <= 0:
        return ring
    lat0 = sum(p[1] for p in ring) / n
    kx = 111.32 * math.cos(math.radians(lat0))
    ky = 110.574
    xs = [p[0] * kx for p in ring]
    ys = [p[1] * ky for p in ring]
    keep = bytearray(n)
    keep[0] = keep[-1] = 1
    tol2 = tol_km * tol_km
    stack = [(0, n - 1)]
    while stack:
        a, b = stack.pop()
        if b <= a + 1:
            continue
        ax = xs[a]
        ay = ys[a]
        dx = xs[b] - ax
        dy = ys[b] - ay
        den = dx * dx + dy * dy
        best = -1.0
        idx = -1
        if den == 0:
            for i in range(a + 1, b):
                ex = xs[i] - ax
                ey = ys[i] - ay
                d2 = ex * ex + ey * ey
                if d2 > best:
                    best = d2
                    idx = i
        else:
            for i in range(a + 1, b):
                ex = xs[i] - ax
                ey = ys[i] - ay
                t = (ex * dx + ey * dy) / den
                if t < 0.0:
                    t = 0.0
                elif t > 1.0:
                    t = 1.0
                ddx = ex - t * dx
                ddy = ey - t * dy
                d2 = ddx * ddx + ddy * ddy
                if d2 > best:
                    best = d2
                    idx = i
        if best > tol2:
            keep[idx] = 1
            stack.append((a, idx))
            stack.append((idx, b))
    return [p for p, k in zip(ring, keep) if k]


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


def encode_ring(ring, tol_km):
    """Returns (bbox, payload, npoints) or None when the ring collapses."""
    # Tolerance shrinks for small rings (islands) so they do not vanish.
    lats = [p[1] for p in ring]
    lons = [p[0] for p in ring]
    lat_c = (min(lats) + max(lats)) / 2.0
    extent_km = max(max(lats) - min(lats), (max(lons) - min(lons)) * math.cos(math.radians(lat_c))) * 111.0
    eff_tol = min(tol_km, max(0.1, 0.15 * extent_km))
    pts = simplify_closed(ring, eff_tol)
    qpts = []
    for lon, lat in pts:
        p = (int(round(lat * Q)), int(round(lon * Q)))
        if not qpts or qpts[-1] != p:
            qpts.append(p)
    # Ring closed implicitly: drop the repeated closing point.
    if len(qpts) > 1 and qpts[0] == qpts[-1]:
        qpts.pop()
    if len(qpts) < 3:
        return None
    bbox = (min(p[1] for p in qpts) / Q, max(p[1] for p in qpts) / Q,
            min(p[0] for p in qpts) / Q, max(p[0] for p in qpts) / Q)
    payload = bytearray()
    put_varint(payload, zz(qpts[0][0]))
    put_varint(payload, zz(qpts[0][1]))
    for i in range(1, len(qpts)):
        put_varint(payload, zz(qpts[i][0] - qpts[i - 1][0]))
        put_varint(payload, zz(qpts[i][1] - qpts[i - 1][1]))
    return bbox, bytes(payload), len(qpts)


def bbox100(min_lon, max_lon, min_lat, max_lat, pad=1):
    return (max(-32767, int(math.floor(min_lat * BBOX_Q)) - pad),
            max(-32767, int(math.floor(min_lon * BBOX_Q)) - pad),
            min(32767, int(math.ceil(max_lat * BBOX_Q)) + pad),
            min(32767, int(math.ceil(max_lon * BBOX_Q)) + pad))


def build_blob(tol_km):
    boundary = fetch(BOUNDARY_URL, BOUNDARY_ZIP)
    wheel, tzdata_version = fetch_tzdata_wheel()
    rules = posix_rules(wheel)
    with zipfile.ZipFile(boundary) as z:
        gj = json.loads(z.read(z.namelist()[0]))

    zones = {}
    for ft in gj["features"]:
        tzid = ft["properties"]["tzid"]
        g = ft["geometry"]
        polys = [g["coordinates"]] if g["type"] == "Polygon" else g["coordinates"]
        rings = zones.setdefault(tzid, [])
        for poly in polys:
            for ring in poly:
                rings.append(ring)

    tzids = sorted(zones)
    missing = [t for t in tzids if t not in rules]
    if missing:
        raise RuntimeError(f"no POSIX rule for {missing}")

    # Round-trip the timezone strings from the wrapper the firmware uses; nothing to do here.
    zone_count = len(tzids)
    header_size = 32
    strings = bytearray()
    zone_table = bytearray()
    rings_blob = bytearray()
    ring_counts = []
    total_rings = 0
    total_pts = 0

    strings_off = header_size + zone_count * 24
    rings_off = None
    table_entries = []
    for tzid in tzids:
        name_off = strings_off + len(strings)
        strings += tzid.encode("ascii") + b"\x00"
        posix_off = strings_off + len(strings)
        strings += rules[tzid].encode("ascii") + b"\x00"
        table_entries.append([name_off, posix_off])

    rings_off = strings_off + len(strings)
    for idx, tzid in enumerate(tzids):
        first_ring = len(rings_blob)
        nrings = 0
        zmin_la = zmin_lo = 10**9
        zmax_la = zmax_lo = -10**9
        for ring in zones[tzid]:
            enc = encode_ring(ring, tol_km)
            if enc is None:
                continue
            (min_lo, max_lo, min_la, max_la), payload, npts = enc
            bl, bo, bt, br = bbox100(min_lo, max_lo, min_la, max_la, pad=2)
            rings_blob += struct.pack("<hhhh", bl, bo, bt, br)
            put_varint(rings_blob, npts)
            put_varint(rings_blob, len(payload))
            rings_blob += payload
            nrings += 1
            total_pts += npts
            zmin_la = min(zmin_la, min_la)
            zmax_la = max(zmax_la, max_la)
            zmin_lo = min(zmin_lo, min_lo)
            zmax_lo = max(zmax_lo, max_lo)
        if nrings == 0:
            raise RuntimeError(f"no polygons left for {tzid}")
        total_rings += nrings
        bl, bo, bt, br = bbox100(zmin_lo, zmax_lo, zmin_la, zmax_la, pad=2)
        name_off, posix_off = table_entries[idx]
        zone_table += struct.pack("<hhhhIIIHH", bl, bo, bt, br, rings_off + first_ring,
                                  name_off, posix_off, nrings, 0)

    total_size = rings_off + len(rings_blob)
    rel = int(BOUNDARY_RELEASE[:4]) * 10 + (ord(BOUNDARY_RELEASE[4].lower()) - ord("a"))
    header = struct.pack("<4sHHIIIIII", b"CYDT", 1, zone_count, header_size, strings_off,
                         len(strings), total_size, rel, 0)
    blob = header + bytes(zone_table) + bytes(strings) + bytes(rings_blob)
    assert len(blob) == total_size
    stats = {"zones": zone_count, "rings": total_rings, "points": total_pts,
             "bytes": total_size, "tzdata": tzdata_version, "boundary": BOUNDARY_RELEASE,
             "tol_km": tol_km}
    print(f"  {zone_count} zones, {total_rings} rings, {total_pts} points, "
          f"{total_size/1024:.1f} KB (tol {tol_km} km, tzdata {tzdata_version})")
    return blob, stats


# ---- host-side reader for verification (same logic as the firmware) -----------------------

class Reader:
    def __init__(self, blob, pos):
        self.b = blob
        self.p = pos

    def u8(self):
        v = self.b[self.p]
        self.p += 1
        return v

    def varint(self):
        v = 0
        shift = 0
        while True:
            c = self.b[self.p]
            self.p += 1
            v |= (c & 0x7F) << shift
            if not (c & 0x80):
                return v
            shift += 7

    def svarint(self):
        u = self.varint()
        return (u >> 1) ^ -(u & 1)

    def cstr(self, off):
        end = self.b.index(b"\x00", off)
        return self.b[off:end].decode("ascii")


def lookup(blob, lat, lon):
    assert blob[:4] == b"CYDT"
    ver, zones, ztab, _, _, total, _, _ = struct.unpack_from("<HHIIIIII", blob, 4)
    assert ver == 1 and total == len(blob)
    la100 = int(round(lat * BBOX_Q))
    lo100 = int(round(lon * BBOX_Q))
    qla = int(round(lat * Q))
    qlo = int(round(lon * Q))
    for zi in range(zones):
        mnla, mnlo, mxla, mxlo, rings_off, name_off, posix_off, nrings, _ = struct.unpack_from(
            "<hhhhIIIHH", blob, ztab + zi * 24)
        if not (mnla <= la100 <= mxla and mnlo <= lo100 <= mxlo):
            continue
        r = Reader(blob, rings_off)
        inside = False
        for _ in range(nrings):
            rmnla, rmnlo, rmxla, rmxlo = struct.unpack_from("<hhhh", blob, r.p)
            r.p += 8
            n = r.varint()
            blen = r.varint()
            end = r.p + blen
            if rmnla <= la100 <= rmxla and rmnlo <= lo100 <= rmxlo:
                y0 = r.svarint()
                x0 = r.svarint()
                fy, fx = y0, x0
                py, px = y0, x0
                for _ in range(n - 1):
                    y1 = py + r.svarint()
                    x1 = px + r.svarint()
                    if (py > qla) != (y1 > qla):
                        xint = px + (qla - py) * (x1 - px) / (y1 - py)
                        if xint > qlo:
                            inside = not inside
                    py, px = y1, x1
                # closing edge back to the first point
                if (py > qla) != (fy > qla):
                    xint = px + (qla - py) * (fx - px) / (fy - py)
                    if xint > qlo:
                        inside = not inside
            r.p = end
        if inside:
            return r.cstr(name_off), r.cstr(posix_off)
    return None, None


CHECKS = [
    ("Aylesbury", 51.8161, -0.8130, "Europe/London", "GMT0BST,M3.5.0/1,M10.5.0"),
    ("London", 51.5074, -0.1278, "Europe/London", None),
    ("Berlin", 52.5200, 13.4050, "Europe/Berlin", "CET-1CEST,M3.5.0,M10.5.0/3"),
    ("New York", 40.7128, -74.0060, "America/New_York", "EST5EDT,M3.2.0,M11.1.0"),
    ("Los Angeles", 34.0522, -118.2437, "America/Los_Angeles", "PST8PDT,M3.2.0,M11.1.0"),
    ("Anchorage", 61.2181, -149.9003, "America/Anchorage", "AKST9AKDT,M3.2.0,M11.1.0"),
    ("Honolulu", 21.3069, -157.8583, "Pacific/Honolulu", "HST10"),
    ("Sao Paulo", -23.5505, -46.6333, "America/Sao_Paulo", "<-03>3"),
    # 1970 grouping merges zones with identical rules; the representative is the largest city.
    ("Reykjavik", 64.1466, -21.9426, "Africa/Abidjan", "GMT0"),
    ("Lagos", 6.5244, 3.3792, "Africa/Lagos", "WAT-1"),
    ("Johannesburg", -26.2041, 28.0473, "Africa/Johannesburg", "SAST-2"),
    ("Moscow", 55.7558, 37.6173, "Europe/Moscow", "MSK-3"),
    ("Dubai", 25.2048, 55.2708, "Asia/Dubai", "<+04>-4"),
    ("Karachi", 24.8607, 67.0011, "Asia/Karachi", "PKT-5"),
    ("Delhi", 28.6139, 77.2090, "Asia/Kolkata", "IST-5:30"),
    ("Kathmandu", 27.7172, 85.3240, "Asia/Kathmandu", "<+0545>-5:45"),
    ("Dhaka", 23.8103, 90.4125, "Asia/Dhaka", "<+06>-6"),
    ("Bangkok", 13.7563, 100.5018, "Asia/Jakarta", "WIB-7"),
    ("Singapore", 1.3521, 103.8198, "Asia/Singapore", "<+08>-8"),
    ("Shanghai", 31.2304, 121.4737, "Asia/Shanghai", "CST-8"),
    ("Tokyo", 35.6762, 139.6503, "Asia/Tokyo", "JST-9"),
    ("Sydney", -33.8688, 151.2093, "Australia/Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3"),
    ("Adelaide", -34.9285, 138.6007, "Australia/Adelaide", "ACST-9:30ACDT,M10.1.0,M4.1.0/3"),
    ("Perth", -31.9505, 115.8605, "Australia/Perth", "AWST-8"),
    ("Lord Howe", -31.5553, 159.0821, "Australia/Lord_Howe", None),
    ("Auckland", -36.8485, 174.7633, "Pacific/Auckland", "NZST-12NZDT,M9.5.0,M4.1.0/3"),
    ("Chatham", -43.9535, -176.5597, "Pacific/Chatham", None),
    ("Apia", -13.8333, -171.7667, "Pacific/Apia", "<+13>-13"),
    ("St Johns", 47.5615, -52.7126, "America/St_Johns", "NST3:30NDT,M3.2.0,M11.1.0"),
    ("Nuuk", 64.1814, -51.6941, "America/Nuuk", None),
    ("Santiago", -33.4489, -70.6693, "America/Santiago", None),
    # Rules come from the PyPI tzdata release (2026.6 at build time), not assumed DST rules.
    ("Winnipeg", 49.8951, -97.1384, "America/Winnipeg", "EST5"),
    ("Vancouver", 49.2827, -123.1207, "America/Vancouver", "MST7"),
    ("Dublin", 53.3498, -6.2603, "Europe/London", "GMT0BST,M3.5.0/1,M10.5.0"),
    ("Lisbon", 38.7223, -9.1393, "Europe/Lisbon", "WET0WEST,M3.5.0/1,M10.5.0"),
    ("Istanbul", 41.0082, 28.9784, "Europe/Istanbul", "<+03>-3"),
    ("Casablanca", 33.5731, -7.5898, "Africa/Casablanca", None),
    ("Hong Kong", 22.3193, 114.1694, "Asia/Hong_Kong", "HKT-8"),
]
OCEAN = [("mid Atlantic", 30.0, -40.0), ("mid Pacific", 0.0, -150.0),
         ("south ocean", -55.0, 20.0), ("north pole", 89.5, 0.0)]


def verify_blob(blob):
    bad = 0
    for name, lat, lon, want_zone, want_posix in CHECKS:
        zone, posix = lookup(blob, lat, lon)
        ok = zone == want_zone and (want_posix is None or posix == want_posix)
        if not ok:
            bad += 1
            print(f"  FAIL {name}: got {zone!r} {posix!r}, want {want_zone!r} {want_posix!r}")
    for name, lat, lon in OCEAN:
        zone, _ = lookup(blob, lat, lon)
        if zone is not None:
            bad += 1
            print(f"  FAIL ocean {name}: got {zone!r}")
    print(f"  verify: {len(CHECKS) - min(bad, len(CHECKS))}/{len(CHECKS)} city checks, "
          f"{len(OCEAN)} ocean checks, {bad} failures")
    if bad:
        raise RuntimeError("tz blob verification failed")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(ROOT, "src", "tz_data.bin"))
    ap.add_argument("--tol-km", type=float, default=DEFAULT_TOL_KM)
    args = ap.parse_args()
    print("building timezone blob ...")
    blob, stats = build_blob(args.tol_km)
    verify_blob(blob)
    if os.path.exists(args.out):
        old = open(args.out, "rb").read()
        if old != blob:
            print(f"  {args.out} changes ({len(old)/1024:.1f} KB -> {len(blob)/1024:.1f} KB)")
    with open(args.out, "wb") as f:
        f.write(blob)
    print(f"wrote {args.out} ({len(blob)} bytes)")


if __name__ == "__main__":
    main()
