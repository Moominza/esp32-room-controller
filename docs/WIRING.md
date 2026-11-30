# Wiring

| ESP32-WROOM-32 | HLK-LD2410C | Notes |
|---|---|---|
| 5V / VIN | VCC | Regulated 5 V, able to supply at least 200 mA |
| GND | GND | Common ground |
| GPIO16 | TX | Radar to ESP32, 256000 baud 8N1 |
| GPIO17 | RX | ESP32 to radar |
| GPIO4 | OUT | Optional; set `ROOM_RADAR_OUT_PIN=-1` if unused |

## Cautions

- Never apply 5 V or 12 V to an ESP32 GPIO. The LD2410C serial and OUT signals
  are 3.3 V; only VCC takes 5 V.
- Follow the labels on the radar board, not wire colours or an assumed pin
  order.
- On most development boards the 5V/VIN pin carries USB 5 V when powered by USB.
  Verify this on your board.
- GPIO16 and GPIO17 are free on WROOM-32 modules. WROVER modules use them for
  PSRAM; choose other pins there.
- Check that nothing else on the board or carrier PCB uses GPIO4, 16 or 17.
- Mount the radar away from metal, fans and moving curtains.

## Alarm panel

No alarm connection exists yet. `ROOM_ALARM_OUTPUT_PIN` is `-1` and no code
drives it. Do not connect a Paradox MG5050 zone or a relay coil to an ESP32
GPIO. A suitable isolated interface and its failure behaviour must be designed
and tested first (Milestone 6).
