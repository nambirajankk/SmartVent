#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <DHT.h>
#include <EEPROM.h>
#include "secrets.h"

#ifndef IRAM_ATTR
#define IRAM_ATTR ICACHE_RAM_ATTR
#endif

#ifndef USE_AUTH
#define USE_AUTH 0
#endif

// ---------- Pins ----------
#define DHT_PIN D5
#define DHT_TYPE DHT22
#define FAN_PWM_PIN D6
#define TACH_PIN D7
#define ACS_PIN A0

// ---------- Fan / tach ----------
#define PWM_FREQUENCY 25000
#define PWM_RANGE 100
#define PULSES_PER_REV 3
#define MAX_VALID_RPM 2600
#define MIN_PULSE_US 4000UL

// ---------- ACS712 ----------
#define CALIBRATED_CURRENT_A 0.220f
#define CALIBRATED_ADC_DIFF 14.997f
const float CURRENT_MA_PER_COUNT =
    (CALIBRATED_CURRENT_A * 1000.0f) / CALIBRATED_ADC_DIFF;
#define ADC_SAMPLES 2000
#define ADC_SPACING_US 500UL
#define ZERO_SETTLE_MS 3000UL

// Default is used only if startup zero calibration fails.
#define DEFAULT_ZERO_ADC 834.179f

// ---------- Current diagnosis ----------
#define MILD_PCT 6.0f
#define SEVERE_PCT 12.0f
#define SETTLE_MS 20000UL
#define SEVERE_HOLD_MS 30000UL
#define CLEAR_HOLD_MS 10000UL
#define AVG_TAU_S 30.0f

// ---------- Mechanical blockage detection ----------
#define BLOCKAGE_MIN_PWM 40
#define BLOCKAGE_RPM_RATIO 0.80f
#define BLOCKAGE_CURRENT_RATIO 1.15f
#define BLOCKAGE_STALL_RATIO 0.25f
#define BLOCKAGE_STALL_CURRENT_RATIO 1.00f
#define BLOCKAGE_CONFIRM_MS 5000UL
#define BLOCKAGE_STALL_CONFIRM_MS 2000UL
#define BLOCKAGE_RECOVERY_MS 12000UL
#define BLOCKAGE_RECOVERY_RPM 0.85f
#define BLOCKAGE_RECOVERY_CURRENT 1.08f
#define BLOCKAGE_CURRENT_TAU_S 1.5f
#define CURRENT_LOW_RATIO 0.80f
#define TACH_TIMEOUT_US 500000UL

#define WIFI_RETRY_INTERVAL_MS 30000UL

DHT dht(DHT_PIN, DHT_TYPE);
WiFiClientSecure secureClient;
HTTPClient http;

// ---------- Fan state ----------
String fanMode = "AUTO";
int targetPwm = 0;
int fanSpeed = 0;

// While true, the fan is forced OFF regardless of web/auto commands.
// Starts TRUE so the fan can never spin during the startup zero measurement.
bool fanInhibit = true;

float temperature = NAN;
float humidity = NAN;
float current_mA = 0;
float energy_Wh = 0;
bool sensorFault = false;

// ---------- Current measurement state ----------
float zeroCounts = DEFAULT_ZERO_ADC;
float lastCounts = 0;
uint32_t adcSum = 0;
uint32_t lastAdcUs = 0;
uint16_t adcN = 0;
float adcAvg = 0;
bool adcReady = false;

void saveCal();
void setFanSpeed(int speed);
void updateFanControl();

float baseline_mA[11] = {0};
float baselineRPM[11] = {0};

enum Level
{
  L_NONE,
  L_OK,
  L_MILD,
  L_SEVERE
};

Level diagLevel = L_NONE;
Level prevDiagLevel = L_NONE;

float devPct = NAN;
float avg_mA = 0;

int lastIdx = -1;

uint32_t levelSinceMs = 0;
uint32_t lastAvgMs = 0;
uint32_t sevStart = 0;
uint32_t clrStart = 0;
uint32_t prevEnergyMs = 0;

bool sevTimer = false;
bool clrTimer = false;

// ---------- Blockage state ----------
enum BlockageType
{
  B_NONE,
  B_MECHANICAL,
  B_FAN_FAILURE,
  B_OBSTRUCTION
};

BlockageType blockageType = B_NONE;
BlockageType candidateType = B_NONE;
BlockageType previousBlockageType = B_NONE;

uint32_t candidateSinceMs = 0;
uint32_t blockageClearSinceMs = 0;

float rpmDevPct = NAN;
float currentDevPct = NAN;

bool blockageClearTimer = false;

float blockageCurrentFiltered = 0;
bool blockageCurrentReady = false;
uint32_t lastBlockageFilterMs = 0;

float rpmSamples[3] = {0};
float blockageRpmFiltered = NAN;
uint8_t rpmSampleIndex = 0;
uint8_t rpmSampleCount = 0;

int blockageLastIdx = -1;

