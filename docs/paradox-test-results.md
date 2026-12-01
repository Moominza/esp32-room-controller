# Paradox integration: current test result

Date: 2026-12-01. This dated addendum updates the installation facts in the
[independent assessment](paradox-independent-review.md); historical claims in
that review describe the evidence available on its original date.

## Operational communication restored

Owner-authorized Ethernet tests identified the installed gateway as original
firmware 0.4.0, Leonardo ETH with W5500, static address 192.168.0.160,
raw port 10001, management port 10002, UART 9600 baud. PAI is 3.8.1.
After the owner fitted a terminal shield, a single PAI identification exchange
returned a complete 37-byte response with valid checksum identifying MG5050.
This establishes bidirectional communication for that exchange, not immunity
to intermittent wiring, electrical faults or long-duration reliability.

The owner independently photographed the keypad's section 911 display.
The literal displayed password encoding was rejected; replacing the displayed
zero with hexadecimal A in the transmitted PC password authenticated once.
The diagnostic then sent a session disconnect and closed TCP. No panel
configuration writes were made. No credential values or raw login frames are
included here. This model-specific zero encoding is described in the
[PAI FAQ](https://github.com/ParadoxAlarmInterface/pai/wiki/FAQ#authentication-failed-wrong-password).

The owner's subsequent PAI log shows authentication success at 16:21:57,
online availability at 16:22:00 and successful status responses through
16:22:01. The early lockout messages in the same file belong to an older
session. This is a short functional observation, not a stability campaign.
BabyWare regression has not yet been demonstrated after recovery.

A later read-only management observation reported PAI connected, 32,745 bytes
TCP-to-UART and 32,709 UART-to-TCP, with matching paired counters and zero
reported write errors. No raw client was opened during this observation.

## Serial feasibility result

The exact [PAI 3.8.1 MG implementation](https://github.com/ParadoxAlarmInterface/pai/blob/3.8.1/paradox/hardware/spectra_magellan/panel.py)
has only bypass/clear-bypass zone actions; those operate bypass, not detection
input open/restore. PGM and panic commands are not substitutes for a supervised
zone input and were not exercised. Successful authentication does not establish
additional detector-input functionality. BabyWare programming capabilities are
broader than PAI's action API, but do not prove external runtime zone input.

Paradox's [integration module catalogue](https://www.paradox.com/Products/CAT_DIGIPLEX/SpecialModules.asp?CATID=7&Lng=2&SUBCATID=75)
describes PRT3 virtual inputs and BUS2SER for EVO. MG5050 compatibility remains
unestablished. No supported serial detector-state mechanism has been identified;
this is not proof that no such firmware mechanism exists. Manufacturer evidence
is still required before implementing one. No operational command discovery,
module identity spoofing or expansion-bus injection is proposed.

## Completed simulation milestone

`lib/zone_gateway` is a portable, allocation-free policy core, not deployed
firmware. A zone selects up to 32 member sensor slots; multiple zone instances
can share sensors. Every required member must have a fresh observation.
Any unavailable member makes the logical zone unavailable immediately, even
during a hold interval or when another member reports occupied. Expiration is
latched until a new sample. Network heartbeat alone has no sample-refresh API.

Continuous occupied observations qualify for a configurable onset delay.
Clear cancels a pending onset. After asserted occupancy, clear starts a
configurable hold period. Faults cancel timers. Recovery with occupied data
remains unavailable until the onset qualification completes; fresh clear data
restores clear immediately. This conservative recovery policy is explicit.
Empty/out-of-range membership and invalid intervals fail unavailable.

The simulated output records state transitions only. It cannot drive pins,
contact a panel, imitate a module or prove an electrical response. Host tests
cover startup, exact freshness deadlines, grouped/independent zones, detection
cancellation, hold, failure during hold, recovery, timer rollover and latched
expiration. Evaluation must run regularly, at least once per configured timeout;
intervals must be below half the 32-bit millisecond range.

This is the first policy milestone, not completion of architecture phase R2.
Authenticated transport, replay/session protection, persistent configuration,
event ring, diagnostics web UI, controller publisher, watchdog and physical
outputs remain unimplemented. Samples must only be accepted after transport
authentication, monotonic sequence/session checks and freshness validation;
the core's local timestamp is not a remote clock or network security mechanism.

## Hardware decision and next evidence

Validation: all 94 native test cases passed, including the six new policy
tests. Run with `pio test -e native`; the project CI discovers the new suite
automatically. `pio run -e esp32dev` passed with no compiler warnings emitted.
The new policy is not linked into deployed room firmware; the ESP32 build is
a regression check, not validation of gateway hardware behaviour.

For an actual panel reaction with a supported zone source, use an isolated
contact interface to a confirmed unused onboard input, or a genuine compatible
ZX8 when more inputs are needed. Preserve existing tamper and panic circuits.
Panel configuration and installation are separate commissioning steps; none
were changed in this milestone. The independent review supplies the relay,
reed and PhotoMOS comparison, candidate EOL circuit and bench acceptance gates.

Minimum isolated output bench: spare MCU, regulated supply with fault control,
one suitably rated isolated contact channel plus an independent health path,
specified resistor loads, meter/readback and watchdog. Initial dummy-load tests
must verify clear, occupied, unavailable, host freeze, reset and power loss.
Actual panel resistor thresholds and fault policy need verification before
connecting hardware. A genuine-module bus study additionally needs a spare
panel/keypad/ZX8 and protected receive-only instrumentation. No such equipment
has been identified as available; no bus-electrical compatibility is claimed.

Recommendation: preserve Leonardo as the serial bridge; develop the richer
gateway separately. The immediate software result is supervised zone logic
tested against a simulated output. A real alarm response remains contingent
on a validated physical interface or authoritative serial support, not on
reusing PAI commands with different meanings.
