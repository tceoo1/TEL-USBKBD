/*
 * usb_kbd.c - USBD (PA11/PA12) による HID キーボード
 *
 * CH32V203K8T6 の PA11/PA12 で使えるのは USBD (STM32F1 互換の USB 周辺回路)。
 * USBFS は使えない。
 * WCH EVT (USB/USBD/CompositeKM) の USBLIB を参考に、キーボード 1 インタフェース
 * 分だけを直接書いたもの。
 *
 * パケットメモリ (PMA): USB 側のアドレス a は CPU からは PMA_BASE + a*2 に見え、
 * 32bit ごとに下位 16bit だけが有効。
 *
 *   0x00  バッファ記述子テーブル (EP0, EP1)
 *   0x40  EP0 OUT (64 バイト)
 *   0x80  EP0 IN  (64 バイト)
 *   0xC0  EP1 IN  (8 バイト)
 */
#include <stddef.h>
#include <string.h>
#include "debug.h"
#include "ch32v20x_usb.h"
#include "usb_desc.h"
#include "usb_kbd.h"

/* ---- USBD レジスタ ---- */
#define USBD_BASE       0x40005C00u
#define PMA_BASE        0x40006000u
#define USBD_REG(off)   (*(volatile uint32_t *)(USBD_BASE + (off)))
#define USBD_EPR(n)     USBD_REG(4 * (n))
#define USBD_CNTR       USBD_REG(0x40)
#define USBD_ISTR       USBD_REG(0x44)
#define USBD_DADDR      USBD_REG(0x4C)
#define USBD_BTABLE     USBD_REG(0x50)
#define PMA(a)          (*(volatile uint32_t *)(PMA_BASE + (a) * 2))

#define CNTR_CTRM       0x8000
#define CNTR_WKUPM      0x1000
#define CNTR_SUSPM      0x0800
#define CNTR_RESETM     0x0400
#define CNTR_FSUSP      0x0008
#define CNTR_PDWN       0x0002
#define CNTR_FRES       0x0001

#define ISTR_CTR        0x8000
#define ISTR_DOVR       0x4000
#define ISTR_ERR        0x2000
#define ISTR_WKUP       0x1000
#define ISTR_SUSP       0x0800
#define ISTR_RESET      0x0400
#define ISTR_SOF        0x0200
#define ISTR_ESOF       0x0100
#define ISTR_EP_ID      0x000F

#define DADDR_EF        0x80

/* エンドポイントレジスタ。CTR は 0 を書くとクリア、DTOG と STAT は 1 を書くと反転 */
#define EP_CTR_RX       0x8000
#define EP_DTOG_RX      0x4000
#define EP_STAT_RX      0x3000
#define EP_SETUP        0x0800
#define EP_TYPE         0x0600
#define EP_KIND         0x0100
#define EP_CTR_TX       0x0080
#define EP_DTOG_TX      0x0040
#define EP_STAT_TX      0x0030
#define EP_EA           0x000F
#define EP_KEEP         (EP_CTR_RX | EP_SETUP | EP_TYPE | EP_KIND | EP_CTR_TX | EP_EA)

#define EP_CONTROL      0x0200
#define EP_INTERRUPT    0x0600
#define EP_TX_STALL     0x0010
#define EP_TX_NAK       0x0020
#define EP_TX_VALID     0x0030
#define EP_RX_STALL     0x1000
#define EP_RX_VALID     0x3000

/* バッファ記述子テーブル (BTABLE = 0) */
#define BT_ADDR_TX(ep)  PMA((ep) * 8 + 0)
#define BT_COUNT_TX(ep) PMA((ep) * 8 + 2)
#define BT_ADDR_RX(ep)  PMA((ep) * 8 + 4)
#define BT_COUNT_RX(ep) PMA((ep) * 8 + 6)

#define EP0_RX_ADDR     0x40
#define EP0_TX_ADDR     0x80
#define EP1_TX_ADDR     0xC0
#define EP0_RX_COUNT    0x8400      /* 32 バイト単位 x 2 = 64 バイト */

#define REQ_TYPE(t)     ((t) & USB_REQ_TYP_MASK)
#define REQ_RECIP(t)    ((t) & USB_REQ_RECIP_MASK)
#define SETUP           ((PUSB_SETUP_REQ)ep0_buf)

