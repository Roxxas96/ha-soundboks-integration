# How to transform your speaker

The speaker can't be turned on over Bluetooth: its radio is off along with it. This guide adds a
small ESP32 **inside** the speaker that presses the power button for it, so the integration's
power button works from Home Assistant. Since it's wired to the battery anyway, the ESP32 also
measures it, which this speaker generation doesn't report over Bluetooth. While the speaker is on,
it doubles as an ESPHome Bluetooth proxy right next to it.

> **At your own risk.** This means opening the speaker, soldering onto its boards and tapping its
> battery. It certainly voids the warranty. Everything below was measured on one speaker (hardware
> `5506_DUAL_SPK`, battery BB3.1): **measure yours before soldering anything**. Nothing in this
> guide comes from or is endorsed by SOUNDBOKS.

The integration itself stays generic: it only needs a **turn-on action** (a script) and,
optionally, a **battery sensor** ([Options](../README.md#options)). This guide is one way to
provide both.

## How it works

```text
 Home Assistant                         MQTT broker              ESP32 in the speaker
 ──────────────                         ───────────              ────────────────────
 media player "turn on"
   → turn-on action (script)
   → publish {"requested_at": <now>}  ─→ retained on
                                         soundboks/<serial>/
                                         power/request
                                                                 wakes every 25 s, joins Wi-Fi,
                                                         ←────── subscribes, gets the request
                                                                 fresh and speaker off?
                                                                   → taps the power button
                                                                   → clears the request once on
   speaker advertises again
   → media player shows "on"
 after 2 min: clears the request
 itself (in case the ESP32 didn't)
```

- **Two modes.** Speaker off: deep sleep, waking every 25 s for about 3 s. Speaker on: awake,
  acting as a Bluetooth proxy, reporting the battery every minute. A sense line tells the ESP32
  which one it's in, and wakes it straight away when the speaker is turned on by hand.
- **Turning on takes up to ~30 s**, from the tap in Home Assistant to the speaker powering up. The
  media player shows "on" a few seconds later, once the speaker advertises.
- **The battery** is published to MQTT as `{"voltage": 13.21, "percent": 62}`: every 10 minutes
  while the speaker is off, every minute while it's on. A Home Assistant MQTT sensor reads it, and
  the integration's **Battery sensor** option shows it on the speaker's device.

### Safety rules built in

- **It never presses while the speaker is on.** The button toggles; the ESP32 presses only when its
  sense line says the speaker has been off for at least 2 s.
- **A stale request never fires.** The request carries its time. Older than 2 minutes, it's
  ignored and cleared; Home Assistant clears it after 2 minutes anyway. If the ESP32 doesn't know
  the time yet (just after a battery swap), it doesn't press.
- **A missed press is retried** on the next wake until the request goes stale. A tap can't turn the
  speaker off (that needs a 2 s hold), so a retry is harmless.
- **Nothing on the device can control Home Assistant.** The ESP32 holds only an MQTT user limited
  to its own topics, not a Home Assistant token: it's in a speaker that gets lent out.
- **Only shared power** between the ESP32 and the speaker: the button and the sense line both go
  through optocouplers.

## What you need

### Parts

| Part | Why |
|---|---|
| Seeed XIAO ESP32-C3 | Low deep-sleep draw (~44 µA), small. Avoid boards with an always-on regulator or LEDs |
| 3.3 V step-down converter, wide input, low idle draw (e.g. SparkFun BabyBuck AP63203, 3.8–32 V in) | Feeds the XIAO's 3V3 pin from the battery |
| Inline fuse holder, 5×20 mm, with a 0.5 A fuse | On the battery tap |
| 2 × PC817 optocouplers | One presses the button, one senses that the speaker is on |
| Resistors: 330 Ω, 2.2 kΩ, 100 kΩ, 1 MΩ, 2 × 100 kΩ (or one 200 kΩ) | Optocoupler LEDs, pull-up, battery divider |
| 100 nF capacitor | Across the divider's bottom resistor, for the ADC |
| Perfboard, thin silicone wire (24 AWG), heat-shrink | To build and insulate it |

Tools: soldering iron, multimeter, the screwdrivers to open the speaker.

### Software

- An **MQTT broker** reachable by Home Assistant and by the ESP32 on your Wi-Fi (e.g. Mosquitto),
  with **retained messages kept across restarts** (`persistence true`). The request is a retained
  message: the ESP32 only connects for a few seconds every 25 s.
- Home Assistant's **MQTT integration**, connected to that broker.
- **ESPHome** (2026.11 or newer was used), to build the firmware.

## 1. Measure the speaker

Open the speaker and check these three things with a multimeter **before building anything**. If
one fails on your speaker, stop: the rest of this guide won't work as is.

### Battery: live with the speaker off

- The pack (BB3.1) is **LiFePO4, 4 cells, 12.8 V nominal**, 7.8 Ah (~100 Wh). About 14.4–14.6 V
  full, 10–11 V empty. Mine read 13.2 V at about half charge.
- It must be live while the speaker is off. It is on this generation.
- **Tap point:** the thick red/black battery wires at the white 2-pin connector on the main board,
  next to J14. Don't tap the battery's own cable: besides − and + it carries a SIGNAL contact that
  must pass through untouched.

### Power button: a low-current momentary contact

- A 4-pin tactile switch on the control board (the lower board, with the Bluetooth module), right
  of the knob shaft seen from behind. Numbering the pins 1–4 from top-left to bottom-right: 1 and 2
  are joined, 3 and 4 are joined, and pressing connects the two sides.
- Speaker off, **pin 3 (or 4) is the higher side**: −3.3 V measured from 1 to 3. It's a 3.3 V
  pull-up line, and a press draws well under 0.01 mA.
- **Button pin 1 is ground** (it beeps to the amplifier board's GND).
- **On is an instant tap; off is a 2 s hold.** Bridging pins 1 and 3 through the meter's mA range
  turns the speaker on.

### A point that's live only when the speaker is on

- **J14**, the 2 × 8 header next to the button (to the front panel). **Pin 6** is 0 V with the
  speaker off and 3.3 V with it on (3.1–3.2 V while music plays), steady through volume changes,
  and drops at once when it turns off.
- Avoid pins 8, 10 and 12 (also live when on, but likely signal lines) and pin 2 (always on).

## 2. Wire it

```text
 Battery + (tap) ── 0.5 A fuse ──┬── step-down IN ── step-down 3.3 V OUT ── XIAO 3V3
                                 │
                                 └── 1 MΩ ──┬── XIAO D1 (GPIO3)
                                           200 kΩ ‖ 100 nF
                                            │
 Battery − (tap) ───────────────────────────┴── step-down GND ── XIAO GND

 Press:  XIAO D3 (GPIO5) ── 330 Ω ── PC817 #1 anode;   cathode ── XIAO GND
         PC817 #1 collector ── button pin 3;           emitter ── button pin 1

 Sense:  J14 pin 6 ── 2.2 kΩ ── PC817 #2 anode;        cathode ── button pin 1
         PC817 #2 collector ── XIAO D2 (GPIO4), with 100 kΩ to XIAO 3V3
         PC817 #2 emitter ── XIAO GND
```

| XIAO pin | GPIO | Role |
|---|---|---|
| D3 | GPIO5 | Presses the button through PC817 #1 |
| D2 | GPIO4 | Speaker on (low) or off (high), through PC817 #2. Also the deep-sleep wake pin |
| D1 | GPIO3 | Battery voltage through the divider (14.6 V → ~2.4 V) |
| 3V3, GND | – | From the step-down converter |

Notes:

- The divider (1 MΩ over 200 kΩ, ratio 6) draws about 12 µA. Change `divider` in the firmware if
  you use other values.
- The 2.2 kΩ on the sense LED draws under 1 mA from J14 pin 6, light enough not to load it.
- GPIO2, 8 and 9 are the C3's strapping pins: avoided. The sense line has to be on GPIO0–5, the
  only pins the C3 can wake from deep sleep on. The battery uses ADC1, which works with Wi-Fi on.
- Build and test everything on a breadboard outside the speaker first, with short leads to the
  three points. Then move it to perfboard, insulate it, and fix it away from the amplifier's heat.

## 3. Flash the firmware

The firmware is in [`esphome/`](esphome/): [`soundboks.yaml`](esphome/soundboks.yaml) and its
helper [`soundboks.h`](esphome/soundboks.h). Copy both into your ESPHome folder.

1. Set the substitutions at the top of `soundboks.yaml`:
   - `serial`: the number after `AppControl #` in the speaker's Bluetooth name (the integration
     names the speaker after it, e.g. `SOUNDBOKS #000000`). It names the MQTT topics and user.
   - `broker`: your MQTT broker's address on your Wi-Fi.
   - `press_time`, `divider`, `cells` if your measurements differ.
2. Add these to your ESPHome `secrets.yaml`: `wifi_ssid`, `wifi_password`, `soundboks_api_key`
   (`openssl rand -base64 32`), `soundboks_ota_password`, `soundboks_mqtt_password`.
3. **Flash over USB before installing it, with the board not connected to the speaker's battery.**
   USB and the step-down converter must never power the XIAO at the same time.
4. Afterwards, update it over the air, **with the speaker on**: while it's off, the ESP32 sleeps
   almost all the time and can't be reached.

## 4. Set up the broker and Home Assistant

Replace `000000` below with your speaker's serial.

### The ESP32's MQTT user

Give the ESP32 its own user, limited to its own topics. With Mosquitto, in the ACL file:

```text
user soundboks-000000
topic readwrite soundboks/000000/#
```

Home Assistant's user needs read and write on `soundboks/000000/#` too.

### The turn-on script

Add it to `scripts.yaml`. It leaves the request, then clears it after 2 minutes so it can never
turn the speaker on later:

```yaml
soundboks_power_on:
  alias: Turn on the SOUNDBOKS
  sequence:
    - action: mqtt.publish
      data:
        topic: soundboks/000000/power/request
        payload: '{"requested_at": {{ now().timestamp() | int }}}'
        retain: true
        qos: 1
    - delay:
        minutes: 2
    - action: mqtt.publish
      data:
        topic: soundboks/000000/power/request
        payload: ''
        retain: true
        qos: 1
  mode: restart
```

A Home Assistant restart cancels that 2-minute wait, so also clear any leftover request at
startup, in `automations.yaml`:

```yaml
- id: soundboks_clear_request_on_start
  alias: SOUNDBOKS - Clear power-on request at startup
  triggers:
    - trigger: homeassistant
      event: start
  actions:
    - action: mqtt.publish
      data:
        topic: soundboks/000000/power/request
        payload: ''
        retain: true
        qos: 1
  mode: single
```

### The battery sensors

In `configuration.yaml`. The firmware doesn't use MQTT discovery, so you define them here:

```yaml
mqtt:
  sensor:
    - name: "SOUNDBOKS ESP32 battery"
      unique_id: soundboks_esp32_battery
      state_topic: soundboks/000000/battery
      value_template: "{{ value_json.percent }}"
      # Reported every 10 min while asleep: older means the ESP32 is gone
      expire_after: 1800
      device_class: battery
      unit_of_measurement: "%"
      state_class: measurement
    - name: "SOUNDBOKS ESP32 battery voltage"
      unique_id: soundboks_esp32_battery_voltage
      state_topic: soundboks/000000/battery
      value_template: "{{ value_json.voltage }}"
      expire_after: 1800
      device_class: voltage
      unit_of_measurement: "V"
      state_class: measurement
      suggested_display_precision: 2
```

### Plug it into the integration

1. Add the ESP32 to Home Assistant's ESPHome integration as usual (with the speaker on, so it's
   awake). It shows a **Speaker power** sensor and serves as a Bluetooth proxy.
2. Open the SOUNDBOKS integration's **Configure**:
   - **Turn-on action**: `script.soundboks_power_on`.
   - **Battery sensor**: `sensor.soundboks_esp32_battery`.

The media player now has a power-on button, and the SOUNDBOKS device shows the battery.

## 5. Test it

- With the speaker off, press power on the media player: the speaker turns on within ~30 s, and
  the retained request is cleared.
- Press it again while the speaker is on: nothing happens, and the request is cleared.
- Take the ESP32 off Wi-Fi (or the speaker out of range), press power, wait over 2 minutes, bring
  it back: the speaker must **not** turn on.
- Turn the speaker on by hand: the ESP32 wakes at once and shows up as an active Bluetooth proxy.
- The battery shows on the SOUNDBOKS device, both while it's off and while it plays.

## Limits

- **Battery drain not measured yet.** It's estimated at a few percent of the pack per week while
  the speaker is off (about 3 s awake every ~28 s). It drains the speaker's battery even while the
  speaker isn't in use.
- **Home Wi-Fi only.** Away from it, the ESP32 finds no network, goes back to sleep, and you press
  the button by hand. A phone hotspot as a second Wi-Fi network only helps if the broker is
  reachable from there; that isn't covered here.
- **The battery percentage is coarse in the middle.** LiFePO4 voltage is flat between about 30 %
  and 80 %, so readings there move in big steps; near full and near empty they're reliable. A full
  charge then a full discharge is the way to check the curve in `soundboks.h`.
- One ESP32 per speaker, one topic set per serial.

## Troubleshooting

- **The ESP32 never shows up.** Check that it's seated properly in its socket and powered: about
  3.3 V on its 3V3 pin, and the fuse intact.
- **The broker logs "exceeded timeout" for it.** Normal: the ESP32 goes to deep sleep without
  disconnecting, every 25 s.
- **The request is never picked up.** Watch `soundboks/000000/#` with any MQTT client: the
  ESP32 clears the request within ~30 s when it's fresh. If it stays, check the ESP32's MQTT user
  and ACL, and that it reaches the broker's address from your Wi-Fi.
- **It pressed, but the speaker didn't come on.** The log says "will retry"; it presses again on
  the next wake. If it never works, check the optocoupler's orientation on the button (collector
  on the higher side).
