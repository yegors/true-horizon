#pragma once
// One line for the USB log and the blackbox, from any task. Printed on USB as it always was,
// and kept in the flight log as a MSG record. Defined in Blackbox.h, which only the sketch's
// own file includes, so the other parts of the program include this instead.
void logNote(const char* format, ...) __attribute__((format(printf, 1, 2)));
