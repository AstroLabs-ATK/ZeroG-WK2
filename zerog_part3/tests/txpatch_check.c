// Host check of the TX patch: compiles the PATCHED copy of midi_core.c (see Makefile target test-usbtx) and checks the encoder.
#include <stdio.h>
#include <string.h>
#include "midi_core.h"
static int fails = 0;
#define CHK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)
static PsvitaUsbMidiEvent ev(int n, int a, int b, int c) { PsvitaUsbMidiEvent e; memset(&e, 0, sizeof e); e.size = (uint8_t)n; e.data[0] = (uint8_t)a; e.data[1] = (uint8_t)b; e.data[2] = (uint8_t)c; return e; }
int main(void) {
  uint8_t p[4]; PsvitaUsbMidiEvent e;
  e = ev(3, 0xB0, 74, 100); CHK(psvita_usb_midi_encode_event(&e, p) && p[0] == 0x0B && p[1] == 0xB0 && p[2] == 74 && p[3] == 100);   // CC ch1
  e = ev(3, 0xB7, 16, 0);   CHK(psvita_usb_midi_encode_event(&e, p) && p[0] == 0x0B && p[1] == 0xB7 && p[2] == 16 && p[3] == 0);     // CC ch8
  e = ev(3, 0x90, 60, 127); CHK(psvita_usb_midi_encode_event(&e, p) && p[0] == 0x09);                                                // note on
  e = ev(2, 0xC3, 5, 0);    CHK(psvita_usb_midi_encode_event(&e, p) && p[0] == 0x0C && p[1] == 0xC3 && p[2] == 5 && p[3] == 0);    // program change (2 bytes)
  e = ev(3, 0xF0, 0x7F, 0x7F); CHK(psvita_usb_midi_encode_event(&e, p) && p[0] == 0x04 && p[1] == 0xF0 && p[2] == 0x7F && p[3] == 0x7F); // MMC head
  e = ev(3, 0x06, 0x02, 0xF7); CHK(psvita_usb_midi_encode_event(&e, p) && p[0] == 0x07 && p[1] == 0x06 && p[2] == 0x02 && p[3] == 0xF7); // MMC play tail
  e = ev(1, 0xF8, 0, 0);    CHK(psvita_usb_midi_encode_event(&e, p) && p[0] == 0x0F && p[1] == 0xF8 && p[2] == 0 && p[3] == 0);    // clock still as before
  e = ev(1, 0xFA, 0, 0);    CHK(psvita_usb_midi_event_supported(&e));
  // things that must still be refused
  e = ev(3, 0xB0, 200, 1);  CHK(!psvita_usb_midi_event_supported(&e));      // data byte >= 0x80
  e = ev(3, 0xB0, 1, 200);  CHK(!psvita_usb_midi_event_supported(&e));
  e = ev(2, 0xB0, 1, 0);    CHK(!psvita_usb_midi_event_supported(&e));      // wrong length for CC
  e = ev(3, 0xC0, 1, 0);    CHK(!psvita_usb_midi_event_supported(&e));      // wrong length for program change
  e = ev(1, 0xB0, 0, 0);    CHK(!psvita_usb_midi_event_supported(&e));      // lone status byte
  e = ev(1, 0xF0, 0, 0);    CHK(!psvita_usb_midi_event_supported(&e));
  e = ev(1, 0xFF, 0, 0);    CHK(!psvita_usb_midi_event_supported(&e));      // system reset
  e = ev(3, 0xF0, 0x80, 0); CHK(!psvita_usb_midi_event_supported(&e));
  e = ev(3, 0x10, 0x20, 0x30); CHK(!psvita_usb_midi_event_supported(&e));   // not a status, not a sysex tail
  e = ev(3, 0xB0, 1, 2); e.cable = 1; CHK(!psvita_usb_midi_event_supported(&e));
  CHK(!psvita_usb_midi_event_supported(0));
  // receive path is untouched: a CC arriving from the host is still filtered
  { PsvitaUsbMidiRing r; uint32_t dropped = 0; psvita_usb_midi_ring_init(&r);
    const uint8_t pk[8] = {0x0B, 0xB0, 1, 2, 0x0F, 0xF8, 0, 0};
    PsvitaUsbMidiParseResult pr = psvita_usb_midi_parse_usb_packets(pk, 8, 1, &r, &dropped);
    CHK(pr.accepted == 1 && pr.filtered == 1); }
  printf(fails ? "tx patch check: %d FAILED\n" : "tx patch check: all passed\n", fails);
  return fails != 0;
}
