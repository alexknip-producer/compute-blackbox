// SPDX-License-Identifier: MPL-2.0
// EP4 handling adapted from felucca-bsp usb.c, copyright (C) 2026
// Leo Kuroshita (@kurogedelic), Hügelton Instruments, and Kerem Kilic.
// EP4 DMA buffers and CSR handshakes follow the pinned Black Box BSP.
static void uac_service(void)
{
    static unsigned online, waiting;
    unsigned audio_online = m3_available();
#if COMPUTE_ADAPTIVE
    // Keep servicing the endpoint FIFOs while the core drains/restarts.
    audio_online |= adaptive_busy;
#endif
    unsigned live = usb.up && usb.config && !usb.suspended && audio_online;
    if (live != online) {
        if (!live && usb.up && (uac.alt || uo.alt)) {
            uac_ep4_reset();
            uo_ep4_reset();
        }
        online = live;
        uac_stream(uac.alt);
        uo_stream(uo.alt);
        usb_audio.clock.anchored = 0;
        waiting = 0;
    }
    if (!live || !(uac.alt || uo.alt)) return;
    sie_wr(S_INDEX, 4);
    if (uo.alt) {
        unsigned csr = sie_rd(S_RXCSR1);
        if (csr & 1u) {
            csr |= sie_rd(S_RXCSR2) << 8;
            unsigned bytes = sie_rd(S_RXCOUNT1) | sie_rd(S_RXCOUNT2) << 8;
            fm1_usb_rx_sync();
            if (!(bytes % 4) && bytes <= sizeof(ep4rx)-4) {
                usb_push(&usb_audio.playback, ep4rx, bytes / 4);
                ++usb_audio.playback.packets;
            } else ++usb_bad_packets;
            csr = (csr & ~0x164u) | 0x10u;
            sie_wr(S_RXCSR1, csr & 255);
            sie_wr(S_RXCSR2, csr >> 8);
        }
    }
    if (!uac.alt) return;
    unsigned csr = sie_rd(S_TXCSR1);
    if (csr & 1) {
        if (waiting < 40 && ++waiting == 40) {
            usb_stream_set(&usb_audio.capture, usb_audio.capture.rate, 0);
            ++usb_capture_stalls;
        }
        return;
    }
    if (!usb_audio.capture.enabled && !m3_admit(m3_load() | LOAD_IN)) return;
    if (!usb_audio.capture.enabled)
        usb_stream_set(&usb_audio.capture, usb_audio.capture.rate, 1);
    waiting = 0;
    if (csr & 4) ++usb_missed_in;
    unsigned n = usb_capture_packet(&usb_audio, ep4tx);
    fm1_usb_ep4_send(ep4tx, n * 4);
    sie_wr(S_TXCSR1, 1);
    ++usb_audio.capture.packets;
}