// ---------- Tachometer ----------
volatile uint32_t tPrev = 0;
volatile uint32_t tFirst = 0;
volatile uint32_t tLast = 0;

volatile uint16_t pCnt = 0;
volatile uint16_t gCnt = 0;
volatile uint32_t tPeriodUs = 0;

float rpm_now = NAN;
bool tachValid = false;
uint16_t lastGlitches = 0;

// ---------- Timers ----------
uint32_t lastDHT = 0;
uint32_t lastControl = 0;
uint32_t lastFirebase = 0;
uint32_t lastHistory = 0;
uint32_t lastWifiTry = 0;

String previousFanState = "IDLE";

// ---------- Firebase authentication ----------
String idToken;
bool haveToken = false;
uint32_t tokenMs = 0;

// ==================================================
// Firebase REST
// ==================================================

bool signIn()
{
#if USE_AUTH

  String url = String("https://identitytoolkit.googleapis.com/v1/accounts:signInWithPassword?key=") + FIREBASE_API_KEY;

  if (!http.begin(secureClient, url))
  {
    Serial.println("[Firebase] Sign-in HTTP begin failed");
    return false;
  }

  http.addHeader("Content-Type", "application/json");

  String body = String("{\"email\":\"") + ESP_EMAIL +
                "\",\"password\":\"" + ESP_PASSWORD +
                "\",\"returnSecureToken\":true}";

  int code = http.POST(body);

  String resp = http.getString();

  if (code != 200)
  {
    Serial.printf("[Firebase] Sign-in failed: HTTP %d\n", code);
    Serial.println(resp);
    http.end();
    return false;
  }

  http.end();

  StaticJsonDocument<64> filter;
  filter["idToken"] = true;

  DynamicJsonDocument doc(2048);

  if (deserializeJson(doc, resp, DeserializationOption::Filter(filter)))
  {
    Serial.println("[Firebase] Token parsing failed");
    return false;
  }

  idToken = doc["idToken"].as<String>();

  return idToken.length() > 20;

#else

  return true;

#endif
}

bool ensureToken()
{
#if USE_AUTH

  if (!haveToken || millis() - tokenMs > 45UL * 60UL * 1000UL)
  {
    haveToken = signIn();

    if (haveToken)
    {
      tokenMs = millis();
    }
  }

  return haveToken;

#else

  return true;

#endif
}

String firebaseURL(const String &path)
{
  String u = String(FIREBASE_DB_URL) + "/SmartVent";

  if (path.length())
  {
    u += "/" + path;
  }

  u += ".json";

#if USE_AUTH
  u += "?auth=" + idToken;
#endif

  return u;
}

void switchToAutoOffline()
{

  if (fanMode != "AUTO")
  {
    Serial.println("[SmartVent] Firebase unavailable!");
    Serial.println("[SmartVent] Switching to AUTO mode.");
  }

  fanMode = "AUTO";
  targetPwm = 0;

  if (isnan(humidity))
  {
    setFanSpeed(0);
  }
  else
  {
    updateFanControl();
  }
}

int firebaseRequest(
    const char *method,
    const String &path,
    const String &payload,
    String *body = nullptr)
{
  if (WiFi.status() != WL_CONNECTED)
  {
    Serial.println("[Firebase] Wi-Fi disconnected");
    switchToAutoOffline();
    return -1;
  }

  if (!ensureToken())
  {
    Serial.println("[Firebase] Authentication failed");
    switchToAutoOffline();
    return -2;
  }

  String url = firebaseURL(path);

  if (!http.begin(secureClient, url))
  {
    Serial.println("[Firebase] HTTP begin failed");
    switchToAutoOffline();
    return -3;
  }

  http.addHeader("Content-Type", "application/json");

  int code = http.sendRequest(method, payload);
  if (code < 200 || code >= 300)
  {
    switchToAutoOffline();
  }
  String response = http.getString();

  Serial.printf(
      "[Firebase] %s /%s -> HTTP %d\n",
      method,
      path.c_str(),
      code);

  if (code > 0 && response.length())
  {
    Serial.println(response);
  }
  else if (code < 0)
  {
    Serial.println(http.errorToString(code));
  }

  if (body != nullptr)
  {
    *body = response;
  }

  http.end();

  if (code == 401)
  {
    haveToken = false;
  }

  return code;
}
void uploadCalibration()
{
  DynamicJsonDocument doc(1024);

  JsonObject current = doc.createNestedObject("clean_mA");
  JsonObject rpm = doc.createNestedObject("clean_RPM");

  for (int i = 1; i <= 10; i++)
  {
    String key = String(i * 10);

    current[key] = baseline_mA[i];
    rpm[key] = baselineRPM[i];
  }

  String payload;
  serializeJson(doc, payload);

  int code = firebaseRequest(
      "PATCH",
      "cal",
      payload);

  if (code == 200)
  {
    Serial.println("[Firebase] All 10 current and RPM baselines uploaded.");
  }
  else
  {
    Serial.printf(
        "[Firebase] Calibration upload failed. HTTP code: %d\n",
        code);
  }
}

