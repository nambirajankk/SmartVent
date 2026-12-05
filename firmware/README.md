# SmartVent Firmware

This directory contains the embedded firmware for **SmartVent**, a humidity-responsive smart ventilation system with RPM-based mechanical fault detection.

## Hardware Platform

- **Microcontroller:** ESP8266 (NodeMCU)
- **Temperature and Humidity Sensor:** DHT22
- **Current Sensor:** ACS712 (5A)
- **Fan:** 12V DC exhaust fan with tachometer feedback
- **Cloud Platform:** Firebase Realtime Database

## Development Environment

- Visual Studio Code
- PlatformIO IDE
- Arduino framework for ESP8266

## Project Structure

```text
firmware/
├── include/
│   └── secrets.example.h
├── src/
│   └── main.cpp
├── platformio.ini
└── README.md
```

## Features

- Automatic fan-speed control based on humidity.
- Manual fan-speed control through the web dashboard.
- Real-time fan RPM monitoring.
- Current monitoring using the ACS712 sensor.
- Mechanical blockage and abnormal fan-operation detection.
- Firebase integration for remote monitoring and control.
- Sensor-fault handling with timed-ventilation fallback.

## Configuration

The firmware requires Wi-Fi and Firebase Authentication credentials.

1. Copy `include/secrets.example.h` to `include/secrets.h`.
2. Enter your own configuration values in `secrets.h`.
3. Build and upload the firmware using PlatformIO.

**Important:** `secrets.h` contains private credentials and must not be committed to the repository.

## Build and Upload

Open the `firmware` directory in VS Code with PlatformIO installed.

Build the project and upload it to the ESP8266 using the PlatformIO controls.

## Note

This firmware is part of the SmartVent project. Refer to the main repository README for the overall system architecture and project documentation.
