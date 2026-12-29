#include "astro.h"

#include <cmath>
#include <cstdio>

namespace astro {
namespace {

constexpr double kDeg = 3.14159265358979323846 / 180.0;
constexpr double kRad = 180.0 / 3.14159265358979323846;

double wrap360(double d) {
  d = fmod(d, 360.0);
  if (d < 0.0) d += 360.0;
  return d;
}

double wrap180(double d) {
  d = wrap360(d + 180.0) - 180.0;
  return d;
}

double clampd(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }

double julianDate(time_t utc) { return static_cast<double>(utc) / 86400.0 + 2440587.5; }

double gmstDeg(double jd) {
  const double T = (jd - 2451545.0) / 36525.0;
  return wrap360(280.46061837 + 360.98564736629 * (jd - 2451545.0) + 0.000387933 * T * T -
                 T * T * T / 38710000.0);
}

// Equatorial (RA/dec, degrees) -> local horizon.
SkyPos horizonFromRaDec(double raDeg, double decDeg, double latDeg, double lonDeg, double jd,
                        double parallaxDeg = 0.0) {
  const double lst = gmstDeg(jd) + lonDeg;
  const double H = (lst - raDeg) * kDeg;
  const double dec = decDeg * kDeg;
  const double lat = latDeg * kDeg;
  const double east = -cos(dec) * sin(H);
  const double north = sin(dec) * cos(lat) - cos(dec) * cos(H) * sin(lat);
  const double up = sin(dec) * sin(lat) + cos(dec) * cos(H) * cos(lat);
  SkyPos p;
  p.azimuthDeg = static_cast<float>(wrap360(atan2(east, north) * kRad));
  double alt = asin(clampd(up, -1.0, 1.0)) * kRad;
  if (parallaxDeg > 0.0) alt -= parallaxDeg * cos(alt * kDeg);
  p.elevationDeg = static_cast<float>(alt);
  return p;
}

struct RaDec {
  double raDeg;
  double decDeg;
};

RaDec sunRaDec(double jd) {
  const double T = (jd - 2451545.0) / 36525.0;
  const double L0 = wrap360(280.46646 + T * (36000.76983 + 0.0003032 * T));
  const double M = 357.52911 + T * (35999.05029 - 0.0001537 * T);
  const double C = sin(M * kDeg) * (1.914602 - T * (0.004817 + 0.000014 * T)) +
                   sin(2.0 * M * kDeg) * (0.019993 - 0.000101 * T) +
                   sin(3.0 * M * kDeg) * 0.000289;
  const double trueLong = L0 + C;
  const double omega = 125.04 - 1934.136 * T;
  const double lambda = (trueLong - 0.00569 - 0.00478 * sin(omega * kDeg)) * kDeg;
  const double eps0 = 23.0 + (26.0 + (21.448 - T * (46.815 + T * (0.00059 - T * 0.001813))) / 60.0) / 60.0;
  const double eps = (eps0 + 0.00256 * cos(omega * kDeg)) * kDeg;
  RaDec r;
  r.raDeg = wrap360(atan2(cos(eps) * sin(lambda), cos(lambda)) * kRad);
  r.decDeg = asin(clampd(sin(eps) * sin(lambda), -1.0, 1.0)) * kRad;
  return r;
}

RaDec moonRaDec(double jd, double* distanceEarthRadii = nullptr, double* elongationDeg = nullptr) {
  // Paul Schlyter's low-precision lunar theory with the main periodic perturbations.
  const double d = jd - 2451543.5;
  const double N = wrap360(125.1228 - 0.0529538083 * d);
  const double i = 5.1454;
  const double w = wrap360(318.0634 + 0.1643573223 * d);
  const double a = 60.2666;
  const double e = 0.054900;
  const double M = wrap360(115.3654 + 13.0649929509 * d);
  const double Ms = wrap360(356.0470 + 0.9856002585 * d);
  const double ws = 282.9404 + 4.70935E-5 * d;
  const double Ls = Ms + ws;
  const double Lm = N + w + M;
  const double D = wrap360(Lm - Ls);
  const double F = Lm - N;

  double E = M + e * kRad * sin(M * kDeg) * (1.0 + e * cos(M * kDeg));
  for (int it = 0; it < 4; ++it) {
    E = E - (E - e * kRad * sin(E * kDeg) - M) / (1.0 - e * cos(E * kDeg));
  }
  const double xv = a * (cos(E * kDeg) - e);
  const double yv = a * sqrt(1.0 - e * e) * sin(E * kDeg);
  const double v = atan2(yv, xv) * kRad;
  double r = sqrt(xv * xv + yv * yv);
  const double vw = (v + w) * kDeg;
  const double Nr = N * kDeg;
  const double ir = i * kDeg;
  const double xh = r * (cos(Nr) * cos(vw) - sin(Nr) * sin(vw) * cos(ir));
  const double yh = r * (sin(Nr) * cos(vw) + cos(Nr) * sin(vw) * cos(ir));
  const double zh = r * (sin(vw) * sin(ir));
  double lonEcl = atan2(yh, xh) * kRad;
  double latEcl = atan2(zh, sqrt(xh * xh + yh * yh)) * kRad;

  // Longitude perturbations (degrees).
  lonEcl += -1.274 * sin((M - 2.0 * D) * kDeg) + 0.658 * sin(2.0 * D * kDeg) -
            0.186 * sin(Ms * kDeg) - 0.059 * sin((2.0 * M - 2.0 * D) * kDeg) -
            0.057 * sin((M - 2.0 * D + Ms) * kDeg) + 0.053 * sin((M + 2.0 * D) * kDeg) +
            0.046 * sin((2.0 * D - Ms) * kDeg) + 0.041 * sin((M - Ms) * kDeg) -
            0.035 * sin(D * kDeg) - 0.031 * sin((M + Ms) * kDeg) -
            0.015 * sin((2.0 * F - 2.0 * D) * kDeg) + 0.011 * sin((M - 4.0 * D) * kDeg);
  // Latitude and distance perturbations.
  latEcl += -0.173 * sin((F - 2.0 * D) * kDeg) - 0.055 * sin((M - F - 2.0 * D) * kDeg) -
            0.046 * sin((M + F - 2.0 * D) * kDeg) + 0.033 * sin((F + 2.0 * D) * kDeg) +
            0.017 * sin((2.0 * M + F) * kDeg);
  r += -0.58 * cos((M - 2.0 * D) * kDeg) - 0.46 * cos(2.0 * D * kDeg);

  const double ecl = (23.4393 - 3.563E-7 * d) * kDeg;
  const double lonR = lonEcl * kDeg;
  const double latR = latEcl * kDeg;
  const double xe = r * cos(lonR) * cos(latR);
  const double ye = r * (sin(lonR) * cos(latR) * cos(ecl) - sin(latR) * sin(ecl));
  const double ze = r * (sin(lonR) * cos(latR) * sin(ecl) + sin(latR) * cos(ecl));
  RaDec out;
  out.raDeg = wrap360(atan2(ye, xe) * kRad);
  out.decDeg = atan2(ze, sqrt(xe * xe + ye * ye)) * kRad;
  if (distanceEarthRadii) *distanceEarthRadii = r;
  if (elongationDeg) *elongationDeg = D;
  return out;
}

template <typename Fn>
bool findCrossing(time_t t0, time_t t1, int stepSec, Fn altitudeFn, double threshold, bool rising,
                  time_t& crossing) {
  double prev = altitudeFn(t0) - threshold;
  time_t prevT = t0;
  for (time_t t = t0 + stepSec; t <= t1; t += stepSec) {
    const double cur = altitudeFn(t) - threshold;
    const bool match = rising ? (prev < 0.0 && cur >= 0.0) : (prev > 0.0 && cur <= 0.0);
    if (match) {
      time_t lo = prevT, hi = t;
      double loV = prev;
      for (int it = 0; it < 16; ++it) {
        const time_t mid = lo + (hi - lo) / 2;
        const double midV = altitudeFn(mid) - threshold;
        if ((rising && midV < 0.0) || (!rising && midV > 0.0)) {
          lo = mid;
          loV = midV;
        } else {
          hi = mid;
        }
      }
      (void)loV;
      crossing = hi;
      return true;
    }
    prev = cur;
    prevT = t;
  }
  return false;
}

}  // namespace

SkyPos sunPosition(time_t utc, float lat, float lon) {
  const double jd = julianDate(utc);
  const RaDec rd = sunRaDec(jd);
  return horizonFromRaDec(rd.raDeg, rd.decDeg, lat, lon, jd);
}

float sunElevation(time_t utc, float lat, float lon) {
  return sunPosition(utc, lat, lon).elevationDeg;
}

SkyPos moonPosition(time_t utc, float lat, float lon) {
  const double jd = julianDate(utc);
  const RaDec rd = moonRaDec(jd);
  // Horizontal parallax from the lunar distance (~1 degree at the horizon).
  double r = 60.0;
  moonRaDec(jd, &r, nullptr);
  double parallax = 0.0;
  if (r > 1.0) parallax = asin(clampd(1.0 / r, -1.0, 1.0)) * kRad;
  return horizonFromRaDec(rd.raDeg, rd.decDeg, lat, lon, jd, parallax);
}

float moonAgeDays(time_t utc) {
  double D = 0.0;
  moonRaDec(julianDate(utc), nullptr, &D);
  return static_cast<float>(D / 360.0 * 29.530588853);
}

float moonIllumination(time_t utc) {
  const double D = static_cast<double>(moonAgeDays(utc)) / 29.530588853 * 360.0;
  return static_cast<float>((1.0 - cos(D * kDeg)) / 2.0);
}

const char* moonPhaseName(time_t utc) {
  const float age = moonAgeDays(utc);
  if (age < 1.845f || age >= 27.685f) return "New moon";
  if (age < 5.536f) return "Waxing crescent";
  if (age < 9.228f) return "First quarter";
  if (age < 12.919f) return "Waxing gibbous";
  if (age < 16.611f) return "Full moon";
  if (age < 20.302f) return "Waning gibbous";
  if (age < 23.994f) return "Last quarter";
  return "Waning crescent";
}

bool sunRiseSet(time_t localMidnightUtc, float lat, float lon, time_t& rise, time_t& set) {
  auto fn = [lat, lon](time_t t) { return sunElevation(t, lat, lon); };
  const time_t end = localMidnightUtc + 24 * 3600;
  const bool haveRise = findCrossing(localMidnightUtc - 3600, end, 300, fn, -0.833, true, rise);
  const bool haveSet = findCrossing(localMidnightUtc - 3600, end, 300, fn, -0.833, false, set);
  return haveRise && haveSet;
}

Window darknessWindow(time_t localNoonUtc, float lat, float lon, float thresholdDeg) {
  auto fn = [lat, lon](time_t t) { return sunElevation(t, lat, lon); };
  const time_t end = localNoonUtc + 24 * 3600;
  Window best;
  bool inside = false;
  time_t start = 0;
  double prev = fn(localNoonUtc) - thresholdDeg;
  bool prevInside = prev < 0.0;
  if (prevInside) {
    start = localNoonUtc;
    inside = true;
  }
  for (time_t t = localNoonUtc + 300; t <= end; t += 300) {
    const double cur = fn(t) - thresholdDeg;
    const bool nowInside = cur < 0.0;
    if (nowInside && !prevInside) {
      time_t cross = t;
      if (findCrossing(t - 300, t, 30, fn, thresholdDeg, false, cross)) start = cross;
      else start = t;
      inside = true;
    } else if (!nowInside && prevInside && inside) {
      time_t cross = t;
      if (findCrossing(t - 300, t, 30, fn, thresholdDeg, true, cross)) {
        if (cross - start > best.end - best.start || !best.valid) {
          best.valid = true;
          best.start = start;
          best.end = cross;
        }
      }
      inside = false;
    }
    prevInside = nowInside;
  }
  if (inside) {
    if (end - start > best.end - best.start || !best.valid) {
      best.valid = true;
      best.start = start;
      best.end = end;
    }
  }
  return best;
}

bool moonRiseSet(time_t localMidnightUtc, float lat, float lon, time_t& rise, time_t& set) {
  auto fn = [lat, lon](time_t t) { return moonPosition(t, lat, lon).elevationDeg; };
  const time_t end = localMidnightUtc + 24 * 3600;
  const bool haveRise = findCrossing(localMidnightUtc, end, 600, fn, 0.125, true, rise);
  const bool haveSet = findCrossing(localMidnightUtc, end, 600, fn, 0.125, false, set);
  return haveRise && haveSet;
}

}  // namespace astro
