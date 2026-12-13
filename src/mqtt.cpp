#include <ArduinoOTA.h>
#include <AsyncMqttClient.h>
#include <WiFi.h>
#include <Arduino.h>
#include <esp_timer.h>

#include <functional>
#include <iostream>

#include "patterns.h"
#include "secrets.h"

#define QOS_1_AT_LEAST_ONCE 1
#define RETAIN true
#define BUFFER_LEN 64
char buffer[BUFFER_LEN];
const char* configuration_payload = R"END(
{
  "name": "Porch Lights Mode",
  "command_topic": "homeassistant/select/porch_lights_mode/set",
  "state_topic": "homeassistant/select/porch_lights_mode/state",
  "options": [)END"
#define QUOTE_PATTERN(classname) "\"" #classname "\""
    ALL_PATTERNS(QUOTE_PATTERN, ", ")
#undef QUOTE_PATTERN
        R"END(],
  "unique_id": "porch_lights_mode",
  "device": {
    "identifiers": ["porch_lights_001"],
    "name": "Porch Lights",
    "manufacturer": "Tim Gage",
    "model": "Porch Lights"
  }
}
)END";

AsyncMqttClient mqttClient;
TimerHandle_t mqttReconnectTimer;
TimerHandle_t wifiReconnectTimer;

std::function<void(std::string)> onOptionChange;

// prototypes
void connectToMqtt();
void setupOTA();

// Diagnostic sensors, so memory use can be watched from Home Assistant.
// All values go out together as one JSON message on STATS_TOPIC, and each
// sensor picks its own field with a value_template.
#define STATS_TOPIC "homeassistant/sensor/porch_lights/stats"
#define STATS_INTERVAL_MS 60000

struct StatsSensor {
  const char* key;   // JSON field and unique_id suffix
  const char* name;  // Name shown in Home Assistant
  const char* unit;
  const char* deviceClass;  // nullptr for none
};

const StatsSensor statsSensors[] = {
    {"free_heap", "Free heap", "B", "data_size"},
    {"min_free_heap", "Lowest free heap since boot", "B", "data_size"},
    {"max_alloc_heap", "Largest free heap block", "B", "data_size"},
    {"uptime", "Uptime", "s", "duration"},
};

void sendStatsConfigurationMessages() {
  char topic[96];
  char payload[512];
  for (const StatsSensor& sensor : statsSensors) {
    snprintf(topic, sizeof(topic),
             "homeassistant/sensor/porch_lights_%s/config", sensor.key);
    char deviceClass[48] = "";
    if (sensor.deviceClass) {
      snprintf(deviceClass, sizeof(deviceClass), "\"device_class\": \"%s\",",
               sensor.deviceClass);
    }
    snprintf(payload, sizeof(payload),
             "{\"name\": \"%s\","
             "\"state_topic\": \"" STATS_TOPIC "\","
             "\"value_template\": \"{{ value_json.%s }}\","
             "\"unit_of_measurement\": \"%s\","
             "%s"
             "\"state_class\": \"measurement\","
             "\"entity_category\": \"diagnostic\","
             "\"unique_id\": \"porch_lights_%s\","
             "\"device\": {\"identifiers\": [\"porch_lights_001\"]}}",
             sensor.name, sensor.key, sensor.unit, deviceClass, sensor.key);
    mqttClient.publish(topic, QOS_1_AT_LEAST_ONCE, RETAIN, payload);
  }
}

