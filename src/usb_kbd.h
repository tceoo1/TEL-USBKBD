/*
 * usb_kbd.h - USBD (PA11/PA12) による HID キーボード
 */
#ifndef USB_KBD_H
#define USB_KBD_H

#include <stdbool.h>
#include <stdint.h>

void    usb_kbd_init(void);
bool    usb_kbd_configured(void);
/* ホストがバスを止めている (PC のスリープなど)。このあいだに送ろうとしたキーは捨てる */
bool    usb_kbd_suspended(void);
/* 8 バイトのレポートを送る。前の送信が終わっていなければ false。 */
bool    usb_kbd_send(const uint8_t report[8]);

#endif /* USB_KBD_H */
