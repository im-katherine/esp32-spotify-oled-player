# ESP32 Spotify OLED Player

A real-time Spotify "Now Playing" display built with an ESP32 and a 128x32 I2C OLED screen, developed with PlatformIO. Shows the current track, artist, playback progress, and lets you control playback with physical buttons.

## Features

- Displays currently playing track name and artist, pulled live from the Spotify Web API
- Horizontal auto-scroll for track/artist names that don't fit the screen
- Real-time progress bar, smoothly interpolated between API polls
- Play/pause icon that reflects the current playback state
- Physical button controls: play/pause, next track, previous track
- Automatic WiFi reconnection if the connection drops
- Credentials kept out of version control via a gitignored `secrets.h`

## Roadmap

- [ ] Album art rendering on the OLED (JPEG decoding + dithering to 1-bit)
- [ ] Deep sleep when playback is paused for an extended period
- [ ] 3D-printed enclosure

## Hardware

| Component | Notes |
|---|---|
| ESP32 dev board | Tested on a Wemos Lolin32 |
| SSD1306 OLED display | 128x32, I2C |
| 3x tactile push buttons | Previous / Play-Pause / Next |
| Jumper wires + breadboard | For prototyping |

### Wiring

| Component | ESP32 Pin |
|---|---|
| OLED SDA | GPIO 21 |
| OLED SCL | GPIO 22 |
| Button — Previous | GPIO 25 |
| Button — Play/Pause | GPIO 26 |
| Button — Next | GPIO 27 |

Buttons are wired between their GPIO and GND, using the ESP32's internal pull-up resistors (`INPUT_PULLUP`) — no external resistors needed.

## Software Requirements

- [PlatformIO](https://platformio.org/) (VS Code extension or CLI)
- A Spotify account (**Premium** is required for playback control endpoints — play/pause/skip; a free account can still read what's currently playing)

### Libraries

Installed automatically by PlatformIO via `platformio.ini`:

- [ArduinoJson](https://arduinojson.org/)
- [Adafruit SSD1306](https://github.com/adafruit/Adafruit_SSD1306)
- [Adafruit GFX Library](https://github.com/adafruit/Adafruit-GFX-Library)

## Setup

### 1. Create a Spotify App

1. Go to the [Spotify Developer Dashboard](https://developer.spotify.com/dashboard) and create a new app
2. Add `http://127.0.0.1:8888/callback` as a Redirect URI
3. Note down your **Client ID** and **Client Secret**

### 2. Generate a refresh token

This project includes a helper script (`get_refresh_token.py`) that runs the Authorization Code flow once on your computer to obtain a long-lived `refresh_token`. The ESP32 uses this token to request new access tokens on its own — no browser login is needed on the device itself.

```bash
pip install requests
python get_refresh_token.py
```

Fill in `CLIENT_ID` and `CLIENT_SECRET` at the top of the script before running it. Save the printed `refresh_token` — you'll need it in the next step.

### 3. Configure your credentials

Copy the example secrets file and fill it in:

```bash
cp src/secrets_exemplo.h src/secrets.h
```

Edit `src/secrets.h` with your WiFi credentials and Spotify app credentials. This file is gitignored and will never be committed.

```cpp
const char* WIFI_SSID = "your_wifi_name";
const char* WIFI_PASSWORD = "your_wifi_password";
const char* CLIENT_ID = "your_spotify_client_id";
const char* CLIENT_SECRET = "your_spotify_client_secret";
const char* REFRESH_TOKEN = "your_refresh_token";
```

### 4. Wire up the hardware

Connect the OLED display and buttons as described in the [Wiring](#wiring) section above.

### 5. Build and upload

With PlatformIO installed:

```bash
pio run --target upload
pio device monitor
```

## How It Works

1. On boot, the ESP32 connects to WiFi and loads the stored `refresh_token`
2. It exchanges the refresh token for a short-lived `access_token` via `accounts.spotify.com/api/token`
3. Every few seconds, it polls `GET /v1/me/player/currently-playing`, filtering the JSON response to only the fields it needs (track name, artist, progress, duration, playback state) to keep memory usage low
4. The OLED display renders the track info, an interpolated progress bar (so it animates smoothly between polls), and a play/pause icon
5. Button presses trigger `PUT`/`POST` requests to the corresponding Spotify playback endpoints (`play`, `pause`, `next`, `previous`)

## License

MIT
