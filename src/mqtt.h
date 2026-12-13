

void start(std::function<void(std::string)> callback);

// Call from loop(): sends periodic diagnostics (free heap, uptime) over MQTT.
void loopMqtt();
