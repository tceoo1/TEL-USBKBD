/*
 * usb_desc.c - USB ディスクリプタ (HID キーボード 1 インタフェース)
 */
#include <stddef.h>
#include "usb_desc.h"

#define LO(x) ((uint8_t)((x) & 0xFF))
#define HI(x) ((uint8_t)((x) >> 8))

const uint8_t usb_dev_desc[] = {
    0x12,                       /* bLength */
    0x01,                       /* bDescriptorType: Device */
    0x00, 0x02,                 /* bcdUSB 2.00 */
    0x00, 0x00, 0x00,           /* class はインタフェースで指定 */
    USB_EP0_SIZE,               /* bMaxPacketSize0 */
    LO(USB_VID), HI(USB_VID),
    LO(USB_PID), HI(USB_PID),
    LO(USB_BCD_DEVICE), HI(USB_BCD_DEVICE),
    0x01,                       /* iManufacturer */
    0x02,                       /* iProduct */
    0x03,                       /* iSerialNumber */
    0x01,                       /* bNumConfigurations */
};

const uint8_t usb_report_desc[] = {
    0x05, 0x01,                 /* Usage Page (Generic Desktop) */
    0x09, 0x06,                 /* Usage (Keyboard) */
    0xA1, 0x01,                 /* Collection (Application) */
    0x05, 0x07,                 /*   Usage Page (Key Codes) */
    0x19, 0xE0,                 /*   Usage Minimum (224) */
    0x29, 0xE7,                 /*   Usage Maximum (231) */
    0x15, 0x00,                 /*   Logical Minimum (0) */
    0x25, 0x01,                 /*   Logical Maximum (1) */
    0x75, 0x01,                 /*   Report Size (1) */
    0x95, 0x08,                 /*   Report Count (8) */
    0x81, 0x02,                 /*   Input (Data,Var,Abs) ... modifier */
    0x95, 0x01,                 /*   Report Count (1) */
    0x75, 0x08,                 /*   Report Size (8) */
    0x81, 0x01,                 /*   Input (Const) ... reserved */
    0x95, 0x05,                 /*   Report Count (5) */
    0x75, 0x01,                 /*   Report Size (1) */
    0x05, 0x08,                 /*   Usage Page (LEDs) */
    0x19, 0x01,                 /*   Usage Minimum (1) */
    0x29, 0x05,                 /*   Usage Maximum (5) */
    0x91, 0x02,                 /*   Output (Data,Var,Abs) ... LED */
    0x95, 0x01,                 /*   Report Count (1) */
    0x75, 0x03,                 /*   Report Size (3) */
    0x91, 0x01,                 /*   Output (Const) */
    0x95, 0x06,                 /*   Report Count (6) */
    0x75, 0x08,                 /*   Report Size (8) */
    0x15, 0x00,                 /*   Logical Minimum (0) */
    0x26, 0xFF, 0x00,           /*   Logical Maximum (255) */
    0x05, 0x07,                 /*   Usage Page (Key Codes) */
    0x19, 0x00,                 /*   Usage Minimum (0) */
    0x29, 0xFF,                 /*   Usage Maximum (255) */
    0x81, 0x00,                 /*   Input (Data,Array,Abs) ... keys */
    0xC0,                       /* End Collection */
};
const uint16_t usb_report_desc_len = sizeof(usb_report_desc);

#define CFG_TOTAL_LEN (9 + 9 + 9 + 7)

const uint8_t usb_cfg_desc[] = {
    /* Configuration */
    0x09, 0x02,
    LO(CFG_TOTAL_LEN), HI(CFG_TOTAL_LEN),
    0x01,                       /* bNumInterfaces */
    0x01,                       /* bConfigurationValue */
    0x00,                       /* iConfiguration */
    0x80,                       /* bmAttributes: Bus powered */
    0xFA,                       /* bMaxPower: 500mA (電話機への給電を VBUS から昇圧する) */

    /* Interface 0: HID Keyboard (Boot) */
    0x09, 0x04,
    0x00,                       /* bInterfaceNumber */
    0x00,                       /* bAlternateSetting */
    0x01,                       /* bNumEndpoints */
    0x03, 0x01, 0x01,           /* HID / Boot / Keyboard */
    0x00,                       /* iInterface */

    /* HID (offset 18 = USB_HID_DESC_OFFSET) */
    0x09, 0x21,
    0x11, 0x01,                 /* bcdHID 1.11 */
    0x00,                       /* bCountryCode */
    0x01,                       /* bNumDescriptors */
    0x22,                       /* bDescriptorType: Report */
    LO(sizeof(usb_report_desc)), HI(sizeof(usb_report_desc)),

    /* Endpoint 1 IN, Interrupt */
    0x07, 0x05,
    0x80 | USB_KBD_EP,
    0x03,
    LO(USB_KBD_REPORT_LEN), HI(USB_KBD_REPORT_LEN),
    0x0A,                       /* bInterval: 10ms */
};
const uint16_t usb_cfg_desc_len = sizeof(usb_cfg_desc);

static const uint8_t str_lang[] = { 0x04, 0x03, 0x09, 0x04 };   /* en-US */

static const uint8_t str_manu[] = {
    2 + 2 * 7, 0x03,
    't', 0, 'e', 0, 'l', 0, '-', 0, 'u', 0, 's', 0, 'b', 0,
};

static const uint8_t str_prod[] = {
    2 + 2 * 16, 0x03,
    'T', 0, 'e', 0, 'l', 0, 'e', 0, 'p', 0, 'h', 0, 'o', 0, 'n', 0, 'e', 0,
    ' ', 0, 'K', 0, 'e', 0, 'y', 0, 'p', 0, 'a', 0, 'd', 0,
};

static const uint8_t str_serial[] = {
    2 + 2 * 4, 0x03,
    '0', 0, '0', 0, '0', 0, '1', 0,
};

const uint8_t *usb_string_desc(uint8_t index)
{
    switch (index) {
    case 0: return str_lang;
    case 1: return str_manu;
    case 2: return str_prod;
    case 3: return str_serial;
    default: return NULL;
    }
}
