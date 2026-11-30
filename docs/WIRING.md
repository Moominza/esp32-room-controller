# Wiring

| ESP32-WROOM-32 | LD2450 | LD2410C | Notes |
|---|---|---|---|
| 5V / VIN | 5V | VCC | Regulated 5 V, at least 200 mA |
| GND | GND | GND | Common ground |
| GPIO16 | TX | TX | Radar to ESP32, 256000 baud 8N1 |
| GPIO17 | RX | RX | ESP32 to radar |
| GPIO4 | - | OUT | LD2410C only, optional; `ROOM_RADAR_OUT_PIN=-1` if unused |

Select the attached model on the Presence Sensors page or with the serial command
`SENSOR LD2450` / `SENSOR LD2410C`.

## Mounting an LD2450

- Mount on a wall facing into the room; its nominal view is about 60 degrees to
  each side and 6 m deep.
- Enter the position and facing direction on the Calibration page.
- Walk to one side and check that the marker moves the same way. If not, tick
  **Mirror left and right**.

## Cautions

- Never apply 5 V or 12 V to an ESP32 GPIO. Radar serial signals are 3.3 V; only
  the supply pin takes 5 V.
- Follow the labels on the radar board, not wire colours or an assumed order.
- Check that the 5V/VIN pin of your board carries 5 V.
- GPIO16 and GPIO17 are free on WROOM-32 modules. WROVER modules use them for
  PSRAM.
- Mount away from metal, fans and moving curtains.

## Alarm panel

No alarm connection exists. Do not connect a Paradox MG5050 zone or a relay coil
to an ESP32 GPIO. An isolated interface and its failure behaviour must be
designed and tested first.
