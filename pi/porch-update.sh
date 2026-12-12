#!/usr/bin/env bash
# Fetch the daily pattern branch, and if it has moved since the last
# successful flash, build the firmware and upload it to the porch over OTA.
#
# Settings come from the environment (see porch-update.env.example).
set -euo pipefail

REPO_DIR="${PORCH_REPO_DIR:-$HOME/porch-leds-daily}"
BRANCH="${PORCH_BRANCH:-claude/daily-pattern}"
OTA_HOST="${PORCH_OTA_HOST:-esp32c3-8409E0}"
STATE_FILE="${PORCH_STATE_FILE:-$HOME/.porch-leds-last-flashed}"
PIO="${PORCH_PIO:-$(command -v pio || echo "$HOME/.platformio/penv/bin/pio")}"

log() { echo "[porch-update] $*"; }

exec 9>"${STATE_FILE}.lock"
flock -n 9 || { log "another update is running"; exit 0; }

cd "$REPO_DIR"
[ -f include/secrets.h ] || { log "include/secrets.h is missing in $REPO_DIR"; exit 1; }

git fetch --quiet origin master "$BRANCH"
target="$(git rev-parse "origin/$BRANCH")"
last="$(cat "$STATE_FILE" 2>/dev/null || true)"

if [ "$target" = "$last" ] && [ "${1:-}" != "--force" ]; then
  log "already flashed $target, nothing to do"
  exit 0
fi

# The daily branch is written by an automated task, and building runs code
# from the repo (platformio.ini, build scripts) on this Pi. Only accept it if
# everything outside the daily pattern files matches master.
unexpected="$(git diff --name-only "origin/master...$target" \
  | grep -v -E '^(src/patterns/daily\.cpp|daily/archive/.*)$' || true)"
if [ -n "$unexpected" ]; then
  log "refusing $target: it changes files other than the daily pattern:"
  echo "$unexpected"
  exit 1
fi

log "updating to $(git log -1 --format='%h %s' "$target")"
# This clone is dedicated to the Pi: local changes to tracked files are
# discarded. include/secrets.h is gitignored, so it survives.
git checkout --quiet --force -B "$BRANCH" "$target"

"$PIO" run
"$PIO" run --target upload --upload-port "$OTA_HOST"

echo "$target" > "$STATE_FILE"
log "flashed $target"

# Optionally switch the porch to the Daily pattern. Without this, the porch
# comes back up on whatever Home Assistant last selected.
if [ -n "${PORCH_MQTT_HOST:-}" ]; then
  sleep 20  # let it reboot and reconnect
  mosquitto_pub -h "$PORCH_MQTT_HOST" -p "${PORCH_MQTT_PORT:-1883}" \
    ${PORCH_MQTT_USER:+-u "$PORCH_MQTT_USER"} \
    ${PORCH_MQTT_PASSWORD:+-P "$PORCH_MQTT_PASSWORD"} \
    -t homeassistant/select/porch_lights_mode/set -m Daily
  log "selected the Daily pattern"
fi
