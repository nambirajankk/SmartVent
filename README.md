# SmartVent

### Humidity-Responsive Smart Ventilation with RPM-Based Mechanical Fault Detection

SmartVent is an ESP8266-based intelligent ventilation system that automatically regulates fan speed according to ambient humidity. It also monitors electrical current and fan RPM to detect potential mechanical abnormalities.

## Features

- **Automatic Ventilation:** Adjusts fan speed based on real-time humidity.
- **Manual Control:** Provides fan control through a web dashboard.
- **RPM Monitoring:** Measures fan speed using tachometer feedback.
- **Mechanical Fault Detection:** Identifies potential fan blockage using RPM and current measurements.
- **Current Monitoring:** Tracks fan current using an ACS712 sensor.
- **Cloud Connectivity:** Integrates with Firebase Realtime Database.
- **Fault Handling:** Provides fallback operation during sensor faults.

## System Overview
### System Architecture

![SmartVent System Architecture](assets/diagrams/smartvent-system-architecture.png)

SmartVent consists of three main subsystems:

1. **Hardware:** ESP8266, DHT22, ACS712, DC fan and tachometer feedback.
2. **Firmware:** Sensor acquisition, PWM fan control, RPM monitoring, fault detection and cloud communication.
3. **Web Dashboard:** Real-time monitoring, manual control, diagnostics, energy information and event history.

For more details, see [System Architecture](docs/system-architecture.md).

## Hardware Components

| Component | Function |
|---|---|
| ESP8266 NodeMCU | Main controller |
| DHT22 | Temperature and humidity sensing |
| ACS712 5A | Current measurement |
| 12V DC fan | Ventilation |
| Tachometer | RPM feedback |
| DC-DC converter | Power regulation |

## Technologies Used

- **Embedded:** Arduino Framework, PlatformIO, ESP8266
- **Cloud:** Firebase Realtime Database
- **Frontend:** HTML, CSS, JavaScript
- **Visualization:** Chart.js

## Repository Structure

```text
SmartVent/
├── assets/
│   ├── css/
│   │   └── style.css
│   ├── diagrams/
│   │   └── smartvent-system-architecture.png
│   ├── images/
│   │   ├── Complete SmartVent prototype.jpeg
│   │   ├── SmartVent Dashboard.png
│   │   └── README.md
│   └── js/
│       └── app.js
├── docs/
│   └── system-architecture.md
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

The ESP8266 firmware and configuration instructions are available in the [`firmware`](firmware/) directory.

Refer to the [Firmware README](firmware/README.md) for setup and build instructions.

## Web Dashboard

The SmartVent web dashboard provides:

- Real-time environmental and electrical monitoring.
- Automatic and manual fan control.
- Fan diagnosis and fault notifications.
- Energy monitoring and event history.

The dashboard is available through GitHub Pages.