void publishStats() {
  char payload[160];
  snprintf(payload, sizeof(payload),
           "{\"free_heap\": %u, \"min_free_heap\": %u, "
           "\"max_alloc_heap\": %u, \"uptime\": %llu}",
           (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(),
           (unsigned)ESP.getMaxAllocHeap(),
           (unsigned long long)(esp_timer_get_time() / 1000000));
  mqttClient.publish(STATS_TOPIC, 0, false, payload);
}

void sendConfigurationMessage() {
  mqttClient.publish("homeassistant/select/porch_lights_mode/config",
                     QOS_1_AT_LEAST_ONCE, RETAIN, configuration_payload);
  sendStatsConfigurationMessages();
}

void onMqttConnect(bool sessionPresent) {
  Serial.println("Connected to MQTT.");
  Serial.print("Session present: ");
  Serial.println(sessionPresent);

  mqttClient.subscribe("homeassistant/select/porch_lights_mode/set",
                       QOS_1_AT_LEAST_ONCE);
  mqttClient.subscribe("homeassistant/select/porch_lights_mode/state",
                       QOS_1_AT_LEAST_ONCE);
  Serial.println("Subscribed");

  sendConfigurationMessage();
  Serial.println("Configured");

  publishStats();
}

void onMqttDisconnect(AsyncMqttClientDisconnectReason reason) {
  Serial.print("Disconnected from MQTT broker: ");
  switch (reason) {
    case AsyncMqttClientDisconnectReason::TCP_DISCONNECTED:
      Serial.println("TCP disconnected.");
      break;
    case AsyncMqttClientDisconnectReason::MQTT_UNACCEPTABLE_PROTOCOL_VERSION:
      Serial.println("Unacceptable protocol version.");
      break;
    case AsyncMqttClientDisconnectReason::MQTT_IDENTIFIER_REJECTED:
      Serial.println("Identifier rejected.");
      break;
    case AsyncMqttClientDisconnectReason::MQTT_SERVER_UNAVAILABLE:
      Serial.println("Server unavailable.");
      break;
    case AsyncMqttClientDisconnectReason::MQTT_MALFORMED_CREDENTIALS:
      Serial.println("Malformed credentials.");
      break;
    case AsyncMqttClientDisconnectReason::MQTT_NOT_AUTHORIZED:
      Serial.println("Not authorized.");
      break;
    default:
      Serial.println("Unknown reason.");
  }
  if (WiFi.isConnected()) {
    xTimerStop(mqttReconnectTimer, 0);  // Reset
    xTimerStart(mqttReconnectTimer, 0);
  }
}

void onWifiEvent(WiFiEvent_t event) {
  switch (event) {
    case SYSTEM_EVENT_STA_GOT_IP:
      Serial.print("Connected to WiFi. IP address: ");
      Serial.println(WiFi.localIP());

      setupOTA();

      connectToMqtt();
      break;
    case SYSTEM_EVENT_STA_DISCONNECTED:
      Serial.println("Disconnected from Wi-Fi.");
      xTimerStop(mqttReconnectTimer,
                 0);  // Ensure MQTT reconnect timer is stopped
      xTimerStart(wifiReconnectTimer, 0);
      break;
    default:
      Serial.println("Unknown wifi event");
      break;
  }
}

void setMessage(std::string message) {
  onOptionChange(message);

  mqttClient.publish("homeassistant/select/porch_lights_mode/state",
                     QOS_1_AT_LEAST_ONCE, RETAIN, message.c_str());
}

void stateMessage(std::string message) {
  // Just read the existing state
  onOptionChange(message);
}

void onMqttMessage(char* topic, char* payload,
                   AsyncMqttClientMessageProperties properties, size_t len,
                   size_t index, size_t total) {
  if (len >= BUFFER_LEN) {
    Serial.println("Payload too big!");
    return;
  }
  for (size_t i = 0; i < len; ++i) {
    buffer[i] = payload[i];
  }
  buffer[len] = 0;

  Serial.print("Topic: [");
  Serial.print(topic);
  Serial.print("] Message: [");
  Serial.print(buffer);
  Serial.println("]");

  std::string topic_string(topic);
  std::string message(buffer);
  if (topic_string.find("porch_lights_mode/set") != std::string::npos) {
    setMessage(message);
  } else if (topic_string.find("porch_lights_mode/state") !=
             std::string::npos) {
    stateMessage(message);
  } else {
    Serial.print("Unknown topic: ");
    Serial.println(topic);
  }
}

void setupOTA() {
  ArduinoOTA.onStart([]() {
    Serial.println("OTA service started");
    if (ArduinoOTA.getCommand() == U_FLASH) {
      Serial.println("Updating sketch");
    } else {  // U_SPIFFS
      Serial.println("Updating filesystem");
    }
  });

  ArduinoOTA.onEnd([]() { Serial.println("\nOTA update complete"); });

  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    Serial.printf("Progress: %u%%\r", (progress * 100) / total);
  });

  ArduinoOTA.onError([](ota_error_t error) {
    Serial.printf("Error[%u]: ", error);
    if (error == OTA_AUTH_ERROR)
      Serial.println("Auth Failed");
    else if (error == OTA_BEGIN_ERROR)
      Serial.println("Begin Failed");
    else if (error == OTA_CONNECT_ERROR)
      Serial.println("Connect Failed");
    else if (error == OTA_RECEIVE_ERROR)
      Serial.println("Receive Failed");
    else if (error == OTA_END_ERROR)
      Serial.println("End Failed");
  });

  ArduinoOTA.setPort(3232);
  // Should not be needed, but it does not seem to respond...
  ArduinoOTA.setTimeout(10000);
  ArduinoOTA.begin();
  Serial.println("Ready for OTA updates");
}

void connectToMqtt() {
  Serial.println("Connecting to MQTT...");
  mqttClient.connect();
}

void start(std::function<void(std::string)> callback) {
  onOptionChange = callback;

  Serial.println("Connecting...");
  mqttReconnectTimer =
      xTimerCreate("mqttTimer", pdMS_TO_TICKS(2000), pdFALSE, (void*)0,
                   [](TimerHandle_t xTimer) { connectToMqtt(); });

  wifiReconnectTimer = xTimerCreate("wifiTimer", pdMS_TO_TICKS(2000), pdFALSE,
                                    (void*)0, [](TimerHandle_t xTimer) {
                                      Serial.println("Starting wifi...");
                                      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
                                    });

  WiFi.onEvent(onWifiEvent);

  mqttClient.setServer(MQTT_HOST, MQTT_PORT);
  mqttClient.setCredentials(MQTT_USER, MQTT_PASSWORD);
  mqttClient.onConnect(onMqttConnect);
  mqttClient.onDisconnect(onMqttDisconnect);
  mqttClient.onMessage(onMqttMessage);

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}

// Called from loop(): publishes the diagnostic stats every STATS_INTERVAL_MS.
void loopMqtt() {
  static unsigned long lastStatsMillis = 0;
  if (millis() - lastStatsMillis < STATS_INTERVAL_MS) return;
  lastStatsMillis = millis();
  if (mqttClient.connected()) {
    publishStats();
  }
}
