# Coyote OS on the ZQ-4400 (ESP32-S3)

Coyote OS also builds for an ESP32-S3 board with a ZQ-4400 organiser keyboard. This is a smaller
port: the calculator and the text editor, without Wi-Fi or chat. How to build and
flash it is in [BUILD.md](../BUILD.md); this page covers the keyboard. The PicoCalc is the main
target, and the features and keys in the [main README](../README.md) apply here too.

## Keys

The Sharp organiser keyboard has no number row, so digits and symbols are on two layers:

| Key | Gives |
| --- | --- |
| 2nd + Q…P | `1`…`0` |
| 2nd + A…L | `+ - * / ^ ( ) = %` |
| SMBL + Q…P | `! @ # $ % ^ & * ( )` |
| SMBL + A…L | `` ` ~ \| \ [ ] { } _ `` |
| SMBL + Z…N | `' " < > ? ;` |
| ⇧ + `,` / `.` | `;` / `:` |
| CALENDAR, SCHEDULE, ANN, TO DO, TEL, MEMO | F1–F6 |
| CALC/CONV | F10 (global settings) |
| HOME | Home (mode menu) |
| ON | Esc |
| EXPENSE / 2nd + SPACE | Tab |
| WORLD | Ctrl (held; the text editor's Ctrl keys and Ctrl+S, the screenshot, use it) |
| ◁ ▷ MARK▲ SECRET▼, SEARCH ▲▼ | Arrows |
| BS / 2nd + BS, DEL | Backspace / Delete |
| ↵, ENTER | Enter |

CAPS latches capitals; Shift inverts it. OFF does nothing yet. The table is `LAYOUT` in
`esp32/main/keyboard_zq4400.c`.