static __attribute__((aligned(4))) uint8_t ep0_buf[USB_EP0_SIZE];

/* 処理中のコントロール転送 */
static uint8_t        setup_type;
static uint8_t        setup_req;
static uint16_t       setup_value;
static uint16_t       setup_len;   /* データステージの残りバイト数 */
static const uint8_t *desc_ptr;
static bool           need_zlp;    /* 最後に長さ 0 のパケットで終端するか */

static volatile uint8_t dev_config;
static uint8_t          dev_addr;
static volatile bool    ep1_busy;
static volatile bool    suspended;   /* ホストがバスを止めている (PC のスリープなど) */
static uint8_t          hid_idle;
static uint8_t          hid_protocol = 1;    /* 1 = Report protocol */

void USB_LP_CAN1_RX0_IRQHandler(void) __attribute__((interrupt));

/* ---- エンドポイントレジスタの操作 ---- */

/* STAT_RX / STAT_TX を val にする。CH32 では書き込みが反映されないことがあるので、
 * 値が変わらなければ書き直す (EVT の USBLIB と同じ)。ハードウェアが先に進めた
 * 場合は書き直さない。 */
static void ep_set_stat(uint8_t ep, uint16_t mask, uint16_t val)
{
    uint16_t v = (uint16_t)USBD_EPR(ep);

    for (int retry = 0; retry < 8 && (v & mask) != val; retry++) {
        uint16_t before = v & mask;
        USBD_EPR(ep) = (v & EP_KEEP) | EP_CTR_RX | EP_CTR_TX | ((v ^ val) & mask);
        v = (uint16_t)USBD_EPR(ep);
        if ((v & mask) != before)
            break;
    }
}

static void ep_clear_ctr_rx(uint8_t ep)
{
    USBD_EPR(ep) = (USBD_EPR(ep) & EP_KEEP & ~EP_CTR_RX) | EP_CTR_TX;
}

static void ep_clear_ctr_tx(uint8_t ep)
{
    USBD_EPR(ep) = (USBD_EPR(ep) & EP_KEEP & ~EP_CTR_TX) | EP_CTR_RX;
}

/* DATA0 から送る */
static void ep_clear_dtog_tx(uint8_t ep)
{
    uint16_t v = (uint16_t)USBD_EPR(ep);

    if (v & EP_DTOG_TX)
        USBD_EPR(ep) = (v & EP_KEEP) | EP_CTR_RX | EP_CTR_TX | EP_DTOG_TX;
}

static void ep_clear_dtog_rx(uint8_t ep)
{
    uint16_t v = (uint16_t)USBD_EPR(ep);

    if (v & EP_DTOG_RX)
        USBD_EPR(ep) = (v & EP_KEEP) | EP_CTR_RX | EP_CTR_TX | EP_DTOG_RX;
}

static void pma_write(uint16_t addr, const uint8_t *src, uint16_t len)
{
    for (uint16_t i = 0; i < len; i += 2)
        PMA(addr + i) = src[i] | (i + 1 < len ? (uint32_t)src[i + 1] << 8 : 0);
}

static void pma_read(uint16_t addr, uint8_t *dst, uint16_t len)
{
    for (uint16_t i = 0; i < len; i += 2) {
        uint32_t v = PMA(addr + i);
        dst[i] = (uint8_t)v;
        if (i + 1 < len)
            dst[i + 1] = (uint8_t)(v >> 8);
    }
}

/* EP0 IN に ep0_buf の len バイトを載せる。ステータス (OUT) も受けられるようにする */
static void ep0_send(uint16_t len)
{
    pma_write(EP0_TX_ADDR, ep0_buf, len);
    BT_COUNT_TX(0) = len;
    ep_set_stat(0, EP_STAT_TX | EP_STAT_RX, EP_TX_VALID | EP_RX_VALID);
}

/* EP1 を NAK・DATA0 に戻す */
static void ep1_reset(void)
{
    ep_set_stat(1, EP_STAT_TX, EP_TX_NAK);
    ep_clear_dtog_tx(1);
    ep1_busy = false;
}

