#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>   // Install: ArduinoJson by Benoit Blanchon

// ── WiFi ────────────────────────────────────────────────────
const char* WIFI_SSID     = "Joshua-2.4G";
const char* WIFI_PASSWORD = "joshua762002";

// ── Supabase ────────────────────────────────────────────────
const char* SUPABASE_URL  = "https://xyihdtagtxfscdvoeczk.supabase.co";
const char* SUPABASE_KEY  = "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJpc3MiOiJzdXBhYmFzZSIsInJlZiI6Inh5aWhkdGFndHhmc2Nkdm9lY3prIiwicm9sZSI6ImFub24iLCJpYXQiOjE3NzQ4NTkxMDYsImV4cCI6MjA5MDQzNTEwNn0.d-324NGb_7cjvqn-fFtFC-6zWQjCG1v09xu7hM_J_mc";
const char* TABLE_ENDPOINT = "/rest/v1/traffic_light_controls?id=eq.1&select=*";

// ── LED Pins ─────────────────────────────────────────────────
#define PIN_RED    13
#define PIN_YELLOW 12
#define PIN_GREEN  14

// ── Timing ───────────────────────────────────────────────────
#define POLL_INTERVAL_MS   2000   // Supabase polling interval
#define AUTO_GREEN_MS      5000   // Auto mode: green duration
#define AUTO_YELLOW_MS     2000   // Auto mode: yellow duration
#define AUTO_RED_MS        5000   // Auto mode: red duration

// ── State ────────────────────────────────────────────────────
String currentMode = "manual";

// Auto-mode sequence state machine
enum AutoPhase { AUTO_GREEN, AUTO_YELLOW, AUTO_RED };
AutoPhase autoPhase    = AUTO_GREEN;
unsigned long autoTimer = 0;

// Polling timer
unsigned long lastPollMs = 0;

// ── Helpers ──────────────────────────────────────────────────

/** Set LED outputs directly */
void setLEDs(bool red, bool yellow, bool green) {
  digitalWrite(PIN_RED,    red    ? HIGH : LOW);
  digitalWrite(PIN_YELLOW, yellow ? HIGH : LOW);
  digitalWrite(PIN_GREEN,  green  ? HIGH : LOW);
}

/** All LEDs off */
void allOff() { setLEDs(false, false, false); }

// ── Auto-mode (non-blocking) ──────────────────────────────────
void runAutoSequence() {
  unsigned long now = millis();

  switch (autoPhase) {
    case AUTO_GREEN:
      setLEDs(false, false, true);
      if (now - autoTimer >= AUTO_GREEN_MS) {
        autoPhase = AUTO_YELLOW;
        autoTimer = now;
      }
      break;

    case AUTO_YELLOW:
      setLEDs(false, true, false);
      if (now - autoTimer >= AUTO_YELLOW_MS) {
        autoPhase = AUTO_RED;
        autoTimer = now;
      }
      break;

    case AUTO_RED:
      setLEDs(true, false, false);
      if (now - autoTimer >= AUTO_RED_MS) {
        autoPhase = AUTO_GREEN;
        autoTimer = now;
      }
      break;
  }
}

// ── Supabase Fetch ────────────────────────────────────────────
void fetchAndApply() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[WiFi] Not connected — skipping poll");
    return;
  }

  HTTPClient http;
  String url = String(SUPABASE_URL) + TABLE_ENDPOINT;

  http.begin(url);
  http.addHeader("apikey",        SUPABASE_KEY);
  http.addHeader("Authorization", String("Bearer ") + SUPABASE_KEY);
  http.addHeader("Content-Type",  "application/json");

  int httpCode = http.GET();

  if (httpCode == 200) {
    String payload = http.getString();
    Serial.print("[Supabase] Response: ");
    Serial.println(payload);

    // Payload is a JSON array: [{ "id":1, "red":false, ... }]
    StaticJsonDocument<256> doc;
    DeserializationError err = deserializeJson(doc, payload);

    if (!err && doc.is<JsonArray>() && doc.size() > 0) {
      JsonObject row = doc[0];

      bool   dbRed    = row["red"]    | false;
      bool   dbYellow = row["yellow"] | false;
      bool   dbGreen  = row["green"]  | false;
      String dbMode   = row["mode"]   | "manual";

      // Detect mode change → reset auto sequence timer
      if (dbMode != currentMode) {
        currentMode = dbMode;
        Serial.print("[Mode] Switched to: ");
        Serial.println(currentMode);
        if (currentMode == "auto") {
          autoPhase = AUTO_GREEN;
          autoTimer = millis();
          allOff();
        }
      }

      // Apply manual values immediately; auto loop handles the rest
      if (currentMode == "manual") {
        setLEDs(dbRed, dbYellow, dbGreen);
        Serial.printf("[Manual] R:%d Y:%d G:%d\n", dbRed, dbYellow, dbGreen);
      }

    } else {
      Serial.print("[JSON] Parse error: ");
      Serial.println(err.c_str());
    }

  } else {
    Serial.printf("[HTTP] Error: %d\n", httpCode);
  }

  http.end();
}

// ── Setup ─────────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);

  // LED pins
  pinMode(PIN_RED,    OUTPUT);
  pinMode(PIN_YELLOW, OUTPUT);
  pinMode(PIN_GREEN,  OUTPUT);
  allOff();

  // WiFi
  Serial.print("[WiFi] Connecting to ");
  Serial.println(WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println();
  Serial.print("[WiFi] Connected! IP: ");
  Serial.println(WiFi.localIP());

  // Initial fetch
  fetchAndApply();
  lastPollMs = millis();
  autoTimer  = millis();
}

// ── Loop ──────────────────────────────────────────────────────
void loop() {
  unsigned long now = millis();

  // Poll Supabase every POLL_INTERVAL_MS
  if (now - lastPollMs >= POLL_INTERVAL_MS) {
    lastPollMs = now;
    fetchAndApply();
  }

  // Run auto sequence continuously when in auto mode
  if (currentMode == "auto") {
    runAutoSequence();
  }
}
