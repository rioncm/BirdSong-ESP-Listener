# Project Hardware

## EPS 32 Module
AITRIP 3Sets USB C 38 Pin ESP32 ESP-32D ESP-WROOM-32 CP2012 WiFi+Bluetooth Dual Core Type-C Interface ESP32-DevKitC-32 Development Board Module with ESP32 Breakout Board Shield Terminal Adapter

## Microphone
 INMP441 Omnidirectional Microphone Module MEMS I2S Interface Supports ESP32 High Precision Low Power Digital Output

## Other

## Wiring Plan (INMP441 ↔ ESP32 Dev Kits)

| INMP441 Pin | wire color | ESP32 DevKitC-32 Pin | Seeed XIAO ESP32C3 Pad (GPIO) | Notes |
| --- | --- | --- | --- | --- |
| GND | BLACK | GND | GND | Tie to common ground with shortest practical trace. |
| SCK | BLUE | GPIO18 (VSPI CLK) | D3 (GPIO5) | I2S bit clock (BCLK); route as short, straight trace. |
| WS | GREEN | GPIO19 (VSPI MISO) | D2 (GPIO4) | I2S word select (LRCLK). |
| SD | YELLOW | GPIO23 [alt 21] (VSPI MOSI) | D4 (GPIO6) | I2S serial data input to MCU. |
| L/R | WHITE | GND | GND | Forces microphone to left channel; leave high for right channel if desired. |

- On the Seeed XIAO ESP32C3, avoid GPIO18 / GPIO19 because they are hard-wired to the native USB D−/D+ pair; reassigning them disables the onboard USB CDC/JTAG interface.
- Keep I2S lines away from high-noise traces (USB power, antenna).
- If multiple microphones share the bus, only one should drive `SD`; others require tri-state control.
- For prototype builds, use dupont jumpers no longer than 10 cm to maintain signal integrity.