bool firebaseReadCalibration()
{
  String resp;

  int code = firebaseRequest(
      "GET",
      "cal/clean_mA",
      "",
      &resp);

  if (code != 200)
  {
    Serial.printf(
        "[Firebase] Calibration download failed: HTTP %d\n",
        code);
    return false;
  }

  DynamicJsonDocument doc(2048);

  if (deserializeJson(doc, resp))
  {
    Serial.println("[Firebase] Calibration JSON parsing failed");
    return false;
  }

  int loaded = 0;

  for (int i = 1; i <= 10; i++)
  {
    String key = String(i * 10);

    if (doc[key].is<float>() || doc[key].is<double>() ||
        doc[key].is<int>())
    {

      float value = doc[key].as<float>();

      if (isfinite(value) && value >= 20.0f && value <= 1000.0f)
      {
        baseline_mA[i] = value;
        loaded++;

        Serial.printf(
            "[Firebase] %d%% baseline = %.2f mA\n",
            i * 10,
            value);
      }
      else
      {
        baseline_mA[i] = 0;
      }
    }
    else
    {
      baseline_mA[i] = 0;
    }
  }

  Serial.printf(
      "[Firebase] Loaded %d of 10 current baselines.\n",
      loaded);

  return loaded > 0;
}

bool firebaseReadRpmCalibration()
{
  String resp;

  int code = firebaseRequest("GET", "cal/clean_RPM", "", &resp);

  if (code != 200)
  {
    Serial.printf("[Firebase] RPM calibration download failed: HTTP %d\n", code);
    return false;
  }

  DynamicJsonDocument doc(2048);

  if (deserializeJson(doc, resp))
  {
    Serial.println("[Firebase] RPM calibration JSON parsing failed");
    return false;
  }

  int loaded = 0;

  for (int i = 1; i <= 10; i++)
  {
    String key = String(i * 10);
    float value = doc[key] | 0.0f;

    if (isfinite(value) && value >= 100.0f && value <= MAX_VALID_RPM)
    {
      baselineRPM[i] = value;
      loaded++;
    }
    else
    {
      baselineRPM[i] = 0;
    }
  }

  Serial.printf("[Firebase] Loaded %d of 10 RPM baselines.\n", loaded);

  return loaded > 0;
}

bool firebaseReadControl()
{

  String resp;

  if (firebaseRequest("GET", "control", "", &resp) != 200)
  {
    switchToAutoOffline();
    return false;
  }

  DynamicJsonDocument doc(512);

  if (deserializeJson(doc, resp))
  {
    Serial.println("[Firebase] Control JSON parsing failed");
    switchToAutoOffline();
    return false;
  }

  const char *m = doc["mode"] | "AUTO";

  fanMode = String(m);

  targetPwm = constrain(
      (int)(doc["targetPwm"] | 0),
      0,
      100);

  Serial.printf(
      "[Firebase] Connected. Mode: %s | PWM: %d\n",
      fanMode.c_str(),
      targetPwm);

  return true;
}

// ==================================================
// Wi-Fi
// ==================================================

void connectWiFi()
{
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("Connecting to Wi-Fi");

  uint32_t t0 = millis();

  while (
      WiFi.status() != WL_CONNECTED &&
      millis() - t0 < 20000)
  {
    delay(500);
    Serial.print(".");
  }

  Serial.println();

  if (WiFi.status() == WL_CONNECTED)
  {
    Serial.print("Connected. IP: ");
    Serial.println(WiFi.localIP());
  }
  else
  {
    Serial.println("Wi-Fi not connected. Fan control continues offline.");
  }
}

// ==================================================
// ACS712 current (calibrated linear method)
// ==================================================

float countsToMa(float counts)
{
  float adcDifference = counts - zeroCounts;
  float mA = fabsf(adcDifference) * CURRENT_MA_PER_COUNT;
  return mA;
}

void resetAdcWindow()
{
  adcSum = 0;
  adcN = 0;
  adcReady = false;
  lastAdcUs = micros();
}

float adcAverageBlocking()
{ // used only by calibration, about 1.2 s
  uint32_t s = 0;

  for (int i = 0; i < ADC_SAMPLES; i++)
  {
    s += analogRead(ACS_PIN);
    delayMicroseconds(ADC_SPACING_US);

    if ((i & 63) == 63)
    {
      yield();
    }
  }

  return s / (float)ADC_SAMPLES;
}

void sampleADC()
{ // called on every pass of loop()
  uint32_t n = micros();

  if ((uint32_t)(n - lastAdcUs) < ADC_SPACING_US)
  {
    return;
  }

  lastAdcUs = n;

  adcSum += analogRead(ACS_PIN);

  if (++adcN >= ADC_SAMPLES)
  {
    adcAvg = adcSum / (float)ADC_SAMPLES;
    adcSum = 0;
    adcN = 0;
    adcReady = true;
  }
}

float readCurrentBlocking_mA()
{ // used by baseline calibration
  lastCounts = adcAverageBlocking();

  return countsToMa(lastCounts);
}

