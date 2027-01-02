/*
 * USB serial port (CDC-ACM) on the STM32WB55's full-speed device controller (RM0434 chapter
 * "USB"). Endpoint 0 is control, 1 carries the data both ways, 2 is the notification endpoint
 * the class requires and is never used.
 *
 * The controller works from 1KB of its own packet memory, which the CPU must access 16 bits at
 * a time. Endpoint registers are unusual: status and toggle bits flip when written as 1, and
 * the "transfer complete" bits clear when written as 0 -- hence ep_set().
 */
#include "usb.h"
#include "gpio.h"
#include "stm32wb55xx.h"
#include "systick.h"
#include <stdint.h>

#define PACKET 64U
/* Packet memory layout, in bytes. The buffer table itself sits at 0. */
#define EP0_TX 0x040U
#define EP0_RX 0x080U
#define EP1_TX 0x0C0U
#define EP1_RX 0x100U
#define EP2_TX 0x140U

#define EPR(n) (*(volatile uint16_t *)(USB_BASE + 4U * (n)))
#define PMA ((volatile uint16_t *)USB_PMAADDR)
#define RX_64 0x8400U /* room for 64 bytes: two blocks of 32 */

static const GpioPin USB_DM = {GPIOA, 11};
static const GpioPin USB_DP = {GPIOA, 12};

static const uint8_t DEVICE[] = {18, 1, 0x00, 0x02, 2, 0, 0, PACKET,
                                 0x83, 0x04, 0x40, 0x57, /* ST's IDs for a serial port on its chips */
                                 0x00, 0x01, 1, 2, 3, 1};

static const uint8_t CONFIG[] = {
    9, 2, 67, 0, 2, 1, 0, 0x80, 250,        /* bus powered, up to 500mA (charging) */
    9, 4, 0, 0, 1, 2, 2, 1, 0,              /* interface 0: communications, ACM */
    5, 0x24, 0, 0x10, 0x01,                 /* header */
    5, 0x24, 1, 0, 1,                       /* call management: none */
    4, 0x24, 2, 2,                          /* ACM: line coding and state */
    5, 0x24, 6, 0, 1,                       /* union */
    7, 5, 0x82, 3, 8, 0, 255,               /* endpoint 2 in, interrupt */
    9, 4, 1, 0, 2, 0x0A, 0, 0, 0,           /* interface 1: data */
    7, 5, 0x01, 2, PACKET, 0, 0,            /* endpoint 1 out, bulk */
    7, 5, 0x81, 2, PACKET, 0, 0};           /* endpoint 1 in, bulk */
_Static_assert(sizeof CONFIG == 67, "the length is also inside the descriptor");

static volatile bool configured, suspended, port_open;
static uint8_t new_address;
static uint8_t line_coding[7] = {0x00, 0xC2, 0x01, 0x00, 0, 0, 8}; /* 115200 8N1; ignored */
static bool expect_line_coding;

static const uint8_t *ep0_data;
static uint32_t ep0_left;
static bool ep0_end_empty; /* finish with an empty packet, so the computer knows it's over */
static uint8_t scratch[2 + 2 * 16];

#define RING 1024U
static volatile uint8_t ring[RING];
static volatile uint32_t ring_in, ring_out;
static volatile bool rx_waiting; /* a packet is sitting in packet memory: no room yet */
static volatile bool tx_busy;

/* ---- packet memory and endpoint registers ---- */

static void pma_write(uint32_t at, const uint8_t *p, uint32_t n) {
  for (uint32_t i = 0; i < n; i += 2U) {
    PMA[(at + i) / 2U] = (uint16_t)(p[i] | (i + 1U < n ? p[i + 1U] : 0) << 8);
  }
}

static uint8_t pma_byte(uint32_t at) {
  uint16_t v = PMA[at / 2U];
  return (uint8_t)(at & 1U ? v >> 8 : v);
}

/* Buffer table: four 16-bit words per endpoint. */
static void table(uint32_t ep, uint32_t tx, uint32_t rx) {
  PMA[ep * 4U] = (uint16_t)tx;
  PMA[ep * 4U + 1U] = 0;
  PMA[ep * 4U + 2U] = (uint16_t)rx;
  PMA[ep * 4U + 3U] = RX_64;
}

static uint32_t rx_length(uint32_t ep) {
  return PMA[ep * 4U + 3U] & 0x3FFU;
}

