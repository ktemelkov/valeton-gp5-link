# Valeton GP-5 Link

This repository contains two firmware projects that work together to control a
Valeton GP-5 and show its selected preset:

- [gp5-controller](gp5-controller/README.md) — Guitar-mounted firmware that connects to the GP-5 over BLE, switches presets using the guitar controls, and provides a BLE preset manager.
- [gp5-display](gp5-display/README.md) — Firmware for a separate nRF52840 board with an OLED. It connects over BLE to the controller and displays the current preset name.
