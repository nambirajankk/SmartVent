# SmartVent — System Architecture

## Overview

SmartVent is an intelligent ventilation system built around an ESP8266 microcontroller. It combines environmental sensing, fan-speed control, electrical current monitoring, RPM measurement, and cloud connectivity.

## Main Subsystems

### 1. Environmental Monitoring
- DHT22 measures ambient temperature and relative humidity.
- Sensor readings are periodically processed by the ESP8266.

### 2. Fan Control
- The ESP8266 generates a PWM signal to control fan speed.
- Automatic mode adjusts fan speed according to humidity.
- Manual mode allows users to set fan speed through the dashboard.

### 3. Mechanical Fault Detection
- A tachometer provides fan RPM feedback.
- An ACS712 sensor measures fan current.
- RPM and current measurements are evaluated to identify potential mechanical blockage or abnormal operation.

### 4. Cloud Connectivity
- The ESP8266 communicates with Firebase Realtime Database over Wi-Fi.
- Sensor readings, fan status, diagnostics, and events are made available to the web dashboard.

### 5. Web Dashboard
- Displays real-time temperature, humidity, current, RPM, and fan speed.
- Provides automatic and manual operating modes.
- Displays diagnostic information and event history.

## Data Flow

1. Sensors collect environmental and electrical measurements.
2. The ESP8266 processes the readings.
3. The controller determines the appropriate fan speed.
4. RPM and current measurements are evaluated for abnormal fan operation.
5. Data and system status are synchronized with Firebase.
6. The web dashboard displays the available information and provides user controls.