/* Makes the flip-when-written bits in `mask` equal `want`, and changes nothing else. */
static void ep_set(uint32_t ep, uint16_t mask, uint16_t want) {
  uint16_t r = EPR(ep);
  EPR(ep) = (uint16_t)((r & USB_EPREG_MASK) | USB_EP_CTR_RX | USB_EP_CTR_TX | ((r ^ want) & mask));
}

static void ep_configure(uint32_t ep, uint16_t type, uint16_t rx_stat, uint16_t tx_stat) {
  uint16_t flips = USB_EP_DTOG_RX | USB_EP_DTOG_TX | USB_EPRX_STAT | USB_EPTX_STAT;
  uint16_t r = EPR(ep);
  EPR(ep) = (uint16_t)(type | ep | ((r ^ (rx_stat | tx_stat)) & flips)); /* also clears CTR */
}

static void send_packet(uint32_t ep, uint32_t at, const uint8_t *p, uint32_t n) {
  pma_write(at, p, n);
  PMA[ep * 4U + 1U] = (uint16_t)n;
  ep_set(ep, USB_EPTX_STAT, USB_EP_TX_VALID);
}

/* ---- control requests ---- */

static void ep0_next(void) {
  uint32_t n = ep0_left < PACKET ? ep0_left : PACKET;
  if (n == 0) {
    ep0_end_empty = false;
  }
  send_packet(0, EP0_TX, ep0_data, n);
  ep0_data += n;
  ep0_left -= n;
}

static void ep0_reply(const uint8_t *p, uint32_t n, uint32_t asked) {
  ep0_end_empty = n < asked && n % PACKET == 0 && n > 0;
  ep0_data = p;
  ep0_left = n < asked ? n : asked;
  ep0_next();
}

static void ep0_done(void) {
  ep0_end_empty = false;
  ep0_left = 0;
  send_packet(0, EP0_TX, scratch, 0);
}

static void reply_string(uint32_t index, uint32_t asked) {
  char serial[11] = "bok_";
  const char *s = "Bok OS"; /* maker and product */
  if (index == 0) {
    static const uint8_t ENGLISH[] = {4, 3, 0x09, 0x04};
    ep0_reply(ENGLISH, 4, asked);
    return;
  }
  if (index == 3) { /* from the chip's unique ID: the Mac names the port after this */
    const uint32_t *uid = (const uint32_t *)UID_BASE;
    uint32_t id = uid[0] ^ uid[1] ^ uid[2];
    id ^= id >> 24;
    for (int i = 0; i < 6; i++) {
      serial[4 + i] = "0123456789abcdef"[id >> (20 - i * 4) & 0xFU];
    }
    serial[10] = '\0';
    s = serial;
  }
  uint32_t n = 2;
  while (*s) {
    scratch[n++] = (uint8_t)*s++;
    scratch[n++] = 0;
  }
  scratch[0] = (uint8_t)n;
  scratch[1] = 3;
  ep0_reply(scratch, n, asked);
}

