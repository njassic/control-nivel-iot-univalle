#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

// ==========================================
// 1. CREDENCIALES WI-FI Y UBIDOTS STEM
// ==========================================
const char* ssid = "NOMBRE_DE_TU_WIFI";
const char* password = "CLAVE_DE_TU_WIFI";
const char* UBIDOTS_TOKEN = "BBFF-xxxxxxxxxxxxxxxxxxxxxxxxxx"; // Tu Default Token

const char* mqtt_server = "industrial.api.ubidots.com";
const int mqtt_port = 1883;
const char* mqtt_topic = "/v1.6/devices/esp32-univalle";

WiFiClient espClient;
PubSubClient client(espClient);

// ==========================================
// 2. CONFIGURACIÓN DEL SENSOR MPX5010DP
// ==========================================
const int PIN_SENSOR = 34;

// Divisor de tension
const float R1 = 22000.0;
const float R2 = 15000.0;

// Alimentacion del sensor (medir con multimetro)
const float VS = 5.0;

// Propiedades del agua dulce
const float DENSIDAD = 1000.0; // kg/m3
const float GRAVEDAD = 9.80665; // m/s2

// Numero de lecturas para promediar
const int NUM_MUESTRAS = 30;

// Variables globales de medición
float voltajeADC = 0.0;
float voltajeSensor = 0.0;
float presion = 0.0;
float nivel_cm = 0.0;

// ==========================================
// 3. TIEMPOS NO BLOQUEANTES (Criterio Jira)
// ==========================================
unsigned long tAnteriorMedicion = 0;
unsigned long tAnteriorPublicacion = 0;
unsigned long tAnteriorReconexion = 0;

const long intervaloMedicion = 1000;    // Mide cada 1 segundo
const long intervaloPublicacion = 5000; // Envía JSON a Ubidots cada 5 segundos
const long intervaloReconexion = 5000;  // Reintenta conexión cada 5 segundos

void setup() {
  Serial.begin(115200);
  delay(1000);

  analogReadResolution(12);
  analogSetPinAttenuation(PIN_SENSOR, ADC_11db);

  WiFi.begin(ssid, password);
  client.setServer(mqtt_server, mqtt_port);

  Serial.println("-----------------------------");
  Serial.println("MONITOREO DIFERENCIAL DE NIVEL + IoT");
  Serial.println("Sensor: MPX5010DP | ESP32 - GPIO34");
  Serial.println("-----------------------------");
}

void reconectarMQTT() {
  if (WiFi.status() != WL_CONNECTED) return;

  if (!client.connected()) {
    unsigned long ahora = millis();
    if (ahora - tAnteriorReconexion >= intervaloReconexion) {
      tAnteriorReconexion = ahora;
      Serial.println("Intentando conectar a Ubidots MQTT...");
      
      String clientId = "ESP32-Univalle-" + String(random(0xffff), HEX);
      
      if (client.connect(clientId.c_str(), UBIDOTS_TOKEN, "")) {
        Serial.println("¡Conectado a Ubidots!");
      } else {
        Serial.print("Error MQTT, rc=");
        Serial.println(client.state());
      }
    }
  } else {
    client.loop();
  }
}

void medirSensor() {
  float suma_mV = 0;

  for (int i = 0; i < NUM_MUESTRAS; i++) {
    suma_mV += analogReadMilliVolts(PIN_SENSOR);
    delay(5); // 150 ms en total, seguro y estable para el ADC
  }

  voltajeADC = (suma_mV / NUM_MUESTRAS) / 1000.0;
  voltajeSensor = voltajeADC * (R1 + R2) / R2;
  presion = ((voltajeSensor / VS) - 0.04) / 0.09;
  nivel_cm = (presion * 1000.0 / (DENSIDAD * GRAVEDAD)) * 100.0;

  Serial.println("-----------------------------");
  Serial.printf("Voltaje sensor: %.3f V | Presion: %.3f kPa | Nivel: %.2f cm\n", 
                voltajeSensor, presion, nivel_cm);

  if (presion < 0 || presion > 10) {
    Serial.println("AVISO: fuera del rango 0-10 kPa");
  }
}

void loop() {
  unsigned long ahora = millis();

  // 1. Adquisición local continua (Nunca se detiene si falla internet)
  if (ahora - tAnteriorMedicion >= intervaloMedicion) {
    tAnteriorMedicion = ahora;
    medirSensor();
  }

  // 2. Reconexión automática no bloqueante
  reconectarMQTT();

  // 3. Publicación en JSON a Ubidots con frecuencia definida
  if (client.connected() && (ahora - tAnteriorPublicacion >= intervaloPublicacion)) {
    tAnteriorPublicacion = ahora;

    StaticJsonDocument<256> doc;
    doc["presion_kpa"] = round(presion * 1000.0) / 1000.0;
    doc["nivel_cm"] = round(nivel_cm * 100.0) / 100.0;
    doc["voltaje_sensor"] = round(voltajeSensor * 1000.0) / 1000.0;

    char payload[256];
    serializeJson(doc, payload);

    if (client.publish(mqtt_topic, payload)) {
      Serial.print("JSON enviado a Ubidots: ");
      Serial.println(payload);
    }
  }
}