/* USB バスリセット: エンドポイントを設定し直す */
static void bus_reset(void)
{
    USBD_BTABLE = 0;

    BT_ADDR_TX(0)  = EP0_TX_ADDR;
    BT_COUNT_TX(0) = 0;
    BT_ADDR_RX(0)  = EP0_RX_ADDR;
    BT_COUNT_RX(0) = EP0_RX_COUNT;
    USBD_EPR(0) = EP_CONTROL | 0;
    ep_set_stat(0, EP_STAT_TX | EP_STAT_RX, EP_TX_NAK | EP_RX_VALID);
    ep_clear_dtog_tx(0);
    ep_clear_dtog_rx(0);

    BT_ADDR_TX(1)  = EP1_TX_ADDR;
    BT_COUNT_TX(1) = 0;
    USBD_EPR(1) = EP_INTERRUPT | USB_KBD_EP;
    ep1_reset();

    dev_config = 0;
    dev_addr   = 0;
    suspended  = false;
    USBD_CNTR &= (uint16_t)~CNTR_FSUSP;
    USBD_DADDR = DADDR_EF | 0;
}

void usb_kbd_init(void)
{
    GPIO_InitTypeDef gpio = { 0 };

    /* SYSCLK 144MHz / 3 = 48MHz */
    RCC_USBCLKConfig(RCC_USBCLKSource_PLLCLK_Div3);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USB, ENABLE);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);

    /* いったん切断状態にする (プルアップ無し、D+/D- を L)。
     * 書き込み直後のリセットでも、ホストに接続し直しとして見せるため。 */
    EXTEN->EXTEN_CTR &= ~EXTEN_USBD_PU_EN;
    gpio.GPIO_Pin   = GPIO_Pin_11 | GPIO_Pin_12;
    gpio.GPIO_Mode  = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio);
    GPIO_ResetBits(GPIOA, GPIO_Pin_11 | GPIO_Pin_12);
    USBD_CNTR = CNTR_FRES | CNTR_PDWN;
    Delay_Ms(20);

    USBD_CNTR = CNTR_FRES;          /* 電源を入れ、リセットは保持 */
    Delay_Us(10);
    USBD_CNTR = 0;
    USBD_ISTR = 0;
    USBD_CNTR = CNTR_CTRM | CNTR_RESETM | CNTR_SUSPM | CNTR_WKUPM;

    /* 接続: ピンを USB に返し、D+ をプルアップ */
    gpio.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &gpio);
    EXTEN->EXTEN_CTR |= EXTEN_USBD_PU_EN;

    NVIC_EnableIRQ(USB_LP_CAN1_RX0_IRQn);
}

bool usb_kbd_configured(void)
{
    return dev_config != 0;
}

bool usb_kbd_suspended(void)
{
    return suspended;
}

bool usb_kbd_send(const uint8_t report[8])
{
    if (!dev_config || ep1_busy)
        return false;

    /* EP1 のレジスタは割り込みでも書くので、その間は止める */
    NVIC_DisableIRQ(USB_LP_CAN1_RX0_IRQn);
    ep1_busy = true;
    pma_write(EP1_TX_ADDR, report, USB_KBD_REPORT_LEN);
    BT_COUNT_TX(1) = USB_KBD_REPORT_LEN;
    ep_set_stat(1, EP_STAT_TX, EP_TX_VALID);
    NVIC_EnableIRQ(USB_LP_CAN1_RX0_IRQn);
    return true;
}

/* EP0 IN: 残りのディスクリプタを ep0_buf に詰める */
static uint16_t ep0_load_desc(void)
{
    uint16_t len = setup_len > USB_EP0_SIZE ? USB_EP0_SIZE : setup_len;

    memcpy(ep0_buf, desc_ptr, len);
    desc_ptr  += len;
    setup_len -= len;
    return len;
}