static void setup(void) {
  uint8_t r[8];
  for (uint32_t i = 0; i < 8U; i++) {
    r[i] = pma_byte(EP0_RX + i);
  }
  uint32_t value = r[2] | (uint32_t)r[3] << 8, asked = r[6] | (uint32_t)r[7] << 8;
  expect_line_coding = false;
  new_address = 0;
  switch ((uint32_t)r[0] << 8 | r[1]) {
  case 0x8006: /* get descriptor */
    if (r[3] == 1) {
      ep0_reply(DEVICE, sizeof DEVICE, asked);
      return;
    }
    if (r[3] == 2) {
      ep0_reply(CONFIG, sizeof CONFIG, asked);
      return;
    }
    if (r[3] == 3 && r[2] <= 3) {
      reply_string(r[2], asked);
      return;
    }
    break;
  case 0x0005: /* set address: takes effect after this exchange ends */
    new_address = (uint8_t)(value & 0x7FU);
    ep0_done();
    return;
  case 0x0009: /* set configuration */
    if (value <= 1) {
      configured = value == 1;
      port_open = false;
      tx_busy = false;
      rx_waiting = false;
      ring_out = ring_in;
      table(1, EP1_TX, EP1_RX);
      table(2, EP2_TX, EP2_TX);
      ep_configure(1, USB_EP_BULK, configured ? USB_EP_RX_VALID : USB_EP_RX_DIS,
                   configured ? USB_EP_TX_NAK : USB_EP_TX_DIS);
      ep_configure(2, USB_EP_INTERRUPT, USB_EP_RX_DIS, configured ? USB_EP_TX_NAK : USB_EP_TX_DIS);
      ep0_done();
      return;
    }
    break;
  case 0x8008: /* get configuration */
    scratch[0] = configured ? 1 : 0;
    ep0_reply(scratch, 1, asked);
    return;
  case 0x8000: /* get status: device, interface, endpoint */
  case 0x8100:
  case 0x8200:
    scratch[0] = 0;
    scratch[1] = 0;
    ep0_reply(scratch, 2, asked);
    return;
  case 0x810A: /* get interface */
    scratch[0] = 0;
    ep0_reply(scratch, 1, asked);
    return;
  case 0x0201: /* clear halt: start the endpoint's toggles over */
    if (r[4] == 0x81 || r[4] == 0x01) {
      uint16_t flip = r[4] & 0x80U ? USB_EP_DTOG_TX : USB_EP_DTOG_RX;
      ep_set(1, flip, 0);
    }
    ep0_done();
    return;
  case 0x010B: /* set interface */
  case 0x2123: /* send break */
    ep0_done();
    return;
  case 0x2120: /* set line coding: seven bytes follow */
    expect_line_coding = true;
    return;
  case 0xA121: /* get line coding */
    ep0_reply(line_coding, sizeof line_coding, asked);
    return;
  case 0x2122: /* control line state: bit 0 is set while a program has the port open */
    if ((value & 1U) && !port_open) {
      ring_out = ring_in; /* nothing left over from whoever had it before */
    }
    port_open = (value & 1U) != 0;
    ep0_done();
    return;
  default:
    break;
  }
  ep_set(0, USB_EPTX_STAT, USB_EP_TX_STALL); /* not supported */
}

/* ---- data ---- */

static void take_packet(void) {
  uint32_t n = rx_length(1);
  if (ring_in - ring_out + n > RING) {
    rx_waiting = true; /* the controller tells the computer to wait until usb_read() makes room */
    return;
  }
  rx_waiting = false;
  for (uint32_t i = 0; i < n; i++) {
    ring[(ring_in + i) % RING] = pma_byte(EP1_RX + i);
  }
  ring_in += n;
  ep_set(1, USB_EPRX_STAT, USB_EP_RX_VALID);
}

static void transfer_done(void) {
  uint32_t ep = USB->ISTR & USB_ISTR_EP_ID;
  uint16_t r = EPR(ep);
  if (r & USB_EP_CTR_RX) {
    EPR(ep) = (uint16_t)((r & USB_EPREG_MASK & ~USB_EP_CTR_RX) | USB_EP_CTR_TX);
    delay_us(1); /* errata: the received length may land just after the interrupt */
    if (ep == 0) {
      if (r & USB_EP_SETUP) {
        setup();
      } else if (expect_line_coding) {
        expect_line_coding = false;
        for (uint32_t i = 0; i < sizeof line_coding && i < rx_length(0); i++) {
          line_coding[i] = pma_byte(EP0_RX + i);
        }
        ep0_done();
      }
      ep_set(0, USB_EPRX_STAT, USB_EP_RX_VALID);
    } else if (ep == 1) {
      take_packet();
    }
  }
  if (r & USB_EP_CTR_TX) {
    EPR(ep) = (uint16_t)((EPR(ep) & USB_EPREG_MASK & ~USB_EP_CTR_TX) | USB_EP_CTR_RX);
    if (ep == 1) {
      tx_busy = false;
    } else if (ep == 0) {
      if (new_address) {
        USB->DADDR = (uint16_t)(USB_DADDR_EF | new_address);
        new_address = 0;
      } else if (ep0_left > 0 || ep0_end_empty) {
        ep0_next();
      }
    }
  }
}

static void bus_reset(void) {
  configured = false;
  suspended = false;
  port_open = false;
  new_address = 0;
  USB->BTABLE = 0;
  table(0, EP0_TX, EP0_RX);
  ep_configure(0, USB_EP_CONTROL, USB_EP_RX_VALID, USB_EP_TX_NAK);
  USB->DADDR = USB_DADDR_EF;
}