// Measures the ACS712 zero-current reference.
// Does not save anything to EEPROM.
bool measureZero()
{

  float z1 = adcAverageBlocking();
  float z2 = adcAverageBlocking();
  float z3 = adcAverageBlocking();

  float z = (z1 + z2 + z3) / 3.0f;

  if (z < 700 || z > 980)
  {
    Serial.printf(
        "Zero calibration FAILED: %.2f ADC counts\n",
        z);

    return false;
  }

  zeroCounts = z;

  float centerVoltage = zeroCounts * 3.3f / 1023.0f;

  Serial.println("\n--- ACS712 ZERO CALIBRATION ---");

  Serial.printf("ADC Reading  : %.2f\n", zeroCounts);
  Serial.printf("Center Voltage: %.3f V\n", centerVoltage);

  Serial.println("--------------------------------");

  return true;
}

// Manual zero calibration using serial command 'z'.
void calibrateZero()
{

  Serial.println("\nManual zero calibration started.");

  fanInhibit = true;
  setFanSpeed(0);

  Serial.println("Fan forced OFF.");
  Serial.println("Waiting for ACS712 stabilization...");

  delay(ZERO_SETTLE_MS);

  if (measureZero())
  {

    Serial.println("New zero reference successfully applied.");
  }
  else
  {

    Serial.println("Calibration failed. Previous zero reference retained.");
  }

  fanInhibit = false;

  updateFanControl();

  resetAdcWindow();
}

void updateCurrent()
{ // runs when a 2000-sample window is ready
  lastCounts = adcAvg;
  current_mA = countsToMa(adcAvg);

  uint32_t now = millis();

  if (prevEnergyMs)
  {
    float h = (now - prevEnergyMs) / 3600000.0f;

    float mA = current_mA < 10.0f ? 0.0f : current_mA;

    energy_Wh += 12.0f * (mA / 1000.0f) * h;
  }

  prevEnergyMs = now;
}

// ==================================================
// Tachometer
// ==================================================

void IRAM_ATTR onTach()
{
  uint32_t n = micros();

  if ((n - tPrev) < MIN_PULSE_US)
  {
    gCnt++;
    return;
  }

  if (tPrev != 0)
  {
    tPeriodUs = n - tPrev;
  }

  tPrev = n;

  if (pCnt == 0)
  {
    tFirst = n;
  }

  tLast = n;
  pCnt++;
}

void updateTach()
{
  noInterrupts();

  uint32_t lastPulse = tPrev;
  uint32_t period = tPeriodUs;

  uint16_t c = pCnt;
  uint16_t g = gCnt;

  pCnt = 0;
  gCnt = 0;

  interrupts();

  lastGlitches = g;

  if (g > 5 && g > 2 * c)
  {
    tachValid = false;
    rpm_now = NAN;
    return;
  }

  if (lastPulse == 0)
  {
    rpm_now = 0;
    tachValid = true;
    return;
  }

  uint32_t pulseAge = micros() - lastPulse;

  if (pulseAge > TACH_TIMEOUT_US)
  {
    rpm_now = 0;
    tachValid = true;
    return;
  }

  if (period == 0)
  {
    tachValid = false;
    rpm_now = NAN;
    return;
  }

  float r = 60000000.0f /
            ((float)PULSES_PER_REV * period);

  if (isfinite(r) && r > 0 && r <= MAX_VALID_RPM)
  {
    rpm_now = r;
    tachValid = true;
  }
  else
  {
    rpm_now = NAN;
    tachValid = false;
  }
}

// ==================================================
// DHT22
// ==================================================

void updateDHT()
{
  float h = dht.readHumidity();
  float t = dht.readTemperature();

  if (isnan(h) || isnan(t))
  {
    sensorFault = true;
    return;
  }

  humidity = h;
  temperature = t;
  sensorFault = false;
}

// ==================================================
// Fan control
// ==================================================

void setFanSpeed(int speed)
{
  if (fanInhibit)
  {
    speed = 0; // hard lock: no spinning while zeroing
  }

  fanSpeed = constrain(speed, 0, 100);

  analogWrite(FAN_PWM_PIN, fanSpeed);
}

void automaticControl()
{

  if (isnan(humidity))
  {
    return;
  }

  if (humidity <= 62)
  {
    setFanSpeed(0);
  }
  else if (humidity < 70)
  {
    setFanSpeed(40);
  }
  else if (humidity < 75)
  {
    setFanSpeed(70);
  }
  else
  {
    setFanSpeed(100);
  }
}

void updateFanControl()
{
  if (fanMode == "MANUAL")
  {
    setFanSpeed(targetPwm);
  }
  else
  {
    automaticControl();
  }
}

// ==================================================
// Calibration storage (zero + clean-fan baselines)
// ==================================================

struct CalData
{
  uint32_t magic;
  float baseCurrent[11];
  float baseRPM[11];
};

#define CAL_MAGIC 0x534D5634

