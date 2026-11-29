// SPDX-License-Identifier: GPL-3.0-only
// Device-side SIE register model. USB packets and SOF come from tests/usb.c.
static unsigned common_regs[16], endpoint_regs[5][8], selected, read_data;
static unsigned in_bytes, ep0_bytes;
static unsigned *reg(unsigned n)
{
    return n < 16 ? common_regs+n : &endpoint_regs[selected][n-16];
}
static void fm1_usb_sie_wr_start(unsigned r, unsigned v)
{
    if (r == 14) selected = v;
    *reg(r) = v;
    if (r == 20 && (v & 16)) *reg(r) = 0; // release RX FIFO
}
static void fm1_usb_sie_rd_start(unsigned r)
{
    read_data = *reg(r);
    if (r >= 2 && r <= 6) *reg(r) = 0; // interrupt status clears on read
}
static unsigned fm1_usb_sie_data(void) { return read_data; }
static unsigned fm1_usb_sie_done(void) { return 1; }
static unsigned fm1_usb_sie_on(void) { return 1; }
static unsigned fm1_usb_sof_take(void) { return 1; }
static void fm1_usb_ep0_send(void *p, unsigned n) { (void)p; ep0_bytes = n; }
static void fm1_usb_ep4_send(void *p, unsigned n) { (void)p; in_bytes = n; }
#define fm1_usb_ep0_buf(p) ((void)(p))
#define fm1_usb_ep_txbuf(ep,p) ((void)(p))
#define fm1_usb_ep_rxbuf(ep,p) ((void)(p))
#define fm1_usb_ep4_txbuf(p) ((void)(p))
#define fm1_usb_ep4_rxbuf(p) ((void)(p))
#define fm1_usb_attach(p) ((void)(p))
#define fm1_usb_ep_send(ep,p,n) ((void)(p))
#define fm1_usb_ep_enable(e) ((void)(e))
#define fm1_usb_rx_sync() ((void)0)
#define fm1_usb_reset() ((void)0)
#define fm1_usb_off() ((void)0)
#define fm1_delay_ms(n) ((void)(n))
