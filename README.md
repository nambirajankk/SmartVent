# SmartVent
### Humidity-Responsive Smart Ventilation with RPM-Based Mechanical Fault Detection

SmartVent is an ESP8266-based intelligent ventilation system that automatically adjusts fan speed according to ambient humidity while monitoring electrical current and fan RPM to identify abnormal mechanical operation.

## Key Features

- **Automatic Ventilation:** Adjusts fan speed based on real-time humidity measurements.
- **Manual Control:** Allows users to control fan operation through a web dashboard.
- **RPM Monitoring:** Tracks fan speed using tachometer feedback.
- **Mechanical Fault Detection:** Identifies potential fan blockage and abnormal operating conditions using RPM and current measurements.
- **Current Monitoring:** Measures real-time fan current using an ACS712 sensor.
- **Cloud Connectivity:** Uses Firebase Realtime Database for remote monitoring and control.
- **Fault Handling:** Includes sensor-fault fallback behavior to maintain ventilation.

## System Architecture

The system consists of three main parts:

1. **Embedded Hardware:** ESP8266, DHT22, ACS712, and a tachometer-equipped DC fan.
2. **Firmware:** Handles sensor acquisition, fan-speed control, RPM measurement, fault detection, and Firebase communication.
3. **Web Dashboard:** Displays live sensor readings, fan status, diagnostics, energy information, and event history.

## Hardware Components

| Component | Purpose |
|---|---|
| ESP8266 NodeMCU | Main controller |
| DHT22 | Temperature and humidity sensing |
| ACS712 5A | Current measurement |
| 12V DC fan | Ventilation |
| Tachometer feedback | RPM measurement |
| DC-DC converter | Power regulation |

## Software and Technologies

- Arduino Framework
- PlatformIO
- ESP8266 Wi-Fi
- Firebase Realtime Database
- HTML, CSS and JavaScript
- Chart.js

## Repository Structure

```text
SmartVent/
├── firmware/
│   ├── include/
│   │   └── secrets.example.h
│   ├── src/
│   │   └── main.cpp
│   ├── platformio.ini
│   ├── .gitignore
│   └── README.md
├── index.html
└── README.md
```

## Firmware Setup

Refer to [`firmware/README.md`](firmware/README.md) for firmware configuration and build instructions.

## Web Dashboard

The web dashboard provides real-time monitoring, fan control, diagnostics, and event history.
