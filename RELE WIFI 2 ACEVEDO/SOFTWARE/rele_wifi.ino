/*
  Placa relé WiFi - ESP32-C3 Super Mini
  - 2 relés (K1, K3) manejados por GPIO1 y GPIO0 (activos en ALTO)
  - 2 entradas de sensor de proximidad (J3 -> GPIO3, J7 -> GPIO4)
  - Control y estado por MQTT

  Librerías (Arduino IDE > Administrar bibliotecas):
    - PubSubClient (de Nick O'Leary)
  Placa: "ESP32C3 Dev Module" (activar "USB CDC On Boot" para ver el Monitor Serie)

  Comportamiento:
    - Modo AUTO (por defecto): el relé se prende mientras el sensor detecta
      y se apaga OFF_DELAY_MS después de que deja de detectar.
    - Por MQTT se puede forzar ON, forzar OFF, o volver a AUTO.
*/

#include <WiFi.h>
#include <PubSubClient.h>

// ================== CONFIGURACIÓN (EDITAR) ==================
const char* WIFI_SSID = "TU_WIFI";
const char* WIFI_PASS = "TU_CLAVE_WIFI";

// Broker MQTT. Para probar se puede usar uno público (no es seguro).
const char* MQTT_HOST = "broker.hivemq.com";
const uint16_t MQTT_PORT = 1883;
const char* MQTT_USER = "";   // dejar vacío si no usa usuario
const char* MQTT_PASS = "";

// Prefijo de los topics. CAMBIALO por algo único tuyo.
const char* BASE_TOPIC = "placarele-cambiame-123";

// Pines (según el esquema)
const uint8_t RELAY_PIN[2]  = {1, 0};   // Relé 1 = GPIO1, Relé 2 = GPIO0
const uint8_t SENSOR_PIN[2] = {3, 4};   // Sensor 1 = GPIO3, Sensor 2 = GPIO4

// Niveles lógicos
const uint8_t RELAY_ON_LEVEL    = HIGH; // GPIO alto -> opto -> transistor -> relé prendido
const uint8_t SENSOR_ACTIVE_LVL = HIGH; // GPIO alto cuando el sensor detecta

// Tiempo que sigue prendido después de dejar de detectar
const unsigned long OFF_DELAY_MS = 2000;
// ============================================================

enum Mode { MODE_AUTO, MODE_ON, MODE_OFF };

WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);

Mode mode[2]               = {MODE_AUTO, MODE_AUTO};
bool relayState[2]         = {false, false};
bool sensorState[2]        = {false, false};
unsigned long lastDetect[2] = {0, 0};
unsigned long lastMqttTry  = 0;

String topicOf(const char* suffix) {
  return String(BASE_TOPIC) + "/" + suffix;
}

String relayTopic(int i, const char* suffix) {
  return String(BASE_TOPIC) + "/rele" + String(i + 1) + "/" + suffix;
}

void publishRelay(int i) {
  if (!mqtt.connected()) return;
  mqtt.publish(relayTopic(i, "estado").c_str(), relayState[i] ? "ON" : "OFF", true);
}

void publishMode(int i) {
  if (!mqtt.connected()) return;
  const char* m = (mode[i] == MODE_AUTO) ? "AUTO" : (mode[i] == MODE_ON ? "ON" : "OFF");
  mqtt.publish(relayTopic(i, "modo").c_str(), m, true);
}

void publishSensor(int i) {
  if (!mqtt.connected()) return;
  String t = String(BASE_TOPIC) + "/sensor" + String(i + 1);
  mqtt.publish(t.c_str(), sensorState[i] ? "ON" : "OFF", true);
}

void applyRelay(int i, bool on) {
  if (relayState[i] == on) return;
  relayState[i] = on;
  digitalWrite(RELAY_PIN[i], on ? RELAY_ON_LEVEL : !RELAY_ON_LEVEL);
  Serial.printf("Rele %d -> %s\n", i + 1, on ? "ON" : "OFF");
  publishRelay(i);
}

void onMessage(char* topic, byte* payload, unsigned int length) {
  String msg;
  for (unsigned int k = 0; k < length; k++) msg += (char)payload[k];
  msg.trim();
  msg.toUpperCase();
  String t(topic);

  for (int i = 0; i < 2; i++) {
    if (t == relayTopic(i, "set")) {
      if (msg == "ON")        mode[i] = MODE_ON;
      else if (msg == "OFF")  mode[i] = MODE_OFF;
      else if (msg == "AUTO") mode[i] = MODE_AUTO;
      else return;
      Serial.printf("Rele %d modo -> %s\n", i + 1, msg.c_str());
      publishMode(i);
    }
  }
}

void connectWifi() {
  if (WiFi.status() == WL_CONNECTED) return;
  Serial.print("Conectando a WiFi");
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
    delay(300);
    Serial.print(".");
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("\nWiFi OK, IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("\nNo se pudo conectar al WiFi (sigue funcionando en modo local)");
  }
}

void connectMqtt() {
  if (mqtt.connected() || WiFi.status() != WL_CONNECTED) return;
  if (millis() - lastMqttTry < 5000) return;   // reintenta cada 5 s sin bloquear
  lastMqttTry = millis();

  String clientId = "placarele-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  String willTopic = topicOf("conexion");
  bool ok;
  if (strlen(MQTT_USER) > 0) {
    ok = mqtt.connect(clientId.c_str(), MQTT_USER, MQTT_PASS,
                      willTopic.c_str(), 0, true, "offline");
  } else {
    ok = mqtt.connect(clientId.c_str(), willTopic.c_str(), 0, true, "offline");
  }

  if (ok) {
    Serial.println("MQTT conectado");
    mqtt.publish(willTopic.c_str(), "online", true);
    for (int i = 0; i < 2; i++) {
      mqtt.subscribe(relayTopic(i, "set").c_str());
      publishRelay(i);
      publishMode(i);
      publishSensor(i);
    }
  } else {
    Serial.printf("MQTT fallo, rc=%d\n", mqtt.state());
  }
}

void setup() {
  Serial.begin(115200);
  for (int i = 0; i < 2; i++) {
    pinMode(RELAY_PIN[i], OUTPUT);
    digitalWrite(RELAY_PIN[i], !RELAY_ON_LEVEL);   // arrancan apagados
    pinMode(SENSOR_PIN[i], INPUT);                  // la placa ya tiene pull-down
  }
  connectWifi();
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(onMessage);
}

void loop() {
  // Conectividad (no bloquea el control de las luces)
  if (WiFi.status() != WL_CONNECTED) {
    static unsigned long lastWifiTry = 0;
    if (millis() - lastWifiTry > 10000) {
      lastWifiTry = millis();
      WiFi.reconnect();
    }
  }
  connectMqtt();
  mqtt.loop();

  // Lógica de sensores y relés
  unsigned long now = millis();
  for (int i = 0; i < 2; i++) {
    bool detected = (digitalRead(SENSOR_PIN[i]) == SENSOR_ACTIVE_LVL);
    if (detected != sensorState[i]) {
      sensorState[i] = detected;
      publishSensor(i);
    }
    if (detected) lastDetect[i] = now;

    bool autoOn = detected || (lastDetect[i] != 0 && now - lastDetect[i] < OFF_DELAY_MS);

    bool want;
    switch (mode[i]) {
      case MODE_ON:  want = true;   break;
      case MODE_OFF: want = false;  break;
      default:       want = autoOn; break;
    }
    applyRelay(i, want);
  }
}