void saveCal()
{

  CalData c;

  c.magic = CAL_MAGIC;

  for (int i = 0; i < 11; i++)
  {
    c.baseCurrent[i] = baseline_mA[i];
    c.baseRPM[i] = baselineRPM[i];
  }

  EEPROM.put(0, c);
  EEPROM.commit();

  Serial.println("Current and RPM baselines saved to EEPROM.");
}

void loadCal()
{

  CalData c;

  EEPROM.get(0, c);

  if (c.magic == CAL_MAGIC)
  {

    for (int i = 0; i < 11; i++)
    {
      baseline_mA[i] = c.baseCurrent[i];
      baselineRPM[i] = c.baseRPM[i];
    }

    Serial.println("Saved current and RPM baselines loaded.");
  }
  else
  {

    Serial.println("No valid baseline calibration found.");
  }
}

// ==================================================
// Diagnosis helpers
// ==================================================

int speedIdx(int speed)
{
  if (speed >= 10 && speed <= 100 && speed % 10 == 0)
  {
    return speed / 10;
  }

  return 0;
}

const char *levelStr(Level l)
{
  return l == L_OK ? "OK" : l == L_MILD ? "MILD"
                        : l == L_SEVERE ? "SEVERE"
                                        : nullptr;
}

const char *blockageStr(BlockageType b)
{
  switch (b)
  {
  case B_MECHANICAL:
    return "MECHANICAL_BLOCKAGE";

  case B_FAN_FAILURE:
    return "FAN_FAILURE";

  case B_OBSTRUCTION:
    return "POSSIBLE_OBSTRUCTION";

  default:
    return "NORMAL";
  }
}

// ==================================================
// Clean fan baseline calibration
// ==================================================

void calibrateBaseline()
{
  Serial.println();
  Serial.println("BASELINE CALIBRATION");
  Serial.println("Keep the grille CLEAN and fan 12V ON.");
  Serial.println("Calibrating 10 PWM levels. Please wait.");

  for (int i = 1; i <= 10; i++)
  {
    int speed = i * 10;

    setFanSpeed(speed);

    Serial.printf(
        "%d%%: settling for 20 seconds...\n",
        speed);

    delay(20000);

    float currentSum = 0;
    float rpmSum = 0;
    int rpmSamples = 0;

    for (int s = 0; s < 30; s++)
    {
      currentSum += readCurrentBlocking_mA();

      updateTach();

      if (tachValid && rpm_now > 100)
      {
        rpmSum += rpm_now;
        rpmSamples++;
      }
    }

    baseline_mA[i] = currentSum / 30.0f;

    if (rpmSamples >= 20)
    {
      baselineRPM[i] = rpmSum / rpmSamples;
    }
    else
    {
      baselineRPM[i] = 0;
    }

    Serial.printf(
        "%d%%: Current = %.1f mA | RPM = %.0f | RPM samples = %d\n",
        speed,
        baseline_mA[i],
        baselineRPM[i],
        rpmSamples);
  }

  setFanSpeed(0);

  saveCal();
  uploadCalibration();

  lastIdx = -1;
  diagLevel = L_NONE;
  blockageType = B_NONE;
  candidateType = B_NONE;

  resetAdcWindow();

  Serial.println("Baseline calibration completed.");
}

// ==================================================
// Current deviation diagnosis
// ==================================================

void updateDiagnosis()
{
  uint32_t now = millis();

  float dt = (now - lastAvgMs) / 1000.0f;
  lastAvgMs = now;

  int idx = speedIdx(fanSpeed);

  if (idx != lastIdx)
  {
    lastIdx = idx;
    levelSinceMs = now;
    avg_mA = current_mA;

    sevTimer = false;
    clrTimer = false;
  }

  if (idx == 0 || baseline_mA[idx] < 20.0f)
  {
    diagLevel = L_NONE;
    devPct = NAN;
    return;
  }

  if ((now - levelSinceMs) < SETTLE_MS)
  {
    avg_mA = current_mA;
    diagLevel = L_NONE;
    devPct = NAN;
    return;
  }

  avg_mA += (current_mA - avg_mA) *
            (1.0f - expf(-dt / AVG_TAU_S));

  devPct = (avg_mA - baseline_mA[idx]) /
           baseline_mA[idx] * 100.0f;

  float ad = fabsf(devPct);

  if (diagLevel != L_SEVERE)
  {
    if (ad >= SEVERE_PCT)
    {
      if (!sevTimer)
      {
        sevTimer = true;
        sevStart = now;
      }

      if (now - sevStart >= SEVERE_HOLD_MS)
      {
        diagLevel = L_SEVERE;
        sevTimer = false;
        clrTimer = false;
      }
      else
      {
        diagLevel = L_MILD;
      }
    }
    else
    {
      sevTimer = false;
      diagLevel = ad >= MILD_PCT ? L_MILD : L_OK;
    }
  }
  else
  {
    if (ad < SEVERE_PCT - 3.0f)
    {
      if (!clrTimer)
      {
        clrTimer = true;
        clrStart = now;
      }

      if (now - clrStart >= CLEAR_HOLD_MS)
      {
        diagLevel = ad >= MILD_PCT ? L_MILD : L_OK;
        clrTimer = false;
      }
    }
    else
    {
      clrTimer = false;
    }
  }
}

