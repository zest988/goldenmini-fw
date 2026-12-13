#ifndef RF_SCOPE_H
#define RF_SCOPE_H

#include <stdint.h>

// RF waterfall for the main screen: the receiver is swept across the
// frequencies around the dial and each sweep becomes one waterfall row of
// signal strength. Audio pauses for the short time of each sweep.
static constexpr int RF_POINTS = 80;
static constexpr int RF_ROWS = 64;

enum RfScopeMode { RF_SCOPE_RF2 = 0, RF_SCOPE_RF5, RF_SCOPE_RF15, RF_SCOPE_AUDIO, RF_SCOPE_COUNT };

// Main loop: runs a sweep when one is due and `allowed`. Returns true when a new row was added.
bool rfScopeTick(bool allowed);

// True when the main screen should show the RF waterfall
bool rfScopeActive();

// Draw the waterfall, newest row on top, with the dial position marked
void rfScopeDraw(int x, int y, int w, int h);

// Frequencies covered by the last sweep (Hz), 0 when none
void rfScopeSpan(uint32_t *from, uint32_t *to);

int rfScopeMode();
void rfScopeSetMode(int mode);
const char *rfScopeModeName(int mode);

#endif
