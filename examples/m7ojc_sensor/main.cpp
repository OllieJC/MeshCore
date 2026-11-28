#include "../simple_sensor/SensorMesh.h"
#include "MqttTelemetry.h"
#include <helpers/CliUtil.h>
#include <helpers/ntp/NtpClock.h>
#include <helpers/sensors/SensorWatch.h>
#include <Preferences.h>
#include <WiFi.h>

static MqttTelemetry mqtt;

class WatchSettings : public KeyValueStore {
  Preferences prefs;
public:
  bool begin() { return prefs.begin("sensor-watch", false); }
  bool getByKey(const char* key, char* value, size_t max_len) override {
    // KeyValueStore reserves the terminator separately. Preferences includes it in the size.
    return prefs.isKey(key) && prefs.getString(key, value, max_len + 1) > 0;
  }
  bool setByKey(const char* key, const char* value) override {
    return prefs.putString(key, value) == strlen(value);
  }
};

class MyMesh : public SensorMesh {
  WatchSettings watch_settings;
  SensorWatch watch;

public:
  using SensorMesh::SensorMesh;

  void begin() {
    if (watch_settings.begin()) watch.begin(watch_settings, "#m7ojc wx,sensor,sensors");
    SensorMesh::begin(&SPIFFS);
  }

protected:
  int searchChannelsByHash(const uint8_t* hash, mesh::GroupChannel channels[], int max_matches) override {
    return watch.searchChannels(hash, channels, max_matches);
  }

  void onGroupDataRecv(mesh::Packet* packet, uint8_t type, const mesh::GroupChannel& channel,
                       uint8_t* data, size_t len) override {
    watch.onGroupData(*this, *packet, type, channel, data, len,
        [this](const char*, char* body, size_t size) {
          sampleEnvironment();
          Weather::Readings readings;
          readings.capture(*this);
          return readings.formatChat(body, size);
        });
  }

  bool handleCustomCommand(uint32_t, char* command, char* reply) override {
    if (watch.handleCommand(command, reply)) return true;
    if (!strcmp(command, "pm")) {
      PM25_AQI_Data sample;
      if (sensors.readPMSA003I(sample)) {
        snprintf(reply, CLI_REPLY_MAX, "PM1.0=%u PM2.5=%u PM10=%u (µg/m³)",
                 sample.pm10_env, sample.pm25_env, sample.pm100_env);
      } else {
        snprintf(reply, CLI_REPLY_MAX, "PMSA003I unavailable");
      }
      return true;
    }
    if (!ntp::handleCommand(command, reply, CLI_REPLY_MAX,
                            WiFi.status() == WL_CONNECTED ? nullptr : "Wi-Fi")) return false;
    if (getNodePrefs()->isDirty()) {
      savePrefs();
      getNodePrefs()->clearDirty();
    }
    return true;
  }

  void onSensorDataRead() override {
    if (mqtt.enabled()) {
      Weather::Readings readings;
      readings.capture(*this);
      mqtt.update(readings);
    }
  }
};

StdRNG fast_rng;
SimpleMeshTables tables;
static ArduinoMillis ms;
MyMesh the_mesh(board, radio_driver, ms, fast_rng, rtc_clock, tables);

void setup() {
  Serial.begin(115200);
  delay(1000);
  board.begin();
  if (!radio_init()) {
    Serial.println("Radio init failed");
    for (;;) delay(1000);
  }
  fast_rng.begin(radio_driver.getRngSeed());
  SPIFFS.begin(true);
  IdentityStore store(SPIFFS, "/identity");
  if (!store.load("_main", the_mesh.self_id)) {
    do {
      the_mesh.self_id = radio_new_identity();
    } while (the_mesh.self_id.pub_key[0] == 0 || the_mesh.self_id.pub_key[0] == 0xFF);
    store.save("_main", the_mesh.self_id);
  }
  Serial.print("Sensor ID: ");
  mesh::Utils::printHex(Serial, the_mesh.self_id.pub_key, PUB_KEY_SIZE);
  Serial.println();

  sensors.begin();
  the_mesh.begin();
  ntp::begin(RTC_TIME_MIN);
  ntp::loadPreferences(the_mesh.getNodePrefs()->getCustom());
  mqtt.begin(the_mesh.getNodeName());
#if ENABLE_ADVERT_ON_BOOT == 1
  the_mesh.sendSelfAdvertisement(16000, false);
#endif
}

static void readSerial() {
  static char command[160];
  static size_t len = 0;
  static bool overflow = false;
  while (Serial.available()) {
    char c = Serial.read();
    if (c != '\r' && c != '\n') {
      if (len < sizeof(command) - 1) command[len++] = c;
      else overflow = true;
      continue;
    }
    if (!len) continue;
    command[len] = 0;
    char reply[CLI_REPLY_BUFFER_MAX] = {};
    if (overflow) {
      snprintf(reply, CLI_REPLY_MAX, "Error: command too long");
    } else if (!mqtt.handleCommand(command, reply, CLI_REPLY_MAX)) {
      the_mesh.handleCommand(nullptr, 0, command, reply);
    }
    if (*reply) {
      Serial.print("  -> ");
      Serial.println(reply);
    }
    memset(command, 0, len);
    len = 0;
    overflow = false;
    break;
  }
}

void loop() {
  readSerial();
  board.loop();
  the_mesh.loop();
  sensors.loop();
  ntp::loop(rtc_clock, WiFi.status() == WL_CONNECTED);
  rtc_clock.tick();
}
