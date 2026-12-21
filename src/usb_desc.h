/*
 * usb_desc.h - USB ディスクリプタ (HID キーボード 1 インタフェース)
 */
#ifndef USB_DESC_H
#define USB_DESC_H

#include <stdint.h>

#define USB_VID             0x1209
#define USB_PID             0x0001
#define USB_BCD_DEVICE      0x0100

#define USB_EP0_SIZE        64
#define USB_KBD_EP          1
#define USB_KBD_REPORT_LEN  8

/* 構成ディスクリプタ内の HID ディスクリプタの位置 */
#define USB_HID_DESC_OFFSET 18
#define USB_HID_DESC_LEN    9

extern const uint8_t usb_dev_desc[];
extern const uint8_t usb_cfg_desc[];
extern const uint8_t usb_report_desc[];
extern const uint16_t usb_cfg_desc_len;
extern const uint16_t usb_report_desc_len;

/* index 0..3 (0 は言語 ID)。範囲外は NULL。 */
const uint8_t *usb_string_desc(uint8_t index);

#endif /* USB_DESC_H */
