#!/usr/bin/env python3
"""ZERO-G patch for the COPY of psvita-usb-audio-midi (MIT): let the Vita TRANSMIT channel-voice MIDI (CC, notes, ...) and 3-byte SysEx
fragments (for MMC transport). Upstream filters everything except clock/start/continue/stop on the way out.
Only src/common/midi_core.c is changed, and only the two TX helpers. Receive is untouched (still real-time only).
Usage: python3 -I apply_tx_patch.py <copied-upstream>/src/common/midi_core.c      (fails loudly if the anchors are not found)
"""
import sys

OLD_SUPPORTED = """int psvita_usb_midi_event_supported(const PsvitaUsbMidiEvent *event)
{
	if (!event || event->cable != 0 || event->size != 1) return 0;
	return realtime_status_supported(event->data[0]);
}"""
NEW_SUPPORTED = """/* ZERO-G TX patch: besides real-time bytes, a single event may now carry one channel-voice message (status 0x80-0xEF, data bytes < 0x80)
 * or one 3-byte SysEx fragment: F0 xx yy (CIN 4) or xx yy F7 (CIN 7). Longer SysEx is sent as several events. */
static int zg_channel_len(uint8_t st)
{
	if (st < 0x80u || st >= 0xf0u) return 0;
	return ((st & 0xf0u) == 0xc0u || (st & 0xf0u) == 0xd0u) ? 2 : 3;
}
static int zg_sysex_head(const PsvitaUsbMidiEvent *e)
{
	return e->size == 3 && e->data[0] == 0xf0u && e->data[1] < 0x80u && e->data[2] < 0x80u;
}
static int zg_sysex_tail(const PsvitaUsbMidiEvent *e)
{
	return e->size == 3 && e->data[0] < 0x80u && e->data[1] < 0x80u && e->data[2] == 0xf7u;
}
int psvita_usb_midi_event_supported(const PsvitaUsbMidiEvent *event)
{
	if (!event || event->cable != 0) return 0;
	if (event->size == 1) return realtime_status_supported(event->data[0]);
	if (zg_sysex_head(event) || zg_sysex_tail(event)) return 1;
	const int len = zg_channel_len(event->data[0]);
	if (len == 0 || event->size != len) return 0;
	for (int i = 1; i < len; ++i) if (event->data[i] >= 0x80u) return 0;
	return 1;
}"""
OLD_ENCODE = """	if (!packet || !psvita_usb_midi_event_supported(event)) return 0;
	packet[0] = 0x0fu;
	packet[1] = event->data[0];
	packet[2] = 0;
	packet[3] = 0;
	return 1;"""
NEW_ENCODE = """	if (!packet || !psvita_usb_midi_event_supported(event)) return 0;
	if (event->size == 1) {
		packet[0] = 0x0fu;
		packet[1] = event->data[0];
		packet[2] = 0;
		packet[3] = 0;
		return 1;
	}
	if (zg_sysex_head(event)) packet[0] = 0x04u;
	else if (zg_sysex_tail(event)) packet[0] = 0x07u;
	else packet[0] = (uint8_t)(event->data[0] >> 4);   /* cable 0, CIN = status high nibble for channel-voice messages */
	packet[1] = event->data[0];
	packet[2] = event->data[1];
	packet[3] = event->size == 3 ? event->data[2] : 0;
	return 1;"""

def main():
    p = sys.argv[1]
    s = open(p).read()
    for old in (OLD_SUPPORTED, OLD_ENCODE):
        if s.count(old) != 1:
            sys.exit("apply_tx_patch: anchor not found exactly once in %s (upstream changed?)" % p)
    s = s.replace(OLD_SUPPORTED, NEW_SUPPORTED).replace(OLD_ENCODE, NEW_ENCODE)
    open(p, "w").write(s)
    print("TX patch applied to", p)

if __name__ == "__main__":
    main()
