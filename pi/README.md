# Raspberry Pi auto-updater

The Pi checks the `claude/daily-pattern` branch every hour. When it finds a
new commit it builds the firmware with its own `include/secrets.h` and uploads
it to the porch over OTA, the same way VS Code does. The firmware is built on
the Pi rather than in GitHub Actions because the repository is public and the
WiFi and MQTT passwords are compiled into the firmware.

## One-time setup

A 64-bit Raspberry Pi OS is recommended (PlatformIO's ESP32-C3 toolchain is
smoothest on arm64).

```bash
# 1. PlatformIO
sudo apt install -y python3-venv git
curl -fsSL -o /tmp/get-platformio.py \
  https://raw.githubusercontent.com/platformio/platformio-core-installer/master/get-platformio.py
python3 /tmp/get-platformio.py
# pio is now at ~/.platformio/penv/bin/pio

# 2. A clone used only by the updater (it discards local edits)
git clone https://github.com/tsg21/porch-leds.git ~/porch-leds-daily

# 3. Your real secrets (copy from the machine you build on in VS Code)
scp yourlaptop:path/to/porch-leds/include/secrets.h ~/porch-leds-daily/include/

# 4. Settings
mkdir -p ~/.config
cp ~/porch-leds-daily/pi/porch-update.env.example ~/.config/porch-update.env
nano ~/.config/porch-update.env

# 5. First run by hand (downloads the toolchain, takes a while)
set -a; . ~/.config/porch-update.env; set +a
~/porch-leds-daily/pi/porch-update.sh

# 6. Install the timer as a user service, and keep it running when logged out
mkdir -p ~/.config/systemd/user
cp ~/porch-leds-daily/pi/porch-update.{service,timer} ~/.config/systemd/user/
systemctl --user daemon-reload
systemctl --user enable --now porch-update.timer
sudo loginctl enable-linger "$USER"
```

## Day to day

- See what happened: `journalctl --user -u porch-update -n 50`
- Run it now: `systemctl --user start porch-update`
- Re-flash the current commit: `~/porch-leds-daily/pi/porch-update.sh --force`
  (after loading the env file as in step 5)
- Pause it: `systemctl --user disable --now porch-update.timer`

The service runs the script from the clone itself, so changes to the script
on the daily branch take effect on the next run.

If a day's build or upload fails, the script exits with an error, the last
flashed commit is unchanged, and it retries on the next hourly run.