// ==================================================
// Blockage detection using current + RPM
// ==================================================

void updateBlockageDetection()
{
  uint32_t now = millis();
  int idx = speedIdx(fanSpeed);

  rpmDevPct = NAN;
  currentDevPct = NAN;

  // Reset filters when the PWM level changes.
  if (idx != blockageLastIdx)
  {
    blockageLastIdx = idx;

    blockageCurrentFiltered = current_mA;
    blockageCurrentReady = isfinite(current_mA);

    lastBlockageFilterMs = now;

    rpmSampleIndex = 0;
    rpmSampleCount = 0;
    blockageRpmFiltered = NAN;

    candidateType = B_NONE;
    blockageClearTimer = false;
  }

  // Blockage detection is disabled below 40% PWM.
  if (fanSpeed < BLOCKAGE_MIN_PWM ||
      idx == 0)
  {
    candidateType = B_NONE;
    blockageClearTimer = false;
    return;
  }

  // Wait for the fan to stabilize after a speed change.
  if (now - levelSinceMs < SETTLE_MS)
  {
    candidateType = B_NONE;
    blockageClearTimer = false;
    return;
  }

  // Validate clean baseline values.
  if (baseline_mA[idx] < 20.0f ||
      baselineRPM[idx] < 300.0f)
  {
    candidateType = B_NONE;
    blockageClearTimer = false;
    return;
  }

  // Current low-pass filter (approximately 1.5 seconds).
  float dt = (now - lastBlockageFilterMs) / 1000.0f;
  lastBlockageFilterMs = now;

  if (!isfinite(current_mA))
  {
    candidateType = B_NONE;
    return;
  }

  if (!blockageCurrentReady)
  {
    blockageCurrentFiltered = current_mA;
    blockageCurrentReady = true;
  }
  else
  {
    float alpha = 1.0f -
                  expf(-dt / BLOCKAGE_CURRENT_TAU_S);

    blockageCurrentFiltered +=
        (current_mA - blockageCurrentFiltered) * alpha;
  }

  // Invalid RPM readings must not clear a confirmed fault.
  if (!tachValid || !isfinite(rpm_now))
  {
    candidateType = B_NONE;
    return;
  }

  // Three-reading moving average for RPM.
  rpmSamples[rpmSampleIndex] = rpm_now;

  rpmSampleIndex = (rpmSampleIndex + 1) % 3;

  if (rpmSampleCount < 3)
  {
    rpmSampleCount++;
  }

  float rpmSum = 0;

  for (int i = 0; i < rpmSampleCount; i++)
  {
    rpmSum += rpmSamples[i];
  }

  blockageRpmFiltered = rpmSum / rpmSampleCount;

  // Require three valid RPM readings before diagnosis.
  if (rpmSampleCount < 3)
  {
    candidateType = B_NONE;
    return;
  }

  float rpmRatio =
      blockageRpmFiltered / baselineRPM[idx];

  float currentRatio =
      blockageCurrentFiltered / baseline_mA[idx];

  rpmDevPct = (rpmRatio - 1.0f) * 100.0f;

  currentDevPct =
      (currentRatio - 1.0f) * 100.0f;

  BlockageType detected = B_NONE;

  // Severe slowdown or near-stall.
  if (rpmRatio < BLOCKAGE_STALL_RATIO)
  {
    if (currentRatio >= CURRENT_LOW_RATIO)
    {
      detected = B_MECHANICAL; // stalled but still drawing current
    }
    else
    {
      detected = B_FAN_FAILURE; // stalled and drawing very little
    }
  }

  // Normal mechanical obstruction signature:
  // RPM decreases while current increases.
  else if (rpmRatio < BLOCKAGE_RPM_RATIO &&
           currentRatio >= BLOCKAGE_CURRENT_RATIO)
  {
    detected = B_MECHANICAL;
  }

  // Confirm a suspected fault.
  if (detected != B_NONE)
  {
    blockageClearTimer = false;

    if (detected != candidateType)
    {
      candidateType = detected;
      candidateSinceMs = now;
    }

    uint32_t requiredHold =
        rpmRatio < BLOCKAGE_STALL_RATIO
            ? BLOCKAGE_STALL_CONFIRM_MS
            : BLOCKAGE_CONFIRM_MS;

    if (now - candidateSinceMs >= requiredHold)
    {
      blockageType = detected;
    }
  }
  else
  {
    candidateType = B_NONE;

    // Clear a confirmed fault only after stable recovery.
    if (blockageType != B_NONE)
    {
      bool recovered =
          rpmRatio > BLOCKAGE_RECOVERY_RPM &&
          currentRatio < BLOCKAGE_RECOVERY_CURRENT;

      if (recovered)
      {
        if (!blockageClearTimer)
        {
          blockageClearTimer = true;
          blockageClearSinceMs = now;
        }

        if (now - blockageClearSinceMs >= BLOCKAGE_RECOVERY_MS)
        {
          blockageType = B_NONE;
          blockageClearTimer = false;
        }
      }
      else
      {
        blockageClearTimer = false;
      }
    }
  }
}
// ==================================================
// Firebase live upload
// ==================================================

