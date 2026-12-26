# Desk Companion

A tiny ESP32 buddy that sits on your desk and reacts to what your PC is doing: Claude Code sessions,
the music or video you're playing, the game you launched, every `git push`.

<p align="center"><img src="docs/screens/idle.gif" alt="Idle: the Ball smiles and blinks" width="420"></p>

The PC sends small JSON **events** over Wi-Fi; the companion turns them into an **expression** on its
128×64 two-colour OLED (yellow banner on top, blue face area below) and, sometimes, a short tune on its buzzer.

## Screens

Two characters live on the screen: **the Ball**, the round mascot with an antenna, for everything
everyday, and **the Mascot**, Claude Code's pixel-art critter, for everything Claude.

> The GIFs below are rendered from the real firmware drawing code (`compagnon/expressions.cpp` and
> `compagnon/etat.cpp`), fed with real events. Banner texts are the firmware's own, some in French.

### Everyday

| | | |
|:-:|:-:|:-:|
| <img src="docs/screens/idle.gif" width="260"> | <img src="docs/screens/music.gif" width="260"> | <img src="docs/screens/video.gif" width="260"> |
| **Idle**: smiles and blinks now and then. The banner only speaks up if Wi-Fi drops. | **Music**: dances between bouncing notes; title and artist scroll in the banner. | **Video**: wide-eyed, stares at a small screen with a ▶; title and channel scroll in the banner. |
| <img src="docs/screens/push.gif" width="260"> | <img src="docs/screens/game.gif" width="260"> | <img src="docs/screens/no_music.gif" width="260"> |
| **Git push**: looks up in awe as an arrow flies, with a victory fanfare. | **Gaming**: gamer headset on, focused frown, controller in hand. Replaces Idle while a Steam or Lutris game runs. | **Silence**: music button pressed while no track or video plays ("Silence radio"). |
| <img src="docs/screens/asleep.gif" width="260"> | <img src="docs/screens/volume.gif" width="260"> | |
| **Asleep**: after 2 minutes with no event from any PC. Eyes closed, "z"s rising. The music button shows "Gros dodo temps". | **Volume**: turning the knob. Looks up at a speaker and a bar that fills with the volume; empty means muted. | |

### Room temperature and humidity

With the DHT11 plugged in, the Ball shows that it is cold or hot, and that the air is dry or humid,
silently, when idle or asleep.

| | |
|:-:|:-:|
| <img src="docs/screens/idle_cold.gif" width="260"> | <img src="docs/screens/idle_hot.gif" width="260"> |
| **Cold**: wrapped in a scarf, shivering now and then. | **Hot**: a bead of sweat on its temple, mouth in an "o". |
| <img src="docs/screens/asleep_cold.gif" width="260"> | <img src="docs/screens/asleep_hot.gif" width="260"> |
| **Cold, asleep**: blanket up to the chin. | **Hot, asleep**: sweating in its sleep. |
| <img src="docs/screens/idle_dry.gif" width="260"> | <img src="docs/screens/idle_humid.gif" width="260"> |
| **Dry**: a glass of water with a straw, to its left. | **Humid**: a little cloud with a few drops, to its left. |
| <img src="docs/screens/asleep_dry.gif" width="260"> | <img src="docs/screens/asleep_humid.gif" width="260"> |
| **Dry, asleep**: the glass stays by its side. | **Humid, asleep**: the cloud too. |
| <img src="docs/screens/asleep_cold_humid.gif" width="260"> | |
| **Both at once**: temperature and humidity add up, here cold and humid, asleep. | |

### Claude Code

| | | |
|:-:|:-:|:-:|
| <img src="docs/screens/waiting.gif" width="260"> | <img src="docs/screens/done.gif" width="260"> | <img src="docs/screens/working.gif" width="260"> |
| **Waiting**: a session needs you (permission prompt). Waves until you answer, with a two-note chime. | **Done**: a session finished its turn. Happy hops and a short rising bell. | **Working**: shown by the Claude button, with the session count when several are open. |
| <img src="docs/screens/no_claude.gif" width="260"> | | |
| **No Claude**: Claude button pressed with no known session. | | |

## How it behaves

- **Fallback screen**: when nothing else is showing, the companion returns to *Waiting* if a Claude
  session waits for you, otherwise *Gaming* if a game runs, otherwise *Idle*. After 2 minutes with no
  event at all, it falls asleep (eyes closed, rising "z"s) and *Asleep* replaces *Idle* until the next event.
- **Temporary screens** (Done, Music, Video, Push) show for a few seconds, then return to the fallback.
- **Two buttons** show a quick reminder on top of the current screen, silently: the **music button**
  shows the current track or video (or *Silence*), the **Claude button** shows the most urgent session
  (waiting > working > done, or *No Claude*).
