# Daily pattern task

Instructions for the scheduled Claude task that writes a new LED pattern every
day. The Raspberry Pi (see `pi/README.md`) picks up whatever is on the
`claude/daily-pattern` branch, builds it and flashes the porch over OTA.

Read `CLAUDE.md` first for the LED layout.

## Steps

1. **Get onto the daily branch, up to date with master.**
   ```bash
   git fetch origin master claude/daily-pattern || git fetch origin master
   if git rev-parse --verify -q origin/claude/daily-pattern >/dev/null; then
     git checkout -B claude/daily-pattern origin/claude/daily-pattern
     git merge --no-edit origin/master
   else
     git checkout -B claude/daily-pattern origin/master
   fi
   ```
   If the merge conflicts, abort it, report the conflict and stop. Do not
   push anything that day.

2. **Pick an idea.** Read `daily/archive/INDEX.md` so you don't repeat a
   recent pattern. Let the date and season guide you (Advent and Christmas in
   December, bonfire night, spring blossom, midsummer, Halloween and so on), but
   variety matters more than theme. Good ideas read well on a single line of
   pixels shaped like an arch, viewed from the street: motion that travels
   along the strip, things that rise up the sides or fall from the apex, slow
   colour fields, sparkles, mirrored left/right effects.

3. **Write `src/patterns/daily.cpp`.** Replace the whole file. It must
   implement `void Daily::render(CRGB* leds)` (the class is already declared
   in `include/patterns.h`).
   - Change only `src/patterns/daily.cpp` and files under `daily/archive/`.
     The Pi refuses to flash a daily branch that differs from master anywhere
     else. Fixes to anything else go through a normal pull request to master.
   - Start the file with a comment giving the pattern's name and a one-line
     description.
   - Put every helper, struct and global inside an anonymous `namespace {}`,
     because other pattern files define global helpers too.
   - `render` is called every 20 ms (50 fps). Drive animation from a frame
     counter; do not call `millis()`, `micros()` or `delay()` (the simulator
     does not provide them).
   - Write every LED each frame, or fade/clear deliberately.
   - Allowed: anything in FastLED's lib8tion (`sin8`, `beatsin8`, `scale8`,
     `random8`, `qadd8`, ...), `CHSV`, `CRGB`, `blend`, `fill_*`,
     `fadeToBlackBy`, `inoise8`/`inoise16`, `ColorFromPalette` with the built-in
     palettes, `rand()`, `<cmath>`, small `std::vector`s.
   - Keep it small. Flash is about 80% full, and RAM is a few hundred KB, so no
     big lookup tables or arrays beyond a few copies of `NUM_LEDS`.
   - Keep the average brightness moderate (the checker fails above an average
     channel value of 200; aim well below 100). Avoid full white across the
     whole strip.
   - Avoid fast full-strip strobing or flashing (neighbours and passers-by).

4. **Check it.**
   ```bash
   test -f include/secrets.h || cat > include/secrets.h <<'H'
   #pragma once
   #define WIFI_SSID "placeholder"
   #define WIFI_PASSWORD "placeholder"
   #define MQTT_HOST "localhost"
   #define MQTT_PORT 1883
   #define MQTT_USER "placeholder"
   #define MQTT_PASSWORD "placeholder"
   H
   pio run                              # must succeed
   make -C simulation                   # builds simulation/simulation.so
   python3 daily/check_pattern.py Daily --frames 3000 --png daily/preview.png
   ```
   The checker must print `OK`. Then look at `daily/preview.png`: each row is
   a moment in time (time runs downwards, about 0.06 s per row) and each
   column is an LED, with the bottom-left at the left edge, the apex in the
   middle and the bottom-right at the right edge. Make sure it looks like what
   you intended, and iterate if not. Never commit `include/secrets.h` or the
   preview.

5. **Archive it.** Copy the file to `daily/archive/YYYY-MM-DD-short-name.cpp`
   and add a line to the top of the list in `daily/archive/INDEX.md`:
   `- YYYY-MM-DD **Name**: one-line description`.

6. **Commit and push** to `claude/daily-pattern` only, with the message
   `Daily pattern YYYY-MM-DD: Name`. Never push to `master` and don't open a
   pull request. If the push is rejected, fetch and merge
   `origin/claude/daily-pattern`, re-run step 4, and push again.

7. **Report** the pattern name, the one-line description, and attach the
   preview image.

If you cannot get a pattern to build and pass the checker, push nothing. The
porch keeps running yesterday's pattern.