void uploadLive()
{
  DynamicJsonDocument doc(1536);

  JsonObject s = doc.createNestedObject("sensors");

  if (isnan(temperature))
  {
    s["temperature"] = nullptr;
  }
  else
  {
    s["temperature"] = temperature;
  }

  if (isnan(humidity))
  {
    s["humidity"] = nullptr;
  }
  else
  {
    s["humidity"] = humidity;
  }

  s["current_mA"] = current_mA;

  if (tachValid && !isnan(rpm_now))
  {
    s["rpm"] = rpm_now;
  }
  else
  {
    s["rpm"] = nullptr;
  }

  s["energy_Wh"] = energy_Wh;

  JsonObject f = doc.createNestedObject("fan");

  f["state"] = fanSpeed > 0 ? "RUN" : "IDLE";
  f["pwm"] = fanSpeed;
  f["running"] = fanSpeed > 0;

  JsonObject d = doc.createNestedObject("diag");

  const char *lv = levelStr(diagLevel);

  d["level"] = lv ? lv : "CALIBRATING";

  if (isnan(devPct))
  {
    d["devPct"] = "N/A";
  }
  else
  {
    d["devPct"] = devPct;
  }

  d["fault"] = sensorFault;

  JsonObject b = doc.createNestedObject("blockage");

  b["detected"] = blockageType != B_NONE;

  b["status"] = blockageType == B_NONE
                    ? "NORMAL"
                    : "WARNING";

  b["type"] = blockageStr(blockageType);

  if (isnan(rpmDevPct))
  {
    b["rpmDevPct"] = nullptr;
  }
  else
  {
    b["rpmDevPct"] = rpmDevPct;
  }

  if (isnan(currentDevPct))
  {
    b["currentDevPct"] = nullptr;
  }
  else
  {
    b["currentDevPct"] = currentDevPct;
  }

  String payload;

  serializeJson(doc, payload);

  firebaseRequest("PATCH", "", payload);
}

// ==================================================
// Firebase history
// ==================================================

void uploadHistory()
{
  DynamicJsonDocument doc(512);

  doc["ts"][".sv"] = "timestamp";

  if (isnan(humidity))
  {
    doc["humidity"] = nullptr;
  }
  else
  {
    doc["humidity"] = humidity;
  }

  if (isnan(temperature))
  {
    doc["temperature"] = nullptr;
  }
  else
  {
    doc["temperature"] = temperature;
  }

  doc["current_mA"] = current_mA;

  if (tachValid && !isnan(rpm_now))
  {
    doc["rpm"] = rpm_now;
  }
  else
  {
    doc["rpm"] = nullptr;
  }

  doc["pwm"] = fanSpeed;
  doc["energy_Wh"] = energy_Wh;

  String payload;

  serializeJson(doc, payload);

  firebaseRequest("POST", "history", payload);
}

// ==================================================
// Firebase events
// ==================================================

void uploadEvent(
    const String &category,
    const String &severity,
    const String &message)
{
  DynamicJsonDocument doc(512);

  doc["ts"][".sv"] = "timestamp";
  doc["category"] = category;
  doc["severity"] = severity;
  doc["text"] = message;

  String payload;

  serializeJson(doc, payload);

  firebaseRequest("POST", "events", payload);
}

// ==================================================
// Serial commands
// ==================================================

void handleSerial()
{
  while (Serial.available())
  {
    char c = Serial.read();

    if (c == 'z')
    {
      calibrateZero();
    }

    if (c == 'c')
    {
      calibrateBaseline();
    }
  }
}

// ==================================================
// Serial status
// ==================================================

void printStatus()
{
  const char *lv = levelStr(diagLevel);

  Serial.printf(
      "PWM=%d | Current=%.1f mA | Counts=%.2f (zero %.2f) | Average=%.1f mA | Base=%.1f mA | Deviation=%.1f%% | Level=%s | RPM=",
      fanSpeed,
      current_mA,
      lastCounts,
      zeroCounts,
      avg_mA,
      baseline_mA[speedIdx(fanSpeed)],
      isnan(devPct) ? 0.0f : devPct,
      lv ? lv : "--");

  if (tachValid && !isnan(rpm_now))
  {
    Serial.printf("%.0f", rpm_now);
  }
  else
  {
    Serial.print("n/a");
  }

  Serial.printf(" | Glitches=%u\n", lastGlitches);

  Serial.printf(
      "BLOCKAGE=%s | RPM deviation=%.1f%% | Current deviation=%.1f%%\n",
      blockageStr(blockageType),
      isnan(rpmDevPct) ? 0.0f : rpmDevPct,
      isnan(currentDevPct) ? 0.0f : currentDevPct);
}

