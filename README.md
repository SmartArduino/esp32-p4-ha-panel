[中文](README.zh-CN.md) | English

# Home Panel

**A Home Assistant wall panel with a built-in camera, on one ESP32-P4 board.** Tap tiles on the 5-inch touch screen to switch lights, read your sensors at a glance, and watch the board's camera from the Home Assistant dashboard.

<p align="center"><img src="docs/ui-preview.png" width="640" alt="Home Panel: a page of light and switch tiles, and a page of sensor tiles"></p>
<p align="center"><sub>Rendered from the UI layout with sample data. Photos of the board follow.</sub></p>

> **Status:** builds cleanly with ESP-IDF v5.5.3. The on-board test of this first version is still pending, so expect rough edges and please [report what you see](../../issues).

**Board site:** [wiring and ESP-IDF setup](https://p4a.doit.am/en/docs/) · [pins and schematic](https://p4a.doit.am/en/hardware/) · [project page](https://p4a.doit.am/en/apps/ha/)

## What it does

| | |
| --- | --- |
| **Touch panel** | Lights, switches, fans and helpers as tiles. Tap to toggle. The tile follows the real state, also when something else switches the light. |
| **Sensors** | Temperature, humidity, power, battery, doors, windows and motion, updated live. |
| **Camera** | The board's 1080p camera as an MJPEG stream (960×540) that Home Assistant can show and record. Encoding runs on the P4's hardware JPEG encoder, and only while somebody is watching. |
| **Zero entity setup** | Give it your Home Assistant address and a token. It finds your lights, switches and common sensors by itself. You can also list exactly which entities to show. |
| **Chinese names** | Entity names in common Chinese characters display correctly. |

It talks to Home Assistant over the official WebSocket API on your local network. No cloud, no add-on and no custom integration to install.

## Hardware

One board, nothing to wire:

- **ESPP4-A dev board** (ESP32-P4 DevKit v1.1) with the 4.96" MIPI-DSI touch screen and the GC4023 camera that come in the kit.
- A USB-C cable or 5 V supply.

Where to buy: [Doiting store](https://www.doiting.com/product/esp32-p4-development-board-with-espp4-a-module-dual-core-risc-v-dual-band-wi-fi-6-bluetooth-5-4-mipi/) (international) · [Taobao](https://item.taobao.com/item.htm?id=1095988190697) (China).

The module has 2.4 GHz and 5 GHz Wi-Fi built in. Put the panel on your 5 GHz network and the video stream stays off the crowded 2.4 GHz band that your Zigbee and Bluetooth devices share.

## Set up

You need ESP-IDF v5.5 or later (built here with v5.5.3).

**1. Create an access token.** In Home Assistant, open your profile (bottom left), then **Security**, and create a **long-lived access token**. Copy it.

**2. Configure and flash.**

```sh
git clone --recursive https://github.com/SmartArduino/esp32-p4-ha-panel
cd esp32-p4-ha-panel
idf.py menuconfig        # open "Home Panel"
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

In the **Home Panel** menu fill in:

| Setting | Example |
| --- | --- |
| Wi-Fi name and password | your network, 2.4 GHz or 5 GHz |
| Home Assistant address | `http://192.168.1.20:8123` (use the IP address, `.local` names are not resolved) |
| Long-lived access token | the token from step 1 |
| Entities to show (optional) | `light.living_room,switch.fan,sensor.bedroom_temperature` |

The settings land in `sdkconfig`, which git ignores, so your token is not committed.

On boards with ESP32-P4 revision v3.x, flashing needs esptool 4.12.0 or later (`pip install -U esptool` inside the ESP-IDF environment).

**3. Add the camera to Home Assistant.** The panel's **Camera** tab shows its address. In Home Assistant go to **Settings → Devices & services → Add integration → MJPEG IP Camera** and enter:

| Field | Value |
| --- | --- |
| MJPEG URL | `http://<panel address>:81/stream` |
| Still image URL | `http://<panel address>/snapshot.jpg` |

You can also open `http://<panel address>` in any browser to watch.

## Good to know

- One viewer can watch the live stream at a time. Snapshots are not limited.
- The stream has no password. Keep the panel on a network you trust, and do not forward its ports to the internet.
- The access token gives full control of your Home Assistant. Anyone who can read the board's flash can read the token.
- Without an entity list the panel shows up to 12 controls and 12 sensors. With a list it shows up to 24 entities in your order.
- Covers appear only when you list them, so a garage door never opens from an accidental tap on an auto-picked tile.

## The same board runs PXA: games included

<p align="center"><img src="https://raw.githubusercontent.com/SmartArduino/pxa-workspace/master/docs/images/pxa-store-install-espp4-a.gif" width="220" alt="ESPP4-A running PXA: opening the store and installing an app"></p>

Home Panel is a single-purpose firmware. The same ESPP4-A board also runs [PXA](https://pxa.doit.am), an open-source app system with a desktop and an app store. Flash PXA and the panel on your desk becomes a small game console and app device: games and apps install from the store over Wi-Fi, no reflashing between them.

- Flash PXA from the browser: [pxa.doit.am/flash](https://pxa.doit.am/flash)
- Browse the store: [app.doit.am](https://app.doit.am)
- Source: [pxa-system](https://github.com/SmartArduino/pxa-system) · [pxa-apps](https://github.com/SmartArduino/pxa-apps) · [pxa-workspace](https://github.com/SmartArduino/pxa-workspace)

The two are separate firmwares today: the board runs either Home Panel or PXA, and you switch by flashing. A Home Assistant app inside PXA, so that both live side by side, is on the wish list below.

## How it works

| File | Job |
| --- | --- |
| [`main/ha.c`](main/ha.c) | WebSocket client: authenticates, loads all states once, then follows `state_changed` events and sends `homeassistant.toggle`. |
| [`main/ui.c`](main/ui.c) | LVGL 9 tiles and tabs. |
| [`main/camera.c`](main/camera.c) | V4L2 capture, half-size scaling on the pixel accelerator, hardware JPEG, two small HTTP servers. |
| [`main/net.c`](main/net.c) | Wi-Fi station that reconnects by itself. |

Wi-Fi uses the standard `esp_wifi` API. The board definitions and the wireless component come from the [ESPP4-A repository](https://github.com/SmartArduino/ESPP4-A), included as a submodule under `third_party/`.

## Wish list

- Set up Wi-Fi and the token on the touch screen instead of `menuconfig`.
- Brightness sliders, climate and media tiles.
- Camera preview on the panel itself, and H.264 over RTSP.
- A Bluetooth proxy for Home Assistant, using the module's BLE.
- A Home Assistant app for PXA.

Pull requests are welcome.

## Related

- [esp32-p4-airscope](https://github.com/SmartArduino/esp32-p4-airscope): dual-band Wi-Fi and BLE scanner for the same board.
- [esp32-p4-mijia-panel](https://github.com/SmartArduino/esp32-p4-mijia-panel): an unofficial Mi Home (Mijia) touch panel for the same board, logged in by QR code from the Mi Home app.
- [esp32-p4-music-player](https://github.com/SmartArduino/esp32-p4-music-player): a touch-screen music player for the same board, with MP3/WAV from a TF card, album art and synced lyrics.
- [xiaozhi-esp32-p4-a](https://github.com/SmartArduino/xiaozhi-esp32-p4-a): the XiaoZhi AI voice assistant ported to the same board.
- [esp32-p4-wifi-csi](https://github.com/SmartArduino/esp32-p4-wifi-csi): camera-free activity recognition from 5 GHz Wi-Fi CSI, with inference on an ESP32-P4 (built for the Espressif Function EV Board).
- [esp32-p4-live-voice](https://github.com/SmartArduino/esp32-p4-live-voice): live voice and video conversation with the OpenAI Live API, with Wi-Fi and API key set over Bluetooth from a web page (unofficial, not run on the board yet).
- [esp32-p4-cast](https://github.com/SmartArduino/esp32-p4-cast): a wireless display for Android phone mirroring, a PC screen shared from the browser, photos, and AirPlay and DLNA music (it builds, not run on the board yet).
- [esp32-p4-matter-panel](https://github.com/SmartArduino/esp32-p4-matter-panel): a Matter controller with a touch screen: scan a device's QR code with the camera, then control lights, blinds, climate, locks and sensors over the local network (it builds, not run on the board yet).
- [tessera-deck](https://github.com/SmartArduino/tessera-deck/tree/espp4-a): a touch macro panel for your PC on the same board, connected over USB (port of an MIT project; it builds, not run on the board yet).
- [awesome-esp32-p4](https://github.com/SmartArduino/awesome-esp32-p4): 130+ open-source projects for the ESP32-P4.

## License

Apache-2.0, see [LICENSE](LICENSE). The wireless component in the ESPP4-A submodule is a prebuilt library under its own licence; see that repository's NOTICE.

Home Assistant is a trademark of its owners. This project is not affiliated with or endorsed by the Home Assistant project.
