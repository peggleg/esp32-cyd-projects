// Kitchen unit conversions: oven temperature, weight and volume.
#pragma once

#include <cstddef>

namespace conv {

constexpr double kGramsPerOunce = 28.349523125;
constexpr double kMlPerCup = 236.5882365;  // US customary cup

double cToF(double c);
double fToC(double f);
double gramsToOunces(double g);
double ouncesToGrams(double oz);
double mlToCups(double ml);
double cupsToMl(double cups);

// Formats a converted number for the display ("356", "3.53", "12.5").
void formatNumber(double v, char* out, size_t len);

}  // namespace conv