void printCalibrationDebug()
{
  Serial.println("\n--- FIREBASE CALIBRATION ---");

  for (int i = 1; i <= 10; i++)
  {
    Serial.printf(
        "%d%% | Baseline = %.2f mA | %.0f RPM\n",
        i * 10,
        baseline_mA[i],
        baselineRPM[i]);
  }
  Serial.println("----------------------------");
}
// ==================================================
// Setup
// ==================================================

void setup()
{

  // Force fan OFF immediately.
  pinMode(FAN_PWM_PIN, OUTPUT);

  analogWriteFreq(PWM_FREQUENCY);
  analogWriteRange(PWM_RANGE);

  fanInhibit = true;
  setFanSpeed(0);

  Serial.begin(115200);
  delay(500);

  EEPROM.begin(128);

  // Load only clean-fan current and RPM baselines.
  loadCal();

  Serial.println("\n================================");
  Serial.println("       SMARTVENT STARTUP");
  Serial.println("================================");

  Serial.println("Fan is LOCKED OFF.");
  Serial.println("Waiting 5 seconds for ACS712 stabilization...");

  delay(5000);

  // Fresh zero calibration at every ESP8266 startup.
  Serial.println("\nPerforming startup zero calibration...");

  if (measureZero())
  {

    Serial.println("Startup zero calibration SUCCESSFUL.");
  }
  else
  {

    Serial.println("Startup zero calibration FAILED.");
    Serial.printf(
        "Using default ADC reference: %.2f\n",
        zeroCounts);
  }

  // Allow fan operation only after zero calibration.
  fanInhibit = false;

  Serial.println("\nFan control unlocked.");

  pinMode(TACH_PIN, INPUT);

  attachInterrupt(
      digitalPinToInterrupt(TACH_PIN),
      onTach,
      FALLING);

  dht.begin();

  Serial.println("\nType z to recalibrate ACS712 zero reference.");

  secureClient.setInsecure();

  http.setReuse(true);

  connectWiFi();

  if (WiFi.status() == WL_CONNECTED)
  {

    firebaseReadCalibration();
    firebaseReadRpmCalibration();
  }

  printCalibrationDebug();

  uploadEvent(
      "system",
      "info",
      "SmartVent ESP8266 started");

  resetAdcWindow();

  Serial.println("\nSerial commands:");
  Serial.println("z = Recalibrate ACS712 zero reference");
  Serial.println("c = Clean fan current + RPM baseline calibration");
}

// ==================================================
// Main loop
// ==================================================

void loop()
{
  handleSerial();

  sampleADC();

  if (
      WiFi.status() != WL_CONNECTED &&
      millis() - lastWifiTry >= WIFI_RETRY_INTERVAL_MS)
  {

    lastWifiTry = millis();

    Serial.println("[WiFi] Connection lost. Reconnecting...");

    WiFi.reconnect();
  }

  if (millis() - lastDHT >= 2000)
  {
    lastDHT = millis();

    updateDHT();

    updateFanControl();
  }

  if (adcReady)
  {
    adcReady = false;

    updateCurrent();

    updateTach();

    updateDiagnosis();

    updateBlockageDetection();

    printStatus();

    // Current deviation events

    if (diagLevel != prevDiagLevel)
    {
      if (diagLevel == L_SEVERE)
      {
        uploadEvent(
            "diagnostics",
            "critical",
            "Severe current deviation from clean fan baseline (" +
                String(devPct, 1) + "%)");
      }
      else if (
          prevDiagLevel == L_SEVERE &&
          (diagLevel == L_OK || diagLevel == L_MILD))
      {
        uploadEvent(
            "diagnostics",
            "info",
            "Current deviation returned to normal");
      }

      prevDiagLevel = diagLevel;
    }

    // Blockage events

    if (blockageType != previousBlockageType)
    {
      if (blockageType != B_NONE)
      {
        uploadEvent(
            "blockage",
            "critical",
            String("Fan abnormal condition: ") +
                blockageStr(blockageType));
      }
      else if (previousBlockageType != B_NONE)
      {
        uploadEvent(
            "blockage",
            "info",
            "Fan abnormal condition cleared");
      }

      previousBlockageType = blockageType;
    }
  }

  if (millis() - lastControl >= 4000)
  {
    lastControl = millis();

    firebaseReadControl();

    updateFanControl();
  }

  if (millis() - lastFirebase >= 4000)
  {
    lastFirebase = millis();

    uploadLive();
  }

  if (millis() - lastHistory >= 30000)
  {
    lastHistory = millis();

    uploadHistory();
  }

  String currentState = fanSpeed > 0 ? "RUN" : "IDLE";

  if (currentState != previousFanState)
  {
    uploadEvent(
        "fan",
        "info",
        currentState == "RUN"
            ? "Fan started"
            : "Fan stopped");

    previousFanState = currentState;
  }

  yield();
}
