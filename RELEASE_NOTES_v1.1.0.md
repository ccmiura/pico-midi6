# v1.1.0 - Independent USB-MIDI Ports

## Overview

Pico MIDI 6 OUT now gives each DIN output its own USB-MIDI receive path. When a long SysEx transfer fills one output's queue, the firmware can continue accepting notes and MIDI Clock on the other five outputs.

## New Features

- A stable USB serial number derived from the board’s flash ID helps the host identify the same Pico across USB connections.
- One USB-MIDI 1.0 function with six independent 64-byte Bulk OUT endpoints, each with a dedicated 256-byte receive FIFO.
- One virtual cable per endpoint, mapped directly to one physical MIDI OUT. No USB MIDI input ports are advertised.

## Improvements

- The main loop rotates the starting port and limits receive and transmit work per visit.
- Each port retains its existing 1,023-byte usable ring capacity. When space runs low, unread events stay in that port's TinyUSB FIFO.
- CIN-based forwarding preserves message order, SysEx endings, Real-Time bytes and raw streams containing running status.

## Bug Fixes

- Removed the shared pending event that could block all six outputs behind a single congested port.
- Clear queued data on detected USB session changes to prevent stale messages from resuming after reconfiguration.

## Hardware Compatibility

The original USB-powered Raspberry Pi Pico (RP2040), GPIO 0–5, 74HCT04 inverter, six DIN outputs and 31,250 bps PIO program are unchanged. No board modifications are required.

## Firmware Installation

1. Disconnect MIDI sound modules. Hold BOOTSEL while connecting the Pico to USB.
2. Copy `pico_midi6.uf2` to the RPI-RP2 drive and wait for the Pico to restart.
3. Reopen your MIDI application and verify all six outputs. **Windows MIDI port names, numbers and ordering may change** with the new USB descriptors. Check DAW routing before playback.

## Testing

The firmware built with Pico SDK 2.2.0 and TinyUSB 0.18.0. Native tests using the TinyUSB MIDI class and simulated USB and PIO hardware matched all 872,209 expected output bytes in the forwarding and load tests. Tests covered simultaneous 64 KiB SysEx transfers, each output stalled in turn, and separate reset and reconnect scenarios. The linked descriptors and UF2 payload were also checked.

Windows 11 Home 26H2 enumerated six distinct 32-bit WinMM output names without Windows configuration changes. Physical DIN output, timing and sound module behavior remain unverified. See [the test report](USB_MIDI_TESTS.md) for scope and procedures.

## Known Limitations

- On the tested PC, output 1 appears as `Pico MIDI 6 OUT`. Outputs 2–6 carry prefixes such as `MIDIOUT2`. Exact names and order may vary across systems.
- Each DIN output sends up to 3,125 bytes per second. Later events on that output wait behind earlier data. A 64 KiB SysEx takes at least 20.97 seconds.
- USB bandwidth, host scheduling and CPU time are shared. A sending application may serialize traffic. Timing isolation and jitter bounds are not guaranteed.
- A reset can interrupt SysEx or discard a pending Note Off. A byte already being transmitted may finish. The firmware sends no automatic reset messages.
- The USB VID/PID pair is for prototyping.
