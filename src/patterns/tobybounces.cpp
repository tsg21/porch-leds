#include <crgb.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "patterns.h"

// Three balls bouncing under gravity on each vertical side of the porch.
// Heights are measured in LEDs from the ground: a ball at height h is LED h
// on the left, or LED (NUM_LEDS - 1 - h) on the right. The highest a ball can
// go is the apex of the arch (height 213).
//
// Every ball starts red. Each time it reaches the ground there is a chance
// (60% before green, 45% from green on) it bounces again and moves on to the
// next colour:
//   red, orange, yellow, green, light blue, dark blue, bluey purple,
//   reddy purple, rainbow
// Otherwise it is finished and a new red ball drops in from the top.
// If a rainbow ball bounces again, it triggers the rainbow finale (below).
//
// After a finale, some of the balls that drop back in are big (double size):
// one after a single rainbow, two after a double, three after a triple. Big
// balls have the same odds as normal ones, but if a big ball triggers a
// finale it is always a triple rainbow. When a big ball finishes, it is
// replaced by a normal one.

namespace {

constexpr int BALLS_PER_SIDE = 3;
constexpr int MAX_HEIGHT = NUM_LEDS / 2 - 1;  // 213, the apex
// Gravity and kick speeds are scaled together: lower gravity with
// proportionally smaller kicks gives the same bounce heights, but slower
constexpr float GRAVITY = 0.096f;             // LEDs per frame^2
constexpr float MIN_KICK = 3.6f;              // Reaches height ~67
constexpr float MAX_KICK = 6.32f;             // Reaches height ~208
constexpr float BALL_RADIUS = 5.0f;           // Fades to black at this range
constexpr float BIG_BALL_RADIUS = 2 * BALL_RADIUS;
constexpr int EARLY_BOUNCE_PERCENT = 60;  // Red, orange and yellow balls
constexpr int BOUNCE_PERCENT = 45;        // Green and everything after
constexpr uint8_t RAINBOW_BALL_HUE_STEP = 8;  // Hue change per frame

// Hues evenly spaced around FastLED's rainbow colour wheel, which is tuned
// so equal steps look roughly equally different on LEDs. Orange is the same
// shade as hue 32 (171, 85, 0), scaled up to full brightness. Light blue is
// set directly because hue 128 (0, 171, 85) looks like a dark green.
const CRGB STAGE_COLOURS[] = {
    CHSV(0, 255, 255),    // red
    CRGB(255, 127, 0),    // orange
    CHSV(64, 255, 255),   // yellow
    CHSV(96, 255, 255),   // green
    CRGB(0, 170, 255),    // light blue
    CHSV(160, 255, 255),  // dark blue
    CHSV(192, 255, 255),  // bluey purple
    CHSV(224, 255, 255),  // reddy purple (pink)
};
constexpr int NUM_COLOURS = sizeof(STAGE_COLOURS) / sizeof(STAGE_COLOURS[0]);
constexpr int RAINBOW_STAGE = NUM_COLOURS;  // The stage after the last colour
constexpr int GREEN_STAGE = 3;

// The colour new balls start at (0 = red)
constexpr int START_STAGE = 0;

float randomKick() {
  return MIN_KICK + (MAX_KICK - MIN_KICK) * (rand() % 1000) / 1000.0f;
}

bool rollBounce(int stage) {
  int percent = stage < GREEN_STAGE ? EARLY_BOUNCE_PERCENT : BOUNCE_PERCENT;
  return (rand() % 100) < percent;
}

// What a ball hitting the ground means for the finale
enum class Finale { None, Normal, FromBigBall };

struct Ball {
  float height = 0;
  float velocity = 0;
  int stage = START_STAGE;
  uint8_t hue = 0;
  int waitFrames = 0;  // Hidden and frozen until this counts down to zero
  bool fadingOut = false;  // The finale has started: don't replace this ball
  bool gone = false;       // Finished for now: hidden until the next drop-in
  bool big = false;        // Double size, dropped in after a finale

  void startFadingOut() {
    fadingOut = true;
    if (waitFrames > 0) gone = true;  // Never got to drop in
  }

  // Replace this ball with a fresh, normal sized red one dropped in from the
  // top
  void launchNew() {
    big = false;
    stage = START_STAGE;
    height = MAX_HEIGHT;
    velocity = 0;
  }

