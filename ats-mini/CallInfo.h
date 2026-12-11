#ifndef CALL_INFO_H
#define CALL_INFO_H

#include <stdint.h>
#include <stdbool.h>

// Country name (at most 11 characters) for an amateur callsign, from its prefix.
// Returns "" when the prefix is unknown.
const char *callCountry(const char *call);

// Maidenhead locator (4 or 6 characters) to latitude/longitude of its centre.
bool gridToLatLon(const char *grid, float *lat, float *lon);

// Great-circle distance (km) and initial bearing (degrees) from one locator to another.
bool gridDistance(const char *from, const char *to, int *km, int *azimuth);

// The calling station and its locator from a decoded FT8/FT4/WSPR message.
// call/grid are left empty when not present. Buffers: call 13, grid 7 bytes.
void messageStation(const char *msg, char *call, char *grid);

// Operator locator, kept in flash
const char *myLocator();
void setMyLocator(const char *grid);

#endif
