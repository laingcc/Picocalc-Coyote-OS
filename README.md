# Coyote OS for PicoCalc

Firmware for the [PicoCalc](https://www.clockworkpi.com/picocalc) kit, targeting the Raspberry
Pi Pico 2 W (RP2350). It is a graphing calculator with variables, a text editor, Lua scripting,
and a keyboard-driven AI chat that streams replies from an [Ollama](https://ollama.com) host on
your network or from a cloud provider.

There is also a smaller port to an ESP32-S3 board; see [esp32/README.md](esp32/README.md).

![calculator mode](/assets/scr_000.bmp)

![graphing mode](/assets/scr_001.bmp)

## Features

- **Calculator** – four tabs (F1–F4) with a ten-entry history each, evaluated with
  [tinyexpr](https://github.com/codeplea/tinyexpr), and variables.
- **Graphing** – tab 4 plots `f(x)`; F6 opens the graph menu to keep up to four extra functions
  on screen or clear them.
- **Text editor** – nano-style editing with selection, cut, copy, paste and search. Files live in
  `/coyote` on the SD card.
- **Lua scripts** – write them in the editor and run them on the device, with access to the SD
  card and sound.
- **AI chat** – type a message, Enter sends it, the reply streams in as it is generated. The
  transcript keeps up to 32 turns (64 messages, 64 KB of text), and each request is limited to 64 KB.
- **Bluetooth keyboard** – forwards the PicoCalc keyboard to a BLE HID host with no host-side
  driver or app. Pairing uses Just Works, so anyone in radio range can pair while this mode is
  advertising.
- **Wi-Fi** – joins a WPA2 (or open) network in the background and retries after a drop. Pick the
  network from a scan or type it.
- **Clock** – set over the network (SNTP) when Wi-Fi comes online and every hour, shown as `HH:MM`
  in the chat status bar. It is UTC until you set **UTC offset min** in the chat's **Connection
  settings** (minutes ahead of UTC, `-720` to `840`; `-300` for UTC-5). It is saved to
  `/coyote/clock.txt`, and until the next sync a restored time is shown as `HH:MM?`.
- **SD card** – settings are kept in `/coyote/ai.ini` and read at boot. A card that fails to
  mount is left alone, never formatted. **USB disk** hands the card to a computer (see below).

## Keys

| Key | Calculator | Text editor | Chat |
| --- | --- | --- | --- |
| Home (Shift+Tab) | Mode menu: Text / Calculator / Chat / Connection settings / USB disk | same | same |
| F1–F4 | Switch tab | F1: open file | – |
| F5 | – | Save as | Chat menu |
| F6 | Graph menu (tab 4) | New file | – |
| F10 | Global settings | same | same |
| Enter | Evaluate / plot | New line | Send |
| Esc | – | Stop selecting | Cancel the reply, or clear the composer |
| Up / Down | – | Move | Scroll the transcript |

**F10** opens the global settings from any mode: Wi-Fi, beeps, the Bluetooth keyboard's name,
**Run script**, **Lua console**, and reboot to bootloader. **F5** in chat opens the chat menu: model, provider, the
chat's connection settings, conversations and a new chat.

In every menu, Up/Down move, Enter selects, and Esc or Backspace goes back. In a text prompt,
Enter confirms and Esc cancels.

### Calculator variables

`a=17` stores 17 in `a`, and later lines can use it (`a*2+1`, `b=a/2`). `ans` is the result of
the last successful line. Variables are shared by all the tabs, including the graph's `f(x)`, and
last until reboot. Names are letters, digits and `_` (up to 12, not starting with a digit) and
cannot be one the calculator already knows, such as `pi`, `e` or `sin`. There is room for 16.

### Text editor

After nano: arrows move, Del deletes forward. **Ctrl+T** starts or stops selecting (move to
extend; Esc also stops), **Ctrl+K** cuts the selection or the current line, **Ctrl+C** copies,
**Ctrl+U** pastes, **Ctrl+W** searches (again for the next match), **Ctrl+A** / **Ctrl+E** go to the
start / end of the line, **Ctrl+Y** / **Ctrl+V** page up / down, **Ctrl+R** runs the text as a Lua
script, and **Ctrl+G** lists the keys. F5 starts with the name of the file you opened, so
change it to save a copy.

### Lua scripts

Run the text on screen with **Ctrl+R**, saved or not. To keep a script, save it with a `.lua`
name (F5, `hello.lua`) and run it later from **F10 > Run script**. A script owns the screen while
it runs; **Esc** stops it, and any key closes the output.

```lua
for i = 1, 3 do print("tick", i) sound.beep() sleep(300) end
fs.write("log.txt", "ran at " .. millis() .. "\n")
print(fs.read("log.txt"))
```

**Lua console.** **F10 > Lua console** is a REPL on the device. Type a line and its result appears at
once (`1+2`, `fs.list()`, `x = 5` then `x * 2`). Whatever a line defines, the next can use, until you
leave. A line that isn't finished yet (`for i = 1, 3 do`) asks for more with a `>>` prompt. Up and
Down recall earlier lines; Esc clears the line, or leaves the console when the line is empty, and
stops a line that is still running.

Besides standard Lua (string, table, math, utf8, coroutine) a script has `print`, `ask(prompt)` (a line typed
at the bottom of the screen; `nil` if you press Esc), `load(text)` (compiles a string of Lua, so a script can run its
own eval loop),
`sleep(ms)`, `millis()`, `sound.beep()`, `sound.error()`, `dofile(name)` and
`fs.list/read/write/append/delete/exists`. Files are relative to `/coyote` and cannot leave it.
`ai.ini` (the Wi-Fi password and API keys), `bluetooth.ini` and the `.bak` and `.tmp` files are
not visible to scripts at all. There is no `io`, `os` or `require`, and `load` takes text only, never a compiled chunk. To keep functions
between runs, put them in `/coyote/init.lua`, which runs before every script, or in a file you
load with `dofile("lib.lua")`.

## Chat setup

1. Press F10, choose **Wi-Fi settings**, then **SSID** to scan for a network or type it, and
   enter the password (empty for an open network). Choose **Apply & connect**.
2. Press Home and choose **Chat**, then F5 and **Connection settings**. For an Ollama host, set
   **Host** to its address and check **Port** (default `11434`). Set **Model** to one it has
   pulled. Ollama listens on `127.0.0.1` by default; start it with `OLLAMA_HOST=0.0.0.0` so the
   PicoCalc can reach it.
3. Choose **Apply & connect**. The settings are written to `/coyote/ai.ini`, and the status bar
   shows `joining`, then `online`.
4. Type a message and press Enter.

The Wi-Fi password is shown while you type it and as `********` afterwards. Without an SD card the
settings still apply, but only until power-off.

### Cloud providers

For a cloud provider (deepseek or mistral), press F5 in chat, choose
**Provider**, pick one and choose a model. Then set **API key** under **Connection settings** and
**Apply & connect**. The host and port are fixed to the provider's.

- The connection is TLS to the provider only, and its certificate chain and host name are always
  verified against the root certificates built into the firmware. There is no setting to relax
  this and no plain-HTTP fallback.
- Certificates can only be checked against the real date, so a request waits (`clock not synced`)
  until the network clock has answered since power-on. That needs UDP port 123 to `pool.ntp.org`.
- If a provider moves to a certificate authority that isn't built in, requests fail until the
  roots are updated and the firmware rebuilt.
- The TLS handshake does its arithmetic while the network is polled, so the keyboard can be
  unresponsive for a moment while a request connects.

### Device tools

With **Device tools** on (F5 in chat, the last row; on at every boot), the model can act on the
PicoCalc. It is told to write a Lua script in a ```` ```lua ```` block; the device runs it and sends back what
it printed, and the model carries on. It works with every provider because it is plain text in the
conversation, not a provider feature. Ask it, for instance, to keep a to-do list in a file, count
the files on the card, or write itself a script and save it with `fs.write("tidy.lua", ...)`; run
that later from **F10 > Run script**.

A script can ask you a question with `ask("Name?")`: a box opens over the chat, you type an answer and
press Enter (or Esc for none), and the script gets it back. The time you take doesn't count against the
10 seconds. Treat the question like any message from the model: it comes from the model, not from the
device, so don't type a password or key into it.

The scripts get the same sandbox as the ones you write (see Lua scripts): files under `/coyote`
only, never `ai.ini`. The model can overwrite or delete your files there, so turn the tools off if
you don't want that. A script is stopped after 10 seconds, or by Esc, and the model gets up to
six script runs for each message you send. The tool instructions use about 400 bytes of each
request.

### API keys

There is one credential setting, **API key**. It holds whatever the chosen provider expects, is
masked while you type it, and is stored in plain text in `/coyote/ai.ini` as `bearer_token=…`
(you can put it there from a computer instead). A key is remembered per provider, so switching
providers does not mean typing a key again. It is sent as an `Authorization: Bearer` header: for
a cloud provider that is inside TLS, but for `ollama`, a host on your LAN speaking
plain HTTP, it travels in clear.

## Building the firmware

You need CMake, the `arm-none-eabi` GCC toolchain, and a checkout of the
[Pico SDK](https://github.com/raspberrypi/pico-sdk) with its submodules. The SDK is not vendored
here; point the build at it with `PICO_SDK_PATH`. CI builds against SDK 2.2.0. The ESP32 build is
described in [BUILD.md](BUILD.md).

```sh
git clone --recursive https://github.com/laingcc/Picocalc-Coyote-OS.git
cd Picocalc-Coyote-OS

cmake -S . -B build -DPICO_BOARD=pico2_w -DPICO_SDK_PATH=/path/to/pico-sdk -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2
```

The result is `build/coyote.uf2`. `tinyexpr`, `pico-vfs` and `lua` (pinned to v5.4.7) are git
submodules; in an existing clone run `git submodule update --init --recursive` first.
`-DPICO_BOARD=pico2_w` matters: a board without the CYW43 radio still builds, but CMake warns and
the firmware is compiled without Wi-Fi.

**A build without the AI.** `-DCOYOTE_NO_AI=ON` builds just the calculator, the editor, scripts
and the USB disk mode: no Wi-Fi, providers, chat or network clock. It is the only build that fits
an RP2040, because the full firmware's static RAM overflows a Pico W's 264 KB.

### Host tests

The tests in `tests/` are plain C11 built with the host compiler (`-Wall -Wextra -Werror`) and
need neither the Pico SDK nor the submodules apart from `lua/`:

```sh
cmake -S tests -B build-tests
cmake --build build-tests
ctest --test-dir build-tests --output-on-failure
```

## Flashing

1. Hold BOOTSEL on the Pico 2 W and plug it into the computer over its own USB port, then
   release the button. It mounts as a drive named `RP2350`.
2. Copy the firmware onto it: `cp build/coyote.uf2 /media/$USER/RP2350/`. The board reboots
   into Coyote OS.

Once Coyote OS is running, **F10 > Reboot to bootloader** gets back to the bootloader without
the button. Debug output goes to UART0 at 115200 baud, which the PicoCalc exposes on its USB
Type-C port.

## SD card over USB

Home, **USB disk** hands the card to a computer, which mounts it as a FAT drive named *PicoCalc
SD card*, without taking it out of the case.

1. Plug the **Pico's own USB port** into the computer. The PicoCalc's USB Type-C is the charging
   port and the serial console, so it cannot carry the disk.
2. On the PicoCalc, press Home and choose **USB disk**.
3. On the computer, drop files on the card, edit `/coyote/ai.ini`, or copy things off.
4. **Eject the drive on the computer**, then press Esc on the PicoCalc.

While the mode is up the card belongs to the computer and nothing else can use it, so a reply
that is still streaming must finish or be cancelled first. Coming back, the card is brought up
again and the settings are re-read, so an edited `ai.ini` takes effect without a reboot.

**Power.** The Pico's USB port is wired into the PicoCalc's power path: plugging it into a
computer feeds the cells past the mainboard's charging circuit. This is a known PicoCalc quirk
and happens whether or not the USB disk mode is running. If that matters to you, power the Pico
through a cable with the 5 V wire cut, or take the cells out.

## Known limitations

- Wi-Fi is WPA2-AES or open only; WPA3 and WPA/TKIP networks are not supported.
- `.local` host names are resolved with one-shot mDNS queries, which is best-effort. An IP
  address is the reliable value for Host.
- Requests to an Ollama host are plain HTTP, and the API key goes with
  them. Use them only on a LAN you trust.
- The Wi-Fi password and every API key are stored unencrypted in `/coyote/ai.ini` on the SD card.
  Scripts cannot read that file, but anyone who takes the card can.
- Bluetooth pairing is Just Works: anyone in range can pair while the keyboard mode is
  advertising. The keyboard's name is limited to 18 characters.
- The text editor holds about 1,000 characters, has no undo, and cuts a larger file off when opening it.
- Calculator variables are lost on reboot, and there are no user-defined functions yet.
- Device tools need a model that follows the instruction to answer with a `lua` block; small
  models often don't. A request is limited to 64 KB (the tool
  instructions take about 400 bytes of that), and the oldest turns are dropped to fit.
- A script gets 64 KB of memory and files up to 16 KB. Esc stops a script between operations, but
  cannot interrupt a single long-running built-in call, such as a pathological string pattern.
- The USB disk mode is an all-or-nothing stop: while it runs, nothing else can use the card.
- The NTP server is fixed (`pool.ntp.org`). With no battery-backed clock, a time restored after a
  reboot is stale until Wi-Fi comes back.

## License

See [LICENSE](LICENSE).