  // A rainbow ball bouncing again triggers the finale. The ball itself is
  // replaced by a new red one.
  Finale hitGround() {
    if (fadingOut) {
      gone = true;
    } else if (!rollBounce(stage)) {
      launchNew();
    } else if (stage == RAINBOW_STAGE) {
      Finale finale = big ? Finale::FromBigBall : Finale::Normal;
      launchNew();
      return finale;
    } else {
      stage++;
      velocity = randomKick();
    }
    return Finale::None;
  }

  Finale update() {
    if (gone) return Finale::None;
    if (waitFrames > 0) {
      waitFrames--;
      return Finale::None;
    }
    hue += RAINBOW_BALL_HUE_STEP;
    velocity -= GRAVITY;
    height += velocity;

    if (height > MAX_HEIGHT) {
      height = 2 * MAX_HEIGHT - height;
      velocity = -velocity;
    }

    if (height <= 0) {
      height = 0;
      return hitGround();
    }
    return Finale::None;
  }

  CRGB colour() const {
    if (stage == RAINBOW_STAGE) return CHSV(hue, 255, 255);
    return STAGE_COLOURS[stage];
  }

  // Where balls overlap, the rarer ball (later stage) wins the LED. Between
  // balls of the same stage, the brighter one wins. owner/ownerBrightness
  // track who currently holds each LED this frame (-1 = nobody). dim scales
  // the whole ball, for fading out.
  //
  // Normal balls are soft blobs, fading out towards their edges. Big balls
  // are a solid block of colour, so they stand out as well as being bigger.
  void render(CRGB* leds, int* owner, uint8_t* ownerBrightness, bool rightSide,
              uint8_t dim) const {
    if (gone || waitFrames > 0) return;
    CRGB c = colour();
    if (big) {
      int lo = (int)lroundf(height - BIG_BALL_RADIUS);
      int hi = (int)lroundf(height + BIG_BALL_RADIUS);
      for (int h = lo; h <= hi; h++) {
        setLed(leds, owner, ownerBrightness, rightSide, h, c, dim);
      }
    } else {
      int lo = (int)floorf(height - BALL_RADIUS);
      int hi = (int)ceilf(height + BALL_RADIUS);
      for (int h = lo; h <= hi; h++) {
        float fade = 1.0f - fabsf(h - height) / BALL_RADIUS;
        if (fade <= 0) continue;
        setLed(leds, owner, ownerBrightness, rightSide, h, c,
               scale8((uint8_t)(fade * 255), dim));
      }
    }
  }

  // Light the LED at height h, unless a rarer or brighter ball has it
  void setLed(CRGB* leds, int* owner, uint8_t* ownerBrightness, bool rightSide,
              int h, CRGB c, uint8_t brightness) const {
    if (h < 0 || h > MAX_HEIGHT || brightness == 0) return;
    int index = rightSide ? NUM_LEDS - 1 - h : h;
    if (stage < owner[index]) return;
    if (stage == owner[index] && brightness <= ownerBrightness[index]) return;
    owner[index] = stage;
    ownerBrightness[index] = brightness;
    leds[index] = c.nscale8(brightness);
  }
};

}  // namespace

// The finale: rainbow rises from the ground on both sides until the whole
// arch is covered, stays for a second, then clears away from the ground up.
// Then all the balls drop in again from the top as red. Sometimes it's a
// double rainbow: the whole thing runs twice in a row. A finale triggered by
// a big ball is a triple rainbow. The rainbow is coloured like the Rainbow
// pattern: hue spread evenly along the strip, slowly scrolling.
enum class Phase { Bouncing, RainbowFilling, RainbowHolding, RainbowEmptying };

constexpr float RAINBOW_SPEED = 2.0f;  // Heights per frame, up and down
constexpr int TOP = MAX_HEIGHT + 1;    // One past the apex
constexpr int RAINBOW_HOLD_FRAMES = 50;  // 1 second with the arch full
constexpr int DROP_GAP_FRAMES = 15;      // Gap between balls dropping in
constexpr int BALL_FADE_FRAMES = 25;     // Balls fade out over 0.5 seconds
constexpr int DOUBLE_RAINBOW_PERCENT = 10;  // Chance the finale runs twice
constexpr int BIG_BALL_RAINBOW_RUNS = 3;     // Big ball: triple rainbow

class TobyBounces::Impl {
  Ball balls[2][BALLS_PER_SIDE];
  int owner[NUM_LEDS];
  uint8_t ownerBrightness[NUM_LEDS];

  Phase phase = Phase::Bouncing;
  float rainbowLevel = 0;
  int rainbowTick = 0;
  int holdFrames = 0;
  int ballFadeFrames = 0;
  int rainbowRunsLeft = 0;
  int bigBallsToDrop = 0;  // One per rainbow run in the current finale

