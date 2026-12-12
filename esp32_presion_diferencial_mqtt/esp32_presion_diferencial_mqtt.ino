#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include "credentials.h"

// ==========================================
// 0. CONFIGURACIÓN DEL TIPO DE NODO
// ==========================================

// Seleccionar SOLAMENTE UNO:

#define NODO_EMULADOR
// #define NODO_SENSOR

// Validación de selección
#if defined(NODO_EMULADOR) && defined(NODO_SENSOR)
  #error "ERROR: Seleccione solamente un tipo de nodo."
#elif !defined(NODO_EMULADOR) && !defined(NODO_SENSOR)
  #error "ERROR: Debe seleccionar NODO_EMULADOR o NODO_SENSOR."
#endif

// ==========================================
// 1. CREDENCIALES WI-FI Y UBIDOTS STEM
// ==========================================

//NEW: "credentials.h" contiene ssid, password,UBIDOTS_TOKEN 
// const char* ssid = "NOMBRE_DE_TU_WIFI";
// const char* password = "CLAVE_DE_TU_WIFI";
// const char* UBIDOTS_TOKEN = "TU_TOKEN";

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

// Alimentacion del sensor
const float VS = 5.0;

// Propiedades del agua dulce
const float DENSIDAD = 1000.0;
const float GRAVEDAD = 9.80665;

// Numero de lecturas para promediar
const int NUM_MUESTRAS = 30;

// Limite de voltaje ADC para NODO_EMULADOR
const float VOLTAJE_ADC_MAX = 1.905;

// Variables globales de medición
float voltajeADC = 0.0;
float voltajeADC_real = 0.0;
float voltajeSensor = 0.0;
float presion = 0.0;
float nivel_cm = 0.0;

// ==========================================
// 3. TIEMPOS NO BLOQUEANTES (Criterio Jira)
// ==========================================

unsigned long tAnteriorMedicion = 0;
unsigned long tAnteriorPublicacion = 0;
unsigned long tAnteriorReconexion = 0;

const long intervaloMedicion = 1000;
const long intervaloPublicacion = 5000;
const long intervaloReconexion = 5000;

void setup() {

  Serial.begin(115200);
  delay(1000);

  analogReadResolution(12);
  analogSetPinAttenuation(PIN_SENSOR, ADC_11db);

  WiFi.begin(ssid, password);
  client.setServer(mqtt_server, mqtt_port);

  Serial.println("-----------------------------");
  Serial.println("MONITOREO DIFERENCIAL DE NIVEL + IoT");

  #if defined(NODO_EMULADOR)
    Serial.println("MODO: NODO_EMULADOR | Potenciometro B10K");
  #elif defined(NODO_SENSOR)
    Serial.println("MODO: NODO_SENSOR | MPX5010DP");
  #endif

  Serial.println("GPIO34");
  Serial.println("-----------------------------");
}

// ==========================================
// 4. RECONEXIÓN MQTT
// ==========================================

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

// ==========================================
// 5. ADQUISICIÓN Y PROCESAMIENTO DEL SENSOR
// ==========================================

void medirSensor() {

  float suma_mV = 0;

  for (int i = 0; i < NUM_MUESTRAS; i++) {

    suma_mV += analogReadMilliVolts(PIN_SENSOR);
    delay(5);

  }

  // Voltaje real medido por el ADC
  voltajeADC_real = (suma_mV / NUM_MUESTRAS) / 1000.0;

  // Valor utilizado en los cálculos
  voltajeADC = voltajeADC_real;

  // ========================================
  // SATURACIÓN EXCLUSIVA DEL NODO EMULADOR
  // ========================================

  #if defined(NODO_EMULADOR)

    if (voltajeADC > VOLTAJE_ADC_MAX) {
      voltajeADC = VOLTAJE_ADC_MAX;
    }

  #endif

  // ========================================
  // RECONSTRUCCIÓN DEL VOLTAJE DEL SENSOR
  // ========================================

  voltajeSensor = voltajeADC * (R1 + R2) / R2;

  // Cálculo de presión diferencial
  presion = ((voltajeSensor / VS) - 0.04) / 0.09;

  // Cálculo del nivel de agua
  nivel_cm = (presion * 1000.0 / (DENSIDAD * GRAVEDAD)) * 100.0;

  // ========================================
  // VISUALIZACIÓN SERIAL
  // ========================================

  Serial.println("-----------------------------");

  #if defined(NODO_EMULADOR)

    Serial.printf(
      "ADC real: %.3f V | ADC utilizado: %.3f V\n",
      voltajeADC_real,
      voltajeADC
    );

  #else

    Serial.printf(
      "ADC: %.3f V\n",
      voltajeADC
    );

  #endif

  Serial.printf(
    "Voltaje sensor: %.3f V | Presion: %.3f kPa | Nivel: %.2f cm\n",
    voltajeSensor,
    presion,
    nivel_cm
  );

  if (presion < 0 || presion > 10) {
    Serial.println("AVISO: fuera del rango 0-10 kPa");
  }
}

// ==========================================
// 6. LOOP PRINCIPAL
// ==========================================

void loop() {

  unsigned long ahora = millis();

  // 1. Adquisición local continua
  if (ahora - tAnteriorMedicion >= intervaloMedicion) {

    tAnteriorMedicion = ahora;

    medirSensor();

  }

  // 2. Reconexión automática MQTT
  reconectarMQTT();

  // 3. Publicación JSON a Ubidots
  if (client.connected() &&
      (ahora - tAnteriorPublicacion >= intervaloPublicacion)) {

    tAnteriorPublicacion = ahora;

    StaticJsonDocument<256> doc;

    doc["presion_kpa"] = round(presion * 1000.0) / 1000.0;
    //doc["nivel_cm"] = round(nivel_cm * 100.0) / 100.0;
    doc["voltaje_sensor"] = round(voltajeSensor * 1000.0) / 1000.0;

    char payload[256];

    serializeJson(doc, payload);

    if (client.publish(mqtt_topic, payload)) {

      Serial.print("JSON enviado a Ubidots: ");
      Serial.println(payload);

    }
  }
}