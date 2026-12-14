// Desktop checks for the magnetic variation model. Build with any C++17 compiler.
#include "../firmware/panel/MagVar.h"
#include <cstdio>
#include <cstdlib>

// Unlike assert(), active in optimized builds.
#define CHECK(condition)                                                                 \
  do {                                                                                   \
    if (!(condition)) {                                                                  \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
      std::exit(1);                                                                      \
    }                                                                                    \
  } while (0)

namespace {
// Every case of WMM2025_TestValues.txt, published beside the coefficients in WMM2025COF.zip:
// decimal year, km above the ellipsoid, geodetic latitude and longitude, declination.
struct Official {
  float year;
  int altitudeKm, latitude, longitude;
  double declination;
};
const Official official[] = {
    {2025.0f, 28, 89, -121, -99.77},  {2025.0f, 48, 80, -96, -29.91},  {2025.0f, 54, 82, 87, 54.89},
    {2025.0f, 65, 43, 93, 0.50},      {2025.0f, 51, -33, 109, -5.49},  {2025.0f, 39, -59, -8, -15.75},
    {2025.0f, 3, -50, -103, 27.96},   {2025.0f, 94, -29, -110, 15.74}, {2025.0f, 66, 14, 143, -0.19},
    {2025.0f, 18, 0, 21, 1.29},       {2025.5f, 6, -36, -137, 20.28},  {2025.5f, 63, 26, 81, 0.51},
    {2025.5f, 69, 38, -144, 12.93},   {2025.5f, 50, -70, -133, 57.21}, {2025.5f, 8, -52, -75, 14.91},
    {2025.5f, 8, -66, 17, -33.14},    {2025.5f, 22, -37, 140, 9.28},   {2025.5f, 40, -12, -129, 10.76},
    {2025.5f, 44, 33, -118, 11.10},   {2025.5f, 50, -81, -67, 28.13},  {2026.0f, 74, -57, 3, -22.51},
    {2026.0f, 46, -24, -122, 14.01},  {2026.0f, 69, 23, 63, 1.17},     {2026.0f, 33, -3, -147, 9.71},
    {2026.0f, 47, -72, -22, -6.32},   {2026.0f, 62, -14, 99, -1.43},   {2026.0f, 83, 86, -46, -30.61},
    {2026.0f, 82, -64, 87, -81.74},   {2026.0f, 34, -19, 43, -14.98},  {2026.0f, 56, -81, 40, -59.77},
    {2026.5f, 14, 0, 80, -3.10},      {2026.5f, 12, -82, -68, 29.79},  {2026.5f, 44, -46, -42, -11.36},
    {2026.5f, 43, 17, 52, 1.19},      {2026.5f, 64, 10, 78, -1.53},    {2026.5f, 12, 33, -145, 11.96},
    {2026.5f, 12, -79, 115, -137.58}, {2026.5f, 14, -33, -114, 18.12}, {2026.5f, 19, 29, 66, 2.24},
    {2026.5f, 86, -11, 167, 10.24},   {2027.0f, 37, -66, -5, -17.22},  {2027.0f, 67, 72, -115, 13.73},
    {2027.0f, 44, 22, 174, 6.46},     {2027.0f, 54, 54, 178, 0.63},    {2027.0f, 57, -43, 50, -48.27},
    {2027.0f, 44, -43, -111, 24.31},  {2027.0f, 12, -63, 178, 57.87},  {2027.0f, 38, 27, -169, 8.48},
    {2027.0f, 61, 59, -77, -16.48},   {2027.0f, 67, -47, -32, -13.52}, {2027.5f, 8, 62, 53, 19.39},
    {2027.5f, 77, -68, -7, -16.19},   {2027.5f, 98, -5, 159, 7.79},    {2027.5f, 34, -29, -107, 15.64},
    {2027.5f, 60, 27, 65, 1.85},      {2027.5f, 73, -72, 95, -102.64}, {2027.5f, 96, -46, -85, 17.93},
    {2027.5f, 0, -13, -59, -17.49},   {2027.5f, 16, 66, -178, 0.37},   {2027.5f, 72, -87, 38, -65.44},
    {2028.0f, 49, 20, 167, 5.10},     {2028.0f, 71, 5, -13, -6.47},    {2028.0f, 95, 14, 65, -0.51},
    {2028.0f, 86, -85, -79, 41.09},   {2028.0f, 30, -36, -64, -4.65},  {2028.0f, 75, 79, 125, -18.59},
    {2028.0f, 21, 6, -32, -14.34},    {2028.0f, 1, -76, -75, 29.87},   {2028.0f, 45, -46, -41, -11.68},
    {2028.0f, 11, -22, -21, -23.24},  {2028.5f, 28, 54, -120, 15.43},  {2028.5f, 68, -58, 156, 41.57},
    {2028.5f, 39, -65, -88, 29.45},   {2028.5f, 27, -23, 81, -13.27},  {2028.5f, 11, 34, 0, 1.57},
    {2028.5f, 72, -62, 65, -67.87},   {2028.5f, 55, 86, 70, 67.64},    {2028.5f, 59, 32, 163, 0.15},
    {2028.5f, 65, 48, 148, -9.55},    {2028.5f, 95, 30, 28, 4.56},     {2029.0f, 95, -60, -59, 8.58},
    {2029.0f, 95, -70, 42, -55.06},   {2029.0f, 50, 87, -154, -73.48}, {2029.0f, 58, 32, 19, 4.11},
    {2029.0f, 57, 34, -13, -1.89},    {2029.0f, 38, -76, 49, -64.28},  {2029.0f, 49, -50, -179, 32.11},
    {2029.0f, 90, -55, -171, 38.65},  {2029.0f, 41, 42, -19, -4.13},   {2029.0f, 19, 46, -22, -5.65},
    {2029.5f, 31, 13, -132, 9.04},    {2029.5f, 93, -2, 158, 7.09},    {2029.5f, 51, -76, 40, -56.34},
    {2029.5f, 64, 22, -132, 10.23},   {2029.5f, 26, -65, 55, -63.48},  {2029.5f, 66, -21, 32, -14.63},
    {2029.5f, 18, 9, -172, 9.24},     {2029.5f, 63, 88, 26, 36.52},    {2029.5f, 33, 17, 5, 0.89},
    {2029.5f, 77, -18, 138, 4.45},
};

bool within(double value, double expected, double tolerance) {
  return fabs(value - expected) <= tolerance;
}

// At sea level on 2026-12-06.
float variationAt(const char* place, double latitude, double longitude) {
  float variation = magneticVariation(latitude, longitude, 0, decimalYear(2026, 12, 6));
  std::printf("%s (%.2f, %.2f): %+.2f\n", place, latitude, longitude, variation);
  return variation;
}
}  // namespace