  void startFinale(Ball& trigger, Finale finale) {
    phase = Phase::RainbowFilling;
    rainbowLevel = 0;
    ballFadeFrames = 0;
    if (finale == Finale::FromBigBall) {
      rainbowRunsLeft = BIG_BALL_RAINBOW_RUNS;
    } else {
      rainbowRunsLeft = (rand() % 100) < DOUBLE_RAINBOW_PERCENT ? 2 : 1;
    }
    bigBallsToDrop = rainbowRunsLeft;
    for (auto& side : balls) {
      for (Ball& b : side) b.startFadingOut();
    }
    // The triggering ball has already been replaced by a new one at the top,
    // which shouldn't appear
    trigger.gone = true;
  }

  void resetBalls() {
    for (int side = 0; side < 2; side++) {
      for (int i = 0; i < BALLS_PER_SIDE; i++) {
        // All start red, dropped from staggered heights so they don't move
        // in lockstep
        Ball& b = balls[side][i];
        b = Ball();
        b.height = MAX_HEIGHT * (i + 1 + side * 0.5f) / (BALLS_PER_SIDE + 1);
      }
    }
  }

  // After the finale: every ball drops in from the top as red, one at a
  // time, alternating left and right. The first few to drop are big.
  void dropAllFromTop() {
    for (int i = 0; i < BALLS_PER_SIDE; i++) {
      for (int side = 0; side < 2; side++) {
        int order = i * 2 + side;
        Ball& b = balls[side][i];
        b = Ball();
        b.stage = 0;
        b.height = MAX_HEIGHT;
        b.waitFrames = order * DROP_GAP_FRAMES;
        b.big = order < bigBallsToDrop;
      }
    }
  }

  // Draw the rainbow on heights from (inclusive) to to (exclusive), on both
  // sides
  void drawRainbow(CRGB* leds, int from, int to) {
    int modifier = rainbowTick / 10;
    for (int h = from; h < to; h++) {
      for (int index : {h, NUM_LEDS - 1 - h}) {
        int hue = (modifier + (index * 255) / NUM_LEDS) % 255;
        leds[index].setHSV(hue, 255, 255);
      }
    }
  }

 public:
  Impl() { resetBalls(); }

  void render(CRGB* leds) {
    fill_black(leds, NUM_LEDS);
    for (int i = 0; i < NUM_LEDS; i++) owner[i] = -1;
    rainbowTick++;

    // When the rainbow starts, the balls keep moving but fade out (the
    // rising rainbow covers any it reaches first). They drop in again once
    // the rainbow has cleared.
    bool fading = phase == Phase::RainbowFilling &&
                  ballFadeFrames < BALL_FADE_FRAMES;
    if (phase == Phase::Bouncing || fading) {
      uint8_t dim =
          fading ? 255 - (255 * ballFadeFrames) / BALL_FADE_FRAMES : 255;
      for (int side = 0; side < 2; side++) {
        for (Ball& b : balls[side]) {
          Finale finale = b.update();
          if (finale != Finale::None && phase == Phase::Bouncing)
            startFinale(b, finale);
          b.render(leds, owner, ownerBrightness, side == 1, dim);
        }
      }
      if (fading) ballFadeFrames++;
    }

    if (phase == Phase::RainbowFilling) {
      rainbowLevel += RAINBOW_SPEED;
      drawRainbow(leds, 0, std::min((int)rainbowLevel, TOP));
      if (rainbowLevel >= TOP) {
        phase = Phase::RainbowHolding;
        holdFrames = 0;
      }
    } else if (phase == Phase::RainbowHolding) {
      drawRainbow(leds, 0, TOP);
      if (++holdFrames >= RAINBOW_HOLD_FRAMES) {
        phase = Phase::RainbowEmptying;
        rainbowLevel = 0;
      }
    } else if (phase == Phase::RainbowEmptying) {
      rainbowLevel += RAINBOW_SPEED;
      drawRainbow(leds, std::min((int)rainbowLevel, TOP), TOP);
      if (rainbowLevel >= TOP) {
        if (--rainbowRunsLeft > 0) {
          // Double rainbow: run the whole thing again
          phase = Phase::RainbowFilling;
          rainbowLevel = 0;
        } else {
          phase = Phase::Bouncing;
          dropAllFromTop();
        }
      }
    }
  }
};

TobyBounces::TobyBounces() : impl(new Impl) {}
TobyBounces::~TobyBounces() { delete impl; }
void TobyBounces::render(CRGB* leds) { impl->render(leds); }
