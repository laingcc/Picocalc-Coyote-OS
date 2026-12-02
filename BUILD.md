# Building Coyote OS

Coyote OS builds for two kinds of hardware from the same source:

| Target | Hardware | Build system | Output |
|---|---|---|---|
| **PicoCalc** | Raspberry Pi Pico / Pico 2 (W) in a PicoCalc | Pico SDK + CMake | `build/coyote.uf2` |
| **ESP32-S3** | The ZQ-4400 keyboard board (ESP32-S3-WROOM-1U-N16R8) with a 2.9" SSD1680 e-paper | ESP-IDF 5.5 | `esp32/build/coyote.bin` |

The PicoCalc build is described in [README.md](README.md#building-the-firmware). This file covers
the ESP32-S3 build in full, then how the two share code.

---

## ESP32-S3

### What the ESP32 build includes

The first ESP32 milestone is the **calculator and the text editor, without networking**: it is
built with `COYOTE_NO_AI=1`, the same option as the PicoCalc's no-AI build. Files live on an 8 MB
FAT partition in the module's flash, mounted at `/coyote` (the PicoCalc keeps them on the SD card).

Not yet ported: Wi-Fi and the AI chat, the network clock, USB disk mode, sound and the ST7789 LCD.
See [docs/plans/2026-11-30-esp32-port.md](docs/plans/2026-11-30-esp32-port.md) for the plan.

### 1. Install ESP-IDF

You need **ESP-IDF v5.5** (tested with v5.5.6). On Linux:

```sh
# prerequisites (Debian/Ubuntu)
sudo apt install git wget flex bison gperf python3 python3-venv cmake ninja-build ccache \
                 libffi-dev libssl-dev dfu-util libusb-1.0-0

mkdir -p ~/esp && cd ~/esp
git clone -b v5.5.6 --recursive --depth 1 --shallow-submodules \
    https://github.com/espressif/esp-idf.git esp-idf-v5.5.6
cd esp-idf-v5.5.6
./install.sh esp32s3          # toolchain for the S3 only: about 2-3 GB
```

ESP-IDF needs a few gigabytes of free disk space during installation.

To flash over USB as a normal user on Linux, you must be in the `dialout` group (or the
`uucp` group on Arch). Log out and back in after adding yourself:

```sh
sudo usermod -aG dialout $USER
```

On macOS and Windows, follow Espressif's
[Get Started guide](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32s3/get-started/)
instead; everything after this step is the same.

### 2. Set up the shell

Each new terminal needs the ESP-IDF environment:

```sh
. ~/esp/esp-idf-v5.5.6/export.sh
```

This puts `idf.py` on the `PATH` and sets `IDF_PATH`.

### 3. Build

```sh
cd esp32
idf.py build
```

The first build configures the project for the ESP32-S3 from `sdkconfig.defaults`, and takes a few
minutes. The output is `esp32/build/coyote.bin` (about 340 KB; the app partition is 4 MB), together
with the bootloader and the partition table.

If you change `sdkconfig.defaults`, delete the generated `esp32/sdkconfig` (or run
`idf.py fullclean`) so the new defaults are picked up. To change settings interactively, run
`idf.py menuconfig`; copy anything you want to keep into `sdkconfig.defaults`, because `sdkconfig`
is not committed.

### 4. Flash

Connect the board's USB-C port. The ESP32-S3's built-in USB-Serial-JTAG appears as
`303a:1001 Espressif USB JTAG/serial debug unit`, usually at `/dev/ttyACM0` on Linux
(`/dev/cu.usbmodem*` on macOS, a `COM` port on Windows).

```sh
idf.py -p /dev/ttyACM0 flash
```

`idf.py` resets the chip into its download mode, writes the bootloader, the partition table and the
app, verifies them and restarts the board. This works as long as the firmware already on the board
leaves the built-in USB port alone, which Coyote OS and a blank module both do.

#### When the board won't go into download mode

Firmware that takes over the USB port itself, such as MicroPython (it shows up as `303a:4001`), or
firmware that has crashed, can stop `idf.py` from resetting the chip; you'll see errors such as
`[Errno 71] Protocol error` or `Failed to connect`. Force download mode by hand:

1. On the J5 pads, **short BOOT (GPIO0) to GND** with tweezers or a wire.
2. Keep it shorted while you **tap RST to GND**, or while you unplug and replug the USB cable.
3. Release BOOT about a second later.
4. Check that the board shows up as `303a:1001` (`lsusb` on Linux) and stays there, then run
   `idf.py -p /dev/ttyACM0 flash` again.

The ROM's download mode stays until the next reset, so there's no hurry after step 3. If the board
appears as `303a:1001` for only a moment and then becomes something else, the BOOT short didn't
make contact: the chip booted the old firmware.

### 5. Watch the console

```sh
idf.py -p /dev/ttyACM0 monitor        # Ctrl+] to quit
```

The boot log and anything the firmware prints come out over the same USB port. A healthy start
ends with:

```
I (842) main_task: Calling app_main()
I (871) storage: FAT mounted at /coyote
```

The first boot formats the storage partition, so it takes a moment longer. You can combine the
steps: `idf.py -p /dev/ttyACM0 build flash monitor`.

On the screen, the first image is drawn with a full e-paper refresh, which takes about 18 seconds
on the black/white/red panel and flashes several times. After that, each change is a fast partial
update (under a second), and the panel does one full refresh after 30 seconds without a change to
clear ghosting and draw the red.

### Erasing

`idf.py flash` doesn't touch the storage partition, so your files survive reflashing. To start over
with an empty file system, or to clear the whole chip:

```sh
idf.py -p /dev/ttyACM0 erase-flash     # everything: next boot formats /coyote
```

---

## The board

| Signal | GPIO |
|---|---|
| Matrix columns (pull-ups, read) | 2, 1, 12, 17, 16, 18, 15, 4, 7, 6, 5 |
| Matrix rows (driven low one at a time) | 8, 11, 21, 9, 14, 13 |
| Display SPI: SCK, MOSI | 42, 41 |
| E-paper: CS, DC, RST, BUSY | 40, 39, 38, 47 |
| LCD: CS, backlight (shares SCK, MOSI, DC, RST) | 44, 43 |
| Battery voltage (÷2), charge status (low = charging) | 10, 48 |
| USB D−, D+ | 19, 20 |

The pins are defined in `esp32/main/board.h`.

The flash layout is in `esp32/partitions.csv`:

| Partition | Size | Use |
|---|---|---|
| `nvs`, `phy_init` | 28 KB | ESP-IDF's settings and radio calibration |
| `factory` | 4 MB | The app |
| `storage` | 8 MB | FAT, mounted at `/coyote` |

---

## How the targets share code

Everything above the hardware is shared. The pieces that differ sit behind two interfaces:

- **`platform/platform.h`**: time, sleeping, the keyboard, storage, rebooting into the bootloader,
  and which display to use. The PicoCalc's side is in `platform/pico/`; the ESP32's is in
  `esp32/main/esp32_platform.c`, `esp32_storage.c` and `keyboard_zq4400.c`.
- **`gfx/display.h`**: a display driver (`display_driver_t`) gives its size, its capabilities and a
  handful of drawing calls. Text, fonts and clipping in `gfx/gfx.c` work on any driver. Drivers are
  in `drivers/display/`:
  - `ili9488_picocalc.c` for the PicoCalc's 320×320 LCD;
  - `ssd1680.c` for the 296×128 e-paper.

  A buffered display, such as the e-paper, draws into memory and is updated by `gfx_flush()`,
  which runs whenever the firmware waits for a key.

Panels on a 4-wire SPI bus talk through `drivers/display/display_bus.h`, which the platform
implements (`esp32/main/display_bus_esp32.c` on the ESP32).

### Building for different hardware

- **A different display:** write a driver in `drivers/display/`, declare it in `displays.h`, add it
  to `esp32/main/CMakeLists.txt`, and return it from `plat_display()` in `esp32_platform.c`. The
  UI is still laid out for 320×320, so screens smaller than that clip; layouts for small screens
  are planned.
- **A different board:** change the pins in `esp32/main/board.h`. A different keyboard needs its
  own scanner in place of `keyboard_zq4400.c`. The key layout is the `LAYOUT` table in that file.
- **A different flash or PSRAM size:** change `sdkconfig.defaults` and `partitions.csv`, then
  delete `esp32/sdkconfig` and rebuild.

### Checking that the PicoCalc still builds

Changes to shared code should keep all of these building:

```sh
# PicoCalc, full firmware
cmake -S . -B build -DPICO_BOARD=pico2_w -DPICO_SDK_PATH=/path/to/pico-sdk -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2

# PicoCalc, no AI
cmake -S . -B build-noai -DPICO_BOARD=pico -DCOYOTE_NO_AI=ON -DPICO_SDK_PATH=/path/to/pico-sdk -DCMAKE_BUILD_TYPE=Release
cmake --build build-noai -j2

# host tests
cmake -S tests -B build-tests && cmake --build build-tests && ctest --test-dir build-tests --output-on-failure

# ESP32-S3
(cd esp32 && idf.py build)
```

---

## Troubleshooting

| Problem | Fix |
|---|---|
| `idf.py: command not found` | Run `. ~/esp/esp-idf-v5.5.6/export.sh` in this terminal. |
| `Permission denied: '/dev/ttyACM0'` | Add yourself to the `dialout` group and log in again. |
| `Errno 71`, `Failed to connect`, or the port disappears while flashing | Other firmware owns the USB port: force download mode with BOOT (see [above](#when-the-board-wont-go-into-download-mode)). |
| A setting in `sdkconfig.defaults` has no effect | Delete `esp32/sdkconfig` and rebuild. |
| The board keeps resetting | Watch `idf.py monitor` for the panic message and backtrace. |
| The screen stays blank | Check the display wiring against [the board table](#the-board). The e-paper's first refresh takes about 18 s. |
| `FAT mounted` never appears | The storage partition failed to mount and format: run `idf.py erase-flash` and flash again. |
