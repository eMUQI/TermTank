# TermTank

English · [简体中文](README.zh-CN.md)

Keep a tank of ASCII fish on an ESP32-S3 touchscreen. Tap the water and the shoal swims over to feed. Double-tap the glass and they dart away. The tank runs completely offline, and fish never die if you forget to feed them.

[Download Firmware](https://github.com/eMUQI/TermTank/releases/latest) · [Install & Upgrade](docs/installation.md) · [Host Simulator](sim/README.md) · [User Guide](docs/user-guide.md)

<p align="center">
  <img src="docs/images/termtank.webp" width="680" alt="TermTank running on four Waveshare ESP32-S3 boards: shoaling fish feeding on a square AMOLED display, a clock on a round AMOLED display, and different themes on compact square and wide LCD displays">
</p>

## Make the Tank Yours

- **Meet the residents.** Silver Minnows cruise in shoals while crabs wait for food to sink to the floor. Swipe across the seaweed to trim it, collect bubble points, and unlock new species—9 regular creatures plus 3 hidden secrets.
- **Use it as a desk clock.** Pick a theme, turn on the clock, and set the time manually or sync over Wi-Fi. At night the fish slow down, and AMOLED displays dim automatically.
- **Try prism mode.** A beam-splitter prism makes the fish appear to float above your desk. [See it by day and night](#float-your-fish-in-midair)
- **Check on your tank from a phone.** An optional LAN web console lets you watch a live preview, feed the fish, and unlock or add species. [Phone setup & web console](docs/user-guide.md#手机配网)

## Float Your Fish in Midair

Place a beam-splitter prism on the display to see the fish reflected in the glass. In daylight, you can see the desk through the shoal. Turn off the lights and the glowing fish and seaweed seem to float in midair.

| Day · See-through tank | Night · Floating clock |
|:---:|:---:|
| <img src="docs/images/prism-day.webp" width="330" alt="Side view in daylight with Silver Minnows swimming above seaweed and the desk visible through the prism"> | <img src="docs/images/prism-night.webp" width="330" alt="Front view at night with fish swimming beneath a glowing clock in the prism"> |

[Set the mirror direction](docs/user-guide.md#分光棱镜) to match the prism’s orientation. Close the menu and hold the feed button for 1 second to enter prism mode. Hold it again for 1 second to exit.

- **Pure black background.** The status bar disappears so the fish and seaweed stand out.
- **Tap to feed.** Touch input pauses in prism mode. Press the feed button once to feed the fish. On boards with a QMI8658 motion sensor, you can also tap the top of the case.
- **Floating clock.** To get the look shown on the right, enable the clock and set the time before entering prism mode.

## Quick Start

### With a Board

Download and extract `termtank_v<version>_release.zip` from the [latest release](https://github.com/eMUQI/TermTank/releases/latest), then choose the image whose filename matches your board ID below.

| Waveshare Board | Display | Flash | Board ID | Feed Button |
| --- | --- | ---: | --- | --- |
| [ESP32-S3-Touch-AMOLED-2.16](https://www.waveshare.com/esp32-s3-touch-amoled-2.16.htm) | 480 × 480 square | 16 MiB | `amoled_2.16` | `KEY3` |
| [ESP32-S3-Touch-AMOLED-1.75C](https://www.waveshare.com/esp32-s3-touch-amoled-1.75c.htm) | 466 × 466 round | 32 MiB | `amoled_1.75c` | `BOOT` |
| [ESP32-S3-Touch-LCD-1.54](https://www.waveshare.net/shop/ESP32-S3-Touch-LCD-1.54.htm) | 240 × 240 square | 16 MiB | `lcd_1.54` | `BOOT` |
| [ESP32-S3-Touch-LCD-3.49 V2](https://www.waveshare.com/esp32-s3-touch-lcd-3.49.htm) | 640 × 172 wide | 16 MiB | `lcd_3.49` | `BOOT` |

For the 1.54-inch board, choose the [touch version](boards/waveshare/lcd_1.54/README.md). For the 3.49-inch board, only the V2 revision (`Rev1.1` on the PCB silkscreen) is supported, powered over USB. See the [board support matrix](docs/boards.md) for support tiers and limitations.

For a [fresh install](docs/installation.md#首次安装或清空重装), flash the `*_merged.bin` image for your board. Flashing a merged image erases saved tank progress and Wi-Fi credentials. After booting, pick English or Simplified Chinese, swipe up from the bottom edge to open the menu, and try switching themes under **Decor**.

### Upgrading Without Losing Your Save

To keep your fish and settings, follow the [upgrade guide](docs/installation.md#保留存档升级) to verify the device partition table before flashing the update binaries. Do not flash `*_merged.bin` or perform a full-chip erase.

### Without a Board

You can try TermTank right on your computer. With Python 3.10+ and a C++20-capable `g++` or `clang++` installed, run the following command from the repository root (use `python3` on Linux and macOS):

```sh
python sim/run.py --port 18766
```

Open the [local simulator](http://127.0.0.1:18766/) in your browser to feed fish, trim seaweed, switch boards, or fast-forward time with your mouse. [Simulator setup & controls](sim/README.md)

## Building from Source

Activate an ESP-IDF 6.1 environment, then run the packaging script from the repository root. Replace `all` with any board ID from the table above to build a single target.

```sh
python scripts/build_merged_bins.py --board all
```

The script verifies the binaries, checks the partition layout, and inspects the ELF for unexpected eFuse write symbols. The full release archive is written to `build/termtank_v<version>_release.zip`.

[Contributing](CONTRIBUTING.md) · [Porting to a New Board](docs/porting.md) · [Running Tests](tests/README.md) · [Changelog](CHANGELOG.md)

## License

TermTank's own source code is licensed under the [Apache License 2.0](LICENSE). Third-party code, fonts, and product photographs remain under their respective licenses and copyright notices.

- Board support packages are adapted from Waveshare and Espressif implementations; see the [BSP license](src/bsp/LICENSE). The Espressif mDNS component is licensed under Apache-2.0.
- Embedded bitmap font subsets are licensed under SIL OFL 1.1; see [font sources and licenses](src/render/FONT.md). Third-party licenses and notices are bundled in `third_party_notices/` in the release archive.
- The enclosure photographs in the preview image are from Waveshare and remain the property of their respective copyright holders.
