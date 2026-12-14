#pragma once
#include <math.h>
#include <stdint.h>
#include "WmmCoefficients.h"

namespace wmm {
// Main field in nT along local geodetic north, east and down.
struct Field {
  double north, east, down;
};

// Spherical-harmonic synthesis of the World Magnetic Model. The field is minus the gradient of
//   V = a sum_n (a/r)^(n+1) sum_m (g cos(m lon) + h sin(m lon)) P(n,m)(cos colatitude)
// taken on the geocentric sphere, then turned into the geodetic frame. Arguments as for
// magneticVariation below. The coefficients come from tools/wmm.py.
inline Field field(double latitude, double longitude, double altitudeKm, double year) {
  constexpr double rad = 0.017453292519943295;
  constexpr double semiMajor = 6378.137;  // WGS84, km
  constexpr double flattening = 1 / 298.257223563;
  constexpr double eccentricity2 = flattening * (2 - flattening);
  constexpr double referenceRadius = 6371.2;  // The a of the model, km

  // East divides by the cosine of latitude, and declination means nothing at the pole itself,
  // so stay about 100 m short of it. Comparisons, not fmin and fmax, so that NAN stays NAN.
  constexpr double nearPole = 89.999;
  if (latitude > nearPole) latitude = nearPole;
  if (latitude < -nearPole) latitude = -nearPole;

  // Geodetic to geocentric: the same point as a radius and a latitude on a sphere.
  double sinGeodetic = sin(latitude * rad), cosGeodetic = cos(latitude * rad);
  double primeVertical = semiMajor / sqrt(1 - eccentricity2 * sinGeodetic * sinGeodetic);
  double fromAxis = (primeVertical + altitudeKm) * cosGeodetic;
  double aboveEquator = (primeVertical * (1 - eccentricity2) + altitudeKm) * sinGeodetic;
  double radius = hypot(fromAxis, aboveEquator);
  double sinLat = aboveEquator / radius, cosLat = fromAxis / radius;  // Geocentric from here on.

  double radial[degree + 1];  // (a/r)^(n+2)
  radial[0] = referenceRadius / radius * (referenceRadius / radius);
  for (int n = 1; n <= degree; n++) radial[n] = radial[n - 1] * (referenceRadius / radius);

  // Sum order by order. Within one order the Schmidt semi-normalised Legendre function and its
  // colatitude derivative climb the degrees by the three-term recursion, which needs only the
  // two values below; each order starts from the sectoral P(m,m), itself built from the last.
  // The sums are still geocentric: north = dV/(r dcolat), east = -dV/(r cosLat dlon), down = dV/dr.
  double years = year - epoch;
  double north = 0, east = 0, down = 0;
  double sectoral = 1, sectoralSlope = 0;  // P(m,m) and dP(m,m)/dcolat
  for (int m = 0; m <= degree; m++) {
    if (m > 0) {
      double scale = m == 1 ? 1 : sqrt(1 - 0.5 / m);
      sectoralSlope = scale * (cosLat * sectoralSlope + sinLat * sectoral);
      sectoral = scale * cosLat * sectoral;
    }
    double cosOrder = cos(m * longitude * rad), sinOrder = sin(m * longitude * rad);
    double p = sectoral, slope = sectoralSlope;  // P(n,m) and dP(n,m)/dcolat
    double pBelow = 0, slopeBelow = 0;           // The same at degree n-1.
    double normBelow = 0;                        // sqrt((n-1)^2 - m^2)
    for (int n = m; n <= degree; n++) {
      if (n > m) {
        double norm = sqrt(double(n * n - m * m));
        double pNext = ((2 * n - 1) * sinLat * p - normBelow * pBelow) / norm;
        double slopeNext = ((2 * n - 1) * (sinLat * slope - cosLat * p) - normBelow * slopeBelow) / norm;
        pBelow = p, slopeBelow = slope, normBelow = norm;
        p = pNext, slope = slopeNext;
      }
      if (n == 0) continue;  // No monopole.
      // Gauss coefficients carried linearly from the epoch.
      const Term& term = terms[termIndex(n, m)];
      double g = term.g + years * term.gDot, h = term.h + years * term.hDot;
      north += radial[n] * (g * cosOrder + h * sinOrder) * slope;
      east += radial[n] * m * (g * sinOrder - h * cosOrder) * p;
      down -= radial[n] * (n + 1) * (g * cosOrder + h * sinOrder) * p;
    }
  }
  east /= cosLat;

  // Geocentric north and down lean from the geodetic ones by the difference in latitude.
  double cosLean = cosLat * cosGeodetic + sinLat * sinGeodetic;
  double sinLean = sinLat * cosGeodetic - cosLat * sinGeodetic;
  return {north * cosLean - down * sinLean, east, north * sinLean + down * cosLean};
}
}  // namespace wmm

// Magnetic variation (declination), degrees, east positive, from the World Magnetic Model.
// latitude/longitude in degrees (geodetic, WGS84), altitude in km above the ellipsoid,
// decimalYear e.g. 2026.93. Outside the model's five years the secular terms are still
// extrapolated: the caller decides whether to warn (wmm::validUntil).
inline float magneticVariation(double latitude, double longitude, float altitudeKm, float decimalYear) {
  wmm::Field field = wmm::field(latitude, longitude, altitudeKm, decimalYear);
  return float(atan2(field.east, field.north) * 57.29577951308232);
}

// Decimal year from a calendar date (UTC). Returns NAN for an impossible date.
inline float decimalYear(int year, int month, int day) {
  constexpr uint8_t monthDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
  if (month < 1 || month > 12 || day < 1 || day > monthDays[month - 1] + (leap && month == 2)) return NAN;
  int dayOfYear = day - 1;
  for (int before = 1; before < month; before++) dayOfYear += monthDays[before - 1] + (leap && before == 2);
  return float(year + dayOfYear / (leap ? 366.0 : 365.0));
}
