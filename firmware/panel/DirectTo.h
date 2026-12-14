#pragma once
#include <math.h>

struct DirectLeg {
  double nauticalMiles, trueBearing;
};
inline DirectLeg directLeg(double lat, double lon, double toLat, double toLon) {
  constexpr double rad = 0.017453292519943295;
  double p = lat * rad, q = toLat * rad, d = (toLon - lon) * rad;
  double east = cos(q) * sin(d);
  double north = cos(p) * sin(q) - sin(p) * cos(q) * cos(d);
  double cross = hypot(east, north), dot = sin(p) * sin(q) + cos(p) * cos(q) * cos(d);
  return {atan2(cross, dot) * (6371008.8 / 1852.0),
          cross < 1e-12 ? NAN : fmod(atan2(east, north) / rad + 360, 360)};
}
// The simulator's start near an airport: a spot 1.5 to 4.8 NM from it, spread evenly over that
// ring by two numbers from 0 to 1, and the true course from there to the airport.
struct NearStart {
  double latitude, longitude;
  float course;
};
inline NearStart nearStart(double lat, double lon, float u, float v) {
  constexpr double rad = 0.017453292519943295, inner = 1.5, outer = 4.8;
  double nm = sqrt(inner * inner + u * (outer * outer - inner * inner)), bearing = v * 360;
  double metres = nm * 1852, north = metres * cos(bearing * rad), east = metres * sin(bearing * rad);
  NearStart s{lat + north / 111320.0, lon + east / (111320.0 * cos(lat * rad)), 0};
  s.course = float(fmod(bearing + 180, 360));
  return s;
}