int main() {
  CHECK(wmm::epoch == 2025.0f && wmm::validUntil == 2030.0f && wmm::degree == 12);
  CHECK(wmm::termIndex(1, 0) == 0 && wmm::termIndex(12, 12) == wmm::termCount - 1);
  CHECK(wmm::terms[wmm::termIndex(1, 0)].g == -29351.8f && wmm::terms[wmm::termIndex(3, 3)].hDot == -4.1f);

  // The published declinations are rounded to 0.01 degrees.
  double worst = 0;
  const Official* worstCase = official;
  for (const Official& c : official) {
    float variation = magneticVariation(c.latitude, c.longitude, c.altitudeKm, c.year);
    double error = fabs(remainder(variation - c.declination, 360));
    if (error > worst) worst = error, worstCase = &c;
  }
  int cases = int(sizeof(official) / sizeof(official[0]));
  std::printf("%d official cases, worst declination error %.4f degrees (%.1f, %d km, %d, %d)\n", cases, worst,
              worstCase->year, worstCase->altitudeKm, worstCase->latitude, worstCase->longitude);
  CHECK(cases == 100);
  CHECK(worst <= 0.01);

  CHECK(within(decimalYear(2025, 1, 1), 2025.0, 1e-4));
  CHECK(within(decimalYear(2026, 12, 6), 2026.93, 0.005));
  CHECK(within(decimalYear(2024, 2, 29), 2024 + 59 / 366.0, 2e-4));
  CHECK(within(decimalYear(2025, 12, 31), 2025 + 364 / 365.0, 2e-4));
  CHECK(isnan(decimalYear(2025, 2, 29)) && isnan(decimalYear(2100, 2, 29)) &&
        isnan(decimalYear(2026, 4, 31)));
  CHECK(isnan(decimalYear(2026, 0, 1)) && isnan(decimalYear(2026, 13, 1)) && isnan(decimalYear(2026, 6, 0)));

  // Places to recognise from a chart, held loosely: variation drifts by a degree or so a decade.
  CHECK(within(variationAt("Toronto", 43.68, -79.63), -10, 1.5));
  CHECK(within(variationAt("Seattle", 47.61, -122.33), 15, 1.5));
  CHECK(within(variationAt("London", 51.51, -0.13), 1, 1.5));
  // Longitude may be given either way round.
  CHECK(within(magneticVariation(43.68, 280.37, 0, 2026.93f), magneticVariation(43.68, -79.63, 0, 2026.93f),
               1e-4));

  // The poles and nonsense inputs give an answer or NAN, never a fault.
  CHECK(isfinite(magneticVariation(90, 0, 0, 2026)) && isfinite(magneticVariation(-90, 123, 10, 2026)));
  CHECK(isnan(magneticVariation(NAN, 0, 0, 2026)) && isnan(magneticVariation(45, NAN, 0, 2026)));
  CHECK(isnan(magneticVariation(45, 0, 0, decimalYear(2026, 2, 30))));
  std::puts("MagChecks passed.");
  return 0;
}
