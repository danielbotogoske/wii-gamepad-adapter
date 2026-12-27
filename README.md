# Wii Gamepad Adapter

> A fork of [wii-gamepad-adapter](https://github.com/MaxLiebe/wii-gamepad-adapter)
> by **Max Liebe**, who built the adapter this one stands on. See
> [Credits](#credits) for what comes from where.

Play the Wii with a modern Bluetooth gamepad. One original ESP32, no wires to
the console: the gamepad connects to the ESP32, and the ESP32 shows up on the
Wii as a **Wii Remote**: held sideways, with a Classic Controller, or with a
Nunchuk.

- Gamepads: anything [Bluepad32](https://github.com/ricardoquesada/bluepad32)
  supports, over Bluetooth Classic or BLE (DualSense, DualShock 4, Switch Pro,
  8BitDo, Xbox Wireless, Stadia, Steam, ...).
- Wii side: [WiimoteAnything](https://github.com/MaxLiebe/wiimote-anything)
  emulates the remote and its Classic Controller extension.
- Both share one BTstack instance on one radio.

Rumble from the Wii drives the gamepad's motors. The Wii's player LEDs show on
the gamepad's player LEDs, if it has them. The light bar shows the mode: blue for
the sideways remote, green for the Classic Controller, orange for the Nunchuk,
dimmed while the Wii is not connected.

## Hardware

An **original ESP32** dev board (ESP32-WROOM-32 / ESP32-WROVER). The ESP32-S3,
C3, C6 and H2 have no Bluetooth Classic radio and cannot talk to a Wii.

## Build and flash

You need ESP-IDF 5.5 or 6.x.

```bash
git clone --recursive https://github.com/danielbotogoske/wii-gamepad-adapter.git
cd wii-gamepad-adapter
./apply-patches.sh   # Linux, macOS or Git Bash
idf.py set-target esp32
idf.py build flash monitor
```

Already cloned without `--recursive`? Run
`git submodule update --init --recursive`, then `./apply-patches.sh`. It applies
this fork's changes to the two libraries, which are in `patches/`.

## First-time pairing

Pair the gamepad first, then the Wii.

1. Boot the ESP32 and put the gamepad in pairing mode (table below). The log
   shows `Gamepad ready`.
2. With no Wii remembered yet, the sync window opens by itself for 20 s.
   Press the red **SYNC** button on the Wii (behind the SD card door). The log
   shows `Wii connected`.

Both are remembered across reboots.

| Gamepad | Pairing mode |
| --- | --- |
| DualSense / DualShock 4 | Hold **Create/Share + PS** until the light bar flashes |
| Switch Pro | Hold the small **sync** button on top |
| Xbox Wireless (BLE firmware) | Hold the **pair** button on top until the logo flashes fast |
| 8BitDo (SN30 Pro, Pro 2, ...) | Switch it on in a mode (below), then hold **Pair** for 3 s |

8BitDo pads pair separately in each mode, so pick one and stay with it:

| Power-on combo | Mode |
| --- | --- |
| **Start + Y** | Switch |
| **Start + B** | Android (D-Input) |
| **Start + X** | Windows (X-Input) |
| **Start + A** | macOS |

If a pad that was paired before refuses to connect, hold **BOOT** for 5 s to
forget all gamepads (and the Wii), then pair again.

## Every day

- Turn the gamepad on (PS / Home). It reconnects to the ESP32, and the ESP32
  connects to the Wii. If the Wii was not ready, any button press retries.
- When the Wii drops the remote (a game or homebrew app starting, radio
  trouble), the ESP32 pages it again back to back, like a real remote, for up
  to 60 s (15 s when the Wii reported "powered off", which some reloads do).
- Wii switched off for good (or HOME menu → disconnect): press a button to
  reconnect.
- Gamepad switched off or out of range: the Wii link stays up with all inputs
  released, so the game sees an idle remote until the gamepad is back.

## Modes

Hold **Select/Share + a D-pad direction** for 1 s. The gamepad rumbles, and the
mode is remembered across reboots. First boot: Classic Controller.

| Shortcut | Mode | Rumbles |
| --- | --- | --- |
| Select + left | Wii Remote, held sideways | 1 |
| Select + up | Wii Remote + Classic Controller | 2 |
| Select + right | Wii Remote + Nunchuk | 3 |

A DualShock 4 also says the new mode on its own speaker, once the rumble stops:
"Wii Remote", "Classic" or "Nunchuk". It says "Connected" 2.5 s after the Wii
connects, and "Disconnected" when the Wii has been gone for 4 s, so short drops
go unmentioned. The panel sets the volume; 0% turns the voice off. A gamepad
that is not made by Sony may stay silent.

## Controls

| Gamepad (position) | Remote (sideways) | Classic Controller | Nunchuk |
| --- | --- | --- | --- |
| D-pad | D-pad, turned for sideways play | D-pad | D-pad |
| Left stick | D-pad | Left stick | Nunchuk stick |
| Right stick | Pointer | Right stick | Pointer |
| South / East | 2 / A | b / a | A / B |
| West / North | 1 / B | y / x | 1 / 2 |
| L1 / L2 | - | ZL / L | C / Z |
| R1 / R2 | Shake / B | ZR / R | Shake / B |
| L3 / R3 | - / center pointer | - | Shake Nunchuk / center pointer |
| Select / Start / Home | - / + / HOME | - / + / HOME | - / + / HOME |
| Motion sensors | Tilt and shake | not used | Tilt, shake and pointer |

Tilt comes from the gyroscope and accelerometer together, and shakes are
amplified; a quick wrist movement to and fro sends one full shake, like R1
(`SHAKE_GAIN`, `TWIST_THRESHOLD` in `main/input_map.c`). Sideways, the tilt
moves in steps so that it does not flicker: 10 degrees unless the phone panel
says otherwise.
The gyroscope pointer is relative and drifts: press R3 to center it. MotionPlus
is not emulated.

## Phone panel

Set the adapter up from a phone: open
**<https://danielbotogoske.github.io/wii-adapter-panel/>** in Chrome on Android,
tap **Conectar** and pick **Wii Adapter**. The page is in Portuguese.

It shows the mode, connections, gamepad battery and drop counters, switches modes
and changes what each button does. There is one button map per mode; a change
applies at once and is stored in flash.

- The page talks to the adapter directly, over Bluetooth LE. It sends nothing to
  a server, and it only reaches an adapter within Bluetooth range.
- The adapter asks for no password: anyone in range can open the panel and change
  its settings. Set `ADAPTER_ENABLE_PANEL 0` in `main/main.c` to leave it out.
- Its source is the `web/` folder. To host your own copy, serve all of it over
  HTTPS, which Web Bluetooth needs.
- Chrome can install it as an app, and once opened it also works without internet.

The panel also sets which way the sideways remote tilts: all axes, left and
right only, or forwards and backwards only. A button can do the same while it
is held.

Buttons can tilt the sideways remote too. Give L2 and R2 "Inclinar para a
esquerda" and "Inclinar para a direita": the further they are pressed, the
further it tilts, in the same steps, up to the angle set in the panel. The
gamepad's own tilt adds to it unless the axes are set to "Nenhum, só botões".

In Nunchuk mode the pointer follows the gyroscope and the right stick, or only
one of them. A button can switch between them while playing.

Each stick has its own deadzone, stored in the profile: 8 percent unless the
panel says otherwise. The panel shows how far the released sticks really are
from the center. The light bar has a brightness for all modes, and the
DualShock 4 voice a volume.

The panel also sets how often to report to the Wii, how many reports may wait
for the radio, and how often a DualShock 4 reports. These are targets: compare
them with the measured rates, and with the count of pauses longer than a frame.

Mode, buttons, pointer and tilt belong to a profile, and there is room for 8.
Changes go to the active profile. Light bar colours and brightness, the voice
volume and report rates are shared by all profiles. Firmware from before these settings
cannot read profiles saved by this one, and starts over with the default.

**Exportar** saves the active profile to a file, and **Importar** creates a
profile from one. The panel can also measure the reports to the Wii for 30
seconds and keep the results, to compare report rates.

## Buttons on the adapter

| Action | Effect |
| --- | --- |
| **BOOT** short press | Sync window (pair with a Wii, or re-pair) |
| Hold **Select + Start** 3 s | Same, from the gamepad |
| Hold **BOOT** 5 s | Forget the Wii and all gamepads |

The Bluepad32 console on the serial port also works (`list_bluetooth_keys`,
`del_bluetooth_keys`, ...).

## Options (`main/main.c`)

| Option | Default | |
| --- | --- | --- |
| `ADAPTER_ENABLE_BLE` | 1 | BLE gamepads. Scanning only runs while no gamepad is connected. |
| `ADAPTER_DEFAULT_MODE` | Classic | Mode on the very first boot. |
| `ADAPTER_LABEL_LAYOUT` (`main/button_map.c`) | 0 | Map face buttons by label instead of position. |
| `ADAPTER_SYNC_GPIO` | 0 | Sync / forget button (BOOT). -1 disables it. |

## How the sharing works

- `wiimote_init()` runs after `btstack_init()` and before `uni_init()`.
  WiimoteAnything owns L2CAP PSM 0x11 / 0x13 and forwards every channel that
  is not the console to Bluepad32. A gamepad's incoming channels reach
  Bluepad32 only once the link is authenticated and encrypted, as Bluepad32's
  own services would require (Switch-mode pads depend on that).
- The console is recognised by being the Wii synced before, by the Wii's class
  of device (`0x000448`), or by connecting during the sync window. Its
  connection and PIN requests are hidden from Bluepad32.
- The ESP32 radio stalls when it is slave on one link and master on another,
  so the ESP32 stays master on both. It pages the Wii itself with role
  switching refused. Once a gamepad is ready (never while it is still
  pairing), the adapter asks to be its master too, with sniff mode off and a
  short poll interval.
- The Wii link runs in sniff mode with a 5 ms interval, a fixed place on the
  radio, as the Wii sets up with a real remote. If the Wii does not ask for it,
  the adapter does. While it holds, at most 4 reports wait in the radio's queue.
  Keep the Wii's own parameters (one attempt, no timeout): with four attempts,
  the pointer and the tilt were uneven again.
- Speech goes to the DualShock 4 in HID report 0x12: four SBC frames (mono,
  32 kHz, bitpool 12) every 16 ms, only while a clip plays. The clips in
  `main/voices/` are stored encoded, about 8 KB per second. If the radio falls
  about 200 ms behind, the rest of the clip is dropped. `tools/make_voice.sh`
  makes a clip from a recording. The voice is Piper's `en_US-ljspeech-high`
  (public domain); the report format is the one documented by
  [ds4-wireless-audio](https://github.com/MarcOSJoestar/ds4-wireless-audio).
- When the Wii is lost or reports stall, the last 3 KB of the log are stored in
  flash and printed at the next start as `log:` lines.
- Gamepad first, then the Wii. Without a gamepad the Wii link is released
  (the pairing is kept).

## Troubleshooting

- **Gamepad never shows `Gamepad ready`:** forget everything (hold BOOT 5 s),
  then put the pad in pairing mode again. A `Device found: ... COD` log line
  shows that the ESP32 sees it at all.
- **Wii never connects during sync:** press SYNC on the Wii while the log says
  the sync window is open, and keep the ESP32 within a few metres.
- If you had an `sdkconfig` from an older build, delete it so
  `sdkconfig.defaults` applies.

## Credits

- [wii-gamepad-adapter](https://github.com/MaxLiebe/wii-gamepad-adapter) by Max
  Liebe: the original adapter. This fork starts at commit `18d633d` and keeps its
  history.
- [WiimoteAnything](https://github.com/MaxLiebe/wiimote-anything): the emulated
  Wii Remote and its extensions.
- [Bluepad32](https://github.com/ricardoquesada/bluepad32) by Ricardo Quesada:
  the gamepads.
- [BTstack](https://github.com/bluekitchen/btstack) by BlueKitchen: Bluetooth.
- [Petari](https://github.com/SMGCommunity/Petari) and
  [Dolphin](https://github.com/dolphin-emu/dolphin): read to learn how games use
  the remote. No code was taken from them.

What this fork adds:

- Sideways Wii Remote and Nunchuk modes, next to the Classic Controller
- Tilt, shake and pointer from the gamepad's motion sensors
- A phone panel with button maps, tilt settings, stick deadzones, game profiles
  and light bar colours
- The mode and the Wii connection spoken by a DualShock 4
- The fixed 5 ms radio slot a real Wii Remote has, for a smooth pointer, and a
  target of 200 reports a second instead of 100
- Fixes for gamepad connections, and a log of drops that survives a restart

Most of these changes were written with [Claude Code](https://claude.com/claude-code).

## License

MIT, as the original: see [`LICENSE`](LICENSE), which must stay with every copy.
The libraries keep their own licenses, also when only a built firmware is
shared:

| Library | License | Changed here |
| --- | --- | --- |
| WiimoteAnything | [MIT](https://github.com/MaxLiebe/wiimote-anything/blob/main/LICENSE) | yes, `patches/wiimote-anything.patch` |
| Bluepad32 | [Apache 2.0](https://github.com/ricardoquesada/bluepad32/blob/main/LICENSE) | yes, `patches/bluepad32.patch` |
| BTstack | [BlueKitchen's own](https://github.com/bluekitchen/btstack/blob/master/LICENSE) | no |

**BTstack is free for personal, non-commercial use only.** Selling an adapter
with this firmware needs a commercial license from BlueKitchen.
