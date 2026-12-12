// Daily pattern slot. This file is rewritten every day by the scheduled
// Claude task (see daily/DAILY_PATTERN.md) on the claude/daily-pattern branch.
//
// Pattern: Seed Aurora. Slow green and violet waves drift up both sides and
// meet at the apex.

#include <crgb.h>
#include <chsv.h>

#include "patterns.h"

namespace {

// Height of an LED above the ground, 0 at the bottom, 213 at the apex.
// Both halves of the arch mirror each other.
int heightOf(int led) { return led < 214 ? led : 427 - led; }

uint32_t frame = 0;

}  // namespace

void Daily::render(CRGB* leds) {
  frame++;
  for (int led = 0; led < NUM_LEDS; led++) {
    int h = heightOf(led);
    uint8_t wave1 = sin8(h * 3 - frame * 2);
    uint8_t wave2 = sin8(h * 5 + frame);
    uint8_t hue = 96 + scale8(wave2, 100);  // green through violet
    uint8_t value = scale8(wave1, 200) + 20;
    leds[led] = CHSV(hue, 230, value);
  }
}
