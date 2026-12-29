#include "converters.h"

#include <cmath>
#include <cstdio>

namespace conv {

double cToF(double c) { return c * 9.0 / 5.0 + 32.0; }
double fToC(double f) { return (f - 32.0) * 5.0 / 9.0; }
double gramsToOunces(double g) { return g / kGramsPerOunce; }
double ouncesToGrams(double oz) { return oz * kGramsPerOunce; }
double mlToCups(double ml) { return ml / kMlPerCup; }
double cupsToMl(double cups) { return cups * kMlPerCup; }

void formatNumber(double v, char* out, size_t len) {
  if (!out || len == 0) return;
  if (!std::isfinite(v)) {
    snprintf(out, len, "--");
    return;
  }
  if (v == 0.0) v = 0.0;  // normalise -0.0
  const double av = fabs(v);
  if (av >= 100.0) {
    if (fabs(v - round(v)) < 0.05 || av >= 1000.0) snprintf(out, len, "%.0f", v);
    else snprintf(out, len, "%.1f", v);
  } else if (av >= 10.0) {
    if (fabs(v - round(v)) < 0.05) snprintf(out, len, "%.0f", v);
    else snprintf(out, len, "%.1f", v);
  } else {
    snprintf(out, len, "%.2f", v);
    // Trim trailing zeros for tidy small numbers (2.50 -> 2.5).
    char* dot = out;
    bool hasDot = false;
    for (char* p = out; *p; ++p) {
      if (*p == '.') {
        dot = p;
        hasDot = true;
      }
    }
    if (hasDot) {
      char* end = out + (len > 0 ? 0 : 0);
      while (*end) ++end;
      while (end > dot + 1 && end[-1] == '0') --end;
      if (end == dot + 1) --end;
      *end = 0;
    }
  }
}

}  // namespace conv
