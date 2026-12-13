#ifndef GOLDEN_UI_H
#define GOLDEN_UI_H

#include <stdint.h>

// Blue "Golden" screen style: main layout, decoder picker and decoder table.
void drawLayoutGolden();
void drawDecoderScreen();                 // CMD_DECPICK and CMD_DECODE

void decoderScreenOpen();                 // from the main menu
void goldenSettingsOpen();                // tile grid replacing the Settings list
bool decoderScreenRotate(uint16_t cmd, int16_t enc);
bool decoderScreenClick(uint16_t cmd, bool shortPress);
bool goldenLongPress();                   // hold 2 s: back, or settings from the main screen
bool goldenMediumPress();                 // 0.5-2 s press on the main screen: memories

// Main loop: runs the screen waterfall and asks for redraws.
bool goldenTick();

#endif