/* GET_DESCRIPTOR。対応していなければ false。 */
static bool get_descriptor(uint16_t index)
{
    const uint8_t *d = NULL;
    uint16_t len = 0;

    switch ((uint8_t)(setup_value >> 8)) {
    case USB_DESCR_TYP_DEVICE:
        d = usb_dev_desc;
        len = usb_dev_desc[0];
        break;
    case USB_DESCR_TYP_CONFIG:
        d = usb_cfg_desc;
        len = usb_cfg_desc_len;
        break;
    case USB_DESCR_TYP_STRING:
        d = usb_string_desc((uint8_t)setup_value);
        if (d)
            len = d[0];
        break;
    case USB_DESCR_TYP_HID:
        if (index == 0) {
            d = &usb_cfg_desc[USB_HID_DESC_OFFSET];
            len = USB_HID_DESC_LEN;
        }
        break;
    case USB_DESCR_TYP_REPORT:
        if (index == 0) {
            d = usb_report_desc;
            len = usb_report_desc_len;
        }
        break;
    default:
        break;
    }

    if (d == NULL)
        return false;
    desc_ptr = d;
    need_zlp = false;
    if (setup_len > len) {
        /* 要求より短く、かつパケット長の倍数なら長さ 0 で終端する */
        setup_len = len;
        need_zlp = (len % USB_EP0_SIZE) == 0;
    }
    return true;
}

/* EP0 にデータを載せて返す場合は *in_len に長さを入れる。STALL なら false。 */
static bool handle_standard(uint16_t index, uint16_t *in_len)
{
    switch (setup_req) {
    case USB_GET_DESCRIPTOR:
        if (!get_descriptor(index))
            return false;
        *in_len = ep0_load_desc();
        return true;

    case USB_SET_ADDRESS:
        dev_addr = (uint8_t)setup_value;   /* ステータスステージ完了後に反映 */
        return true;

    case USB_GET_CONFIGURATION:
        ep0_buf[0] = dev_config;
        *in_len = 1;
        return true;

    case USB_SET_CONFIGURATION:
        if ((uint8_t)setup_value > 1)
            return false;
        dev_config = (uint8_t)setup_value;
        ep1_reset();    /* 構成し直したら EP1 は DATA0 から */
        return true;

    case USB_GET_INTERFACE:
        ep0_buf[0] = 0;
        *in_len = 1;
        return true;

    case USB_SET_INTERFACE:
        return true;

    case USB_GET_STATUS:
        ep0_buf[0] = 0;
        ep0_buf[1] = 0;
        if (REQ_RECIP(setup_type) == USB_REQ_RECIP_ENDP) {
            if ((uint8_t)index == (0x80 | USB_KBD_EP)) {
                if ((USBD_EPR(1) & EP_STAT_TX) == EP_TX_STALL)
                    ep0_buf[0] = 0x01;
            } else if ((uint8_t)index != 0x00 && (uint8_t)index != 0x80) {
                return false;
            }
        }
        *in_len = 2;
        return true;

    case USB_CLEAR_FEATURE:
    case USB_SET_FEATURE:
        if (REQ_RECIP(setup_type) == USB_REQ_RECIP_ENDP
            && (uint8_t)setup_value == USB_REQ_FEAT_ENDP_HALT
            && (uint8_t)index == (0x80 | USB_KBD_EP)) {
            if (setup_req == USB_SET_FEATURE)
                ep_set_stat(1, EP_STAT_TX, EP_TX_STALL);
            else
                ep1_reset();
            return true;
        }
        return false;   /* リモートウェイクアップ等は非対応 */

    default:
        return false;
    }
}

static bool handle_class(uint16_t index, uint16_t *in_len)
{
    if (index != 0)
        return false;

    switch (setup_req) {
    case HID_GET_REPORT:
        memset(ep0_buf, 0, USB_KBD_REPORT_LEN);
        *in_len = USB_KBD_REPORT_LEN;
        return true;
    case HID_SET_REPORT:
        return true;    /* データは OUT で受け取る */
    case HID_GET_IDLE:
        ep0_buf[0] = hid_idle;
        *in_len = 1;
        return true;
    case HID_SET_IDLE:
        hid_idle = (uint8_t)(setup_value >> 8);
        return true;
    case HID_GET_PROTOCOL:
        ep0_buf[0] = hid_protocol;
        *in_len = 1;
        return true;
    case HID_SET_PROTOCOL:
        hid_protocol = (uint8_t)setup_value;
        return true;
    default:
        return false;
    }
}

