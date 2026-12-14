#pragma once
// Just enough Arduino for the panel screens to compile on a desktop.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <type_traits>

#define PI 3.14159265358979f
#define DEG_TO_RAD 0.017453292519943295f
#define RAD_TO_DEG 57.29577951308232f
template <class T, class L, class U>
std::common_type_t<T, L, U> constrain(T v, L lo, U hi) {
  return v < lo ? lo : v > hi ? hi : v;
}
template <class T>
T sq(T v) {
  return v * v;
}
extern uint32_t hostMillis;
inline uint32_t millis() {
  return hostMillis;
}
inline uint32_t micros() {
  return hostMillis * 1000;
}
struct HostSerial {
  template <class... A>
  void printf(A...) {}
  template <class... A>
  void println(A...) {}
  template <class... A>
  void print(A...) {}
};
inline HostSerial Serial;
