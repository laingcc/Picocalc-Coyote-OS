#ifndef COYOTE_ESP32_BOARD_H
#define COYOTE_ESP32_BOARD_H

/*
 * The ZQ-4400 keyboard board (ESP32-S3-WROOM-1U-N16R8).  Pins from
 * keyboard-pcb/scripts/electronics.py; verified on board 1 (2026-11-30).
 */

/* 57-key diode matrix: rows driven low one at a time, columns read with
 * pull-ups (a pressed key pulls its column low through its diode). */
#define ZQ_COLS 11
#define ZQ_ROWS 6
#define ZQ_COL_GPIOS {2, 1, 12, 17, 16, 18, 15, 4, 7, 6, 5}
#define ZQ_ROW_GPIOS {8, 11, 21, 9, 14, 13}

/* Display pads J4: one SPI bus shared by the e-paper and the LCD. */
#define ZQ_DISP_SCK   42
#define ZQ_DISP_MOSI  41
#define ZQ_EPD_CS     40
#define ZQ_DISP_DC    39
#define ZQ_DISP_RST   38
#define ZQ_EPD_BUSY   47
#define ZQ_LCD_CS     44
#define ZQ_LCD_BL     43

#define ZQ_VBAT_ADC_GPIO 10     /* battery / 2 */
#define ZQ_CHG_STAT_GPIO 48     /* low while charging */

#endif