- **Holding the music button** for about 1 s replaces that reminder with the room's temperature and
  humidity ("22°C   45 %") for 3 s, or "pas de capteur" when the sensor hasn't answered for 2 min.
- **Cold and hot**: the Ball is cold from 18 °C down until it gets back to 20 °C, and hot from 27 °C
  up until it drops to 25 °C. It only changes how *Idle*, *Asleep* and the temperature reminder look.
- **Dry and humid**: the air is dry from 30 % down until it gets back to 35 %, and humid from 70 % up
  until it drops to 65 %. Like cold and hot, it only changes *Idle*, *Asleep* and the temperature reminder.
- **The volume knob** sets the volume of every tune, from muted at one end to full at the other, even
  for a tune already playing. Turning it shows *Volume* on top of the current screen while it moves and
  for 2 s after; it doesn't wake the companion up.
- Up to **8 Claude sessions** are tracked in parallel; a session silent for 12 h is forgotten.
- Only one thing plays at a time: a new track replaces the current video and vice versa. The PC tells
  them apart by the address of what plays (YouTube, Twitch, Netflix…, or a local video file → video;
  anything else, YouTube Music included → music).
- Music, video and game state are re-sent by the PC every 10 s and forgotten after 30 s without news.

The full domain vocabulary and rules live in [`GLOSSARY.md`](GLOSSARY.md) (French).

## Hardware

| Part | Connection |
|---|---|
| ESP32 dev board | — |
| SSD1306 OLED 128×64, yellow/blue, I²C (`0x3C`) | SDA → GPIO 21, SCL → GPIO 22 |
| Passive buzzer | GPIO 18 |
| 10 kΩ potentiometer (volume) | ends → 3V3 and GND (never 5 V), wiper → GPIO 34 |
| Music button | GPIO 27 ↔ GND (internal pull-up) |
| Claude button | GPIO 26 ↔ GND (internal pull-up) |
| DHT11 temperature/humidity sensor (optional, 3-pin module) | VCC → 3V3, data → GPIO 25, GND → GND |

A bare 4-pin DHT11 also needs a resistor of about 10 kΩ between data and 3V3. Place the sensor a few
centimetres away from the ESP32, which runs warm, and near an opening of the enclosure.

`outils/scan_i2c` and `outils/test_affichage` help check the wiring and the screen.

## Firmware

Requires the ESP32 Arduino core **3.x** and the libraries *Adafruit GFX*, *Adafruit SSD1306*, *DHT sensor library* (Adafruit), *Adafruit Unified Sensor*
and *ArduinoJson*.

```sh
cp compagnon/secrets.example.h compagnon/secrets.h   # then fill in your Wi-Fi SSID and password
arduino-cli compile --fqbn esp32:esp32:esp32 compagnon
arduino-cli upload  --fqbn esp32:esp32:esp32 -p /dev/ttyUSB0 compagnon
```

Once connected, the companion answers at `http://compagnon.local` (mDNS).

## Sending events

One route, `POST /event`, with a JSON body: `type`, an optional `text` (a `\n` splits the banner into two
lines), plus `artist` for music and video (the channel) and `session` for Claude events.

```sh
curl -X POST -H 'Content-Type: application/json' \
  -d '{"type":"git_push","text":"main\nmy-project"}' http://compagnon.local/event
```

| Type | Screen | Sound |
|---|---|---|
| `claude_waiting` | Waiting | chime |
| `claude_done` | Done | bell |
| `claude_working`, `claude_end` | updates session state | — |
| `music` / `music_stop` | Music / stops the track or video | — |
| `video` | Video (same fields as `music`: `text` = title, `artist` = channel); replaces the current track | — |
| `game` / `game_stop` | Gaming as fallback / back to Idle | — |
| `git_push` | Push | fanfare |

## PC side

Ready-made senders live in [`hooks/`](hooks/README.md) (Linux; need `jq` and `curl`; target overridable with `COMPAGNON_URL`):

- `compagnon-hook.sh`: Claude Code hooks (`Stop`, `Notification`, `SessionEnd`…), see `settings-extrait.json`.
- `compagnon-push.sh`: a global git `reference-transaction` hook that fires on every successful push.
- `compagnon-musique.sh`: follows `playerctl` and sends `music` or `video`, run as a systemd user service.
- `compagnon-jeu.sh`: detects Steam (native or Proton) and Lutris games, run as a systemd user service.

Installation steps are detailed in [`hooks/README.md`](hooks/README.md) (French).

## Tests

```sh
make test
```

Runs the state-logic unit tests on the PC (`g++`, no Arduino needed) and the shell tests of every hook.