void USB_LP_IRQHandler(void) {
  uint16_t what = USB->ISTR;
  if (what & USB_ISTR_RESET) {
    USB->ISTR = (uint16_t)~USB_ISTR_RESET;
    bus_reset();
    return;
  }
  if (what & USB_ISTR_WKUP) {
    USB->CNTR &= (uint16_t)~USB_CNTR_FSUSP;
    USB->ISTR = (uint16_t)~USB_ISTR_WKUP;
    suspended = false;
  }
  if (what & USB_ISTR_SUSP) { /* unplugged, or the computer went to sleep */
    USB->CNTR |= USB_CNTR_FSUSP;
    USB->ISTR = (uint16_t)~USB_ISTR_SUSP;
    suspended = true;
  }
  while (USB->ISTR & USB_ISTR_CTR) {
    transfer_done();
  }
}

/* ---- the interface ---- */

void usb_init(void) {
  /* 48MHz for USB from the second PLL: 32MHz crystal / 2 * 6 / 2. It shares its input and /2
   * with the main PLL (kernel/clock.c). */
  RCC->PLLSAI1CFGR = 6U << RCC_PLLSAI1CFGR_PLLN_Pos | RCC_PLLSAI1CFGR_PLLQ_0;
  RCC->CR |= RCC_CR_PLLSAI1ON;
  RCC->PLLSAI1CFGR |= RCC_PLLSAI1CFGR_PLLQEN;
  uint32_t start = systick_millis();
  while (!(RCC->CR & RCC_CR_PLLSAI1RDY)) {
    if (systick_millis() - start > 50U) {
      return; /* no USB, but everything else still works */
    }
  }
  RCC->CCIPR = (RCC->CCIPR & ~RCC_CCIPR_CLK48SEL) | RCC_CCIPR_CLK48SEL_0;

  PWR->CR2 |= PWR_CR2_USV; /* the USB pins' supply is present */
  gpio_init_af(&USB_DM, 10, GPIO_PULL_NONE);
  gpio_init_af(&USB_DP, 10, GPIO_PULL_NONE);
  GPIOA->OSPEEDR |= 3U << (11U * 2U) | 3U << (12U * 2U);

  RCC->APB1ENR1 |= RCC_APB1ENR1_USBEN;
  (void)RCC->APB1ENR1;
  USB->CNTR = USB_CNTR_FRES; /* power up, still held in reset */
  delay_us(10);
  USB->CNTR = 0;
  USB->ISTR = 0;
  USB->BTABLE = 0;
  USB->CNTR = USB_CNTR_CTRM | USB_CNTR_RESETM | USB_CNTR_SUSPM | USB_CNTR_WKUPM;
  NVIC_SetPriority(USB_LP_IRQn, 3); /* below the infrared and radio edge timing */
  NVIC_EnableIRQ(USB_LP_IRQn);
  USB->BCDR |= USB_BCDR_DPPU; /* "I'm here" */
}

bool usb_connected(void) {
  return configured && port_open && !suspended;
}

int usb_read(void *buf, int max) {
  uint8_t *out = (uint8_t *)buf;
  int n = 0;
  NVIC_DisableIRQ(USB_LP_IRQn);
  while (n < max && ring_out != ring_in) {
    out[n++] = ring[ring_out % RING];
    ring_out++;
  }
  if (rx_waiting && configured) {
    take_packet();
  }
  NVIC_EnableIRQ(USB_LP_IRQn);
  return n;
}

static bool wait_sent(void) {
  uint32_t start = systick_millis();
  while (tx_busy) {
    if (!usb_connected()) {
      return false;
    }
    if (systick_millis() - start > 1000U) {
      port_open = false; /* open but not reading: don't wait again until it is reopened */
      return false;
    }
  }
  return usb_connected();
}

bool usb_write(const void *buf, int len) {
  const uint8_t *p = (const uint8_t *)buf;
  bool end_empty = len > 0 && (uint32_t)len % PACKET == 0;
  while (len > 0 || end_empty) {
    uint32_t n = (uint32_t)len < PACKET ? (uint32_t)len : PACKET;
    if (!wait_sent()) {
      return false;
    }
    NVIC_DisableIRQ(USB_LP_IRQn);
    tx_busy = true;
    send_packet(1, EP1_TX, p, n);
    NVIC_EnableIRQ(USB_LP_IRQn);
    if (n == 0) {
      end_empty = false;
    }
    p += n;
    len -= (int)n;
  }
  return wait_sent();
}