static void on_setup(void)
{
    uint16_t index;
    uint16_t in_len = 0;
    bool ok;

    pma_read(EP0_RX_ADDR, ep0_buf, 8);
    setup_type  = SETUP->bRequestType;
    setup_req   = SETUP->bRequest;
    setup_value = SETUP->wValue;
    index       = SETUP->wIndex;
    setup_len   = SETUP->wLength;

    if (REQ_TYPE(setup_type) == USB_REQ_TYP_STANDARD)
        ok = handle_standard(index, &in_len);
    else if (REQ_TYPE(setup_type) == USB_REQ_TYP_CLASS)
        ok = handle_class(index, &in_len);
    else
        ok = false;

    if (!ok) {
        /* 次の SETUP は STALL 中でも受け付けられる */
        ep_set_stat(0, EP_STAT_TX | EP_STAT_RX, EP_TX_STALL | EP_RX_STALL);
        return;
    }

    if (setup_type & USB_REQ_TYP_IN) {
        /* ディスクリプタ以外は 1 パケットで終わる */
        if (setup_req != USB_GET_DESCRIPTOR) {
            if (in_len > setup_len)
                in_len = setup_len;
            setup_len = 0;
        }
        ep0_send(in_len);
    } else if (setup_len == 0) {
        /* データステージ無し: 長さ 0 の IN でステータスを返す */
        ep0_send(0);
    } else {
        ep_set_stat(0, EP_STAT_TX | EP_STAT_RX, EP_TX_NAK | EP_RX_VALID);
    }
}

static void on_ep0_in(void)
{
    if (REQ_TYPE(setup_type) == USB_REQ_TYP_STANDARD) {
        if (setup_req == USB_GET_DESCRIPTOR && (setup_type & USB_REQ_TYP_IN)) {
            if (setup_len > 0 || need_zlp) {
                if (setup_len == 0)
                    need_zlp = false;
                ep0_send(ep0_load_desc());
                return;
            }
        } else if (setup_req == USB_SET_ADDRESS) {
            USBD_DADDR = DADDR_EF | dev_addr;
        }
    }
    /* IN データステージ完了 → OUT ステータス待ち / ステータス完了 → 次の SETUP 待ち。
     * 送信側はハードウェアが NAK にしている。 */
}

static void on_ep0_out(void)
{
    uint16_t len = (uint16_t)(BT_COUNT_RX(0) & 0x3FF);

    if (setup_type & USB_REQ_TYP_IN) {
        /* IN 転送のステータスステージ */
        ep_set_stat(0, EP_STAT_RX, EP_RX_VALID);
        return;
    }

    if (len > sizeof(ep0_buf))
        len = sizeof(ep0_buf);
    pma_read(EP0_RX_ADDR, ep0_buf, len);   /* SET_REPORT (LED の状態) は使わないので読み捨てる */

    setup_len = len >= setup_len ? 0 : setup_len - len;
    if (setup_len == 0)
        ep0_send(0);    /* ステータス (長さ 0 の IN) */
    else
        ep_set_stat(0, EP_STAT_RX, EP_RX_VALID);
}

void USB_LP_CAN1_RX0_IRQHandler(void)
{
    uint16_t istr;

    while ((istr = (uint16_t)USBD_ISTR) & ISTR_CTR) {
        uint8_t  ep = istr & ISTR_EP_ID;
        uint16_t v  = (uint16_t)USBD_EPR(ep);

        if (v & EP_CTR_TX) {
            ep_clear_ctr_tx(ep);
            if (ep == 0)
                on_ep0_in();
            else if (ep == USB_KBD_EP)
                ep1_busy = false;
        }
        if (v & EP_CTR_RX) {
            ep_clear_ctr_rx(ep);
            if (ep == 0) {
                if (v & EP_SETUP)
                    on_setup();
                else
                    on_ep0_out();
            }
        }
    }

    if (istr & ISTR_RESET) {
        USBD_ISTR = (uint16_t)~ISTR_RESET;
        bus_reset();
    }
    /* サスペンド: FSUSP を立てて、ホストの再開 (WKUP) を待つ。低電力モードには入らない。
     * 見たフラグだけ消す (読んだ後に立ったものを消さないように) */
    istr = (uint16_t)USBD_ISTR;
    if (istr & ISTR_WKUP) {
        USBD_CNTR &= (uint16_t)~CNTR_FSUSP;
        suspended = false;
    }
    if (istr & ISTR_SUSP) {
        USBD_CNTR |= CNTR_FSUSP;
        suspended = true;
    }
    USBD_ISTR = (uint16_t)~(istr & (ISTR_DOVR | ISTR_ERR | ISTR_WKUP | ISTR_SUSP | ISTR_SOF | ISTR_ESOF));
}
