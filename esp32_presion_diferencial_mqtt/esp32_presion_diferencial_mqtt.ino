
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <BluetoothSerial.h>
#include <LittleFS.h>
#include <Preferences.h>
#include "esp_partition.h"
#include "credentials.h"
#include <time.h>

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
// 1. CONFIGURACIÓN DEL SENSOR MPX5010DP
// ==========================================

const int PIN_SENSOR = 34;

// Divisor de tensión
const float R1 = 22000.0;
const float R2 = 15000.0;

// Alimentación del sensor
const float VS = 5.0;

// Propiedades del agua dulce
const float DENSIDAD = 1000.0;
const float GRAVEDAD = 9.80665;

// Número de lecturas para promediar
const int NUM_MUESTRAS = 30;

// Límite de voltaje ADC para NODO_EMULADOR
const float VOLTAJE_ADC_MAX = 1.905;

// Variables globales de medición
float voltajeADC = 0.0;
float voltajeADC_real = 0.0;
float voltajeSensor = 0.0;
float presion = 0.0;

// float nivel_cm = 0.0;

// ==========================================
// 2. CREDENCIALES WI-FI Y UBIDOTS STEM
// ==========================================

// "credentials.h" contiene ssid, password y UBIDOTS_TOKEN

const char* mqtt_server = "industrial.api.ubidots.com";
const int mqtt_port = 1883;
const char* mqtt_topic = "/v1.6/devices/esp32-univalle";

WiFiClient espClient;
PubSubClient client(espClient);

// ==========================================
// 2.1. CONFIGURACIÓN BLUETOOTH CLASSIC
// ==========================================

BluetoothSerial SerialBT;

const char* bluetooth_name = "ESP32-PRESION";

bool bluetoothIniciado = false;

// ==========================================
// 2.2. FUNCIONES DE SALIDA SERIAL USB
// ==========================================

// Los mensajes de diagnóstico se envían
// exclusivamente al monitor serial USB.

void logPrint(const String& mensaje) {
  Serial.print(mensaje);
}

void logPrintln(const String& mensaje) {
  Serial.println(mensaje);
}

// ==========================================
// 2.3. TELEMETRÍA ESTRUCTURADA BLUETOOTH
// ==========================================

void enviarDatosBluetooth() {

  if (bluetoothIniciado && SerialBT.connected()) {

    SerialBT.printf(
      "voltaje_sensor=%.3f,presion_kpa=%.3f\n",
      voltajeSensor,
      presion
    );

  }
}

// ==========================================
// 3. CONFIGURACIÓN DE LITTLEFS
// ==========================================

// Nombre dinámico del archivo CSV
String archivoCSV;

bool littleFSIniciado = false;

// Memoria NVS para controlar primera inicialización
Preferences preferencias;

unsigned long tAnteriorRegistro = 0;

const unsigned long intervaloRegistro = 5000;

// ==========================================
// 3.1. GENERACIÓN DEL NOMBRE DEL ARCHIVO
// ==========================================

// Buscar el siguiente número disponible.
// El nombre no depende del reloj del ESP32.

String generarNombreCSV() {

  for (unsigned int numero = 1; numero < 1000000; numero++) {

    char nombre[50];

    snprintf(
      nombre,
      sizeof(nombre),
      "/historico_presion_%02u.csv",
      numero
    );

    if (!LittleFS.exists(nombre)) {
      return String(nombre);
    }

  }

  return "";

}

// ==========================================
// 3.2. INICIALIZACIÓN DE LITTLEFS
// ==========================================

void iniciarLittleFS() {

  Serial.println("\n================================");
  Serial.println("INICIALIZANDO LITTLEFS");
  Serial.println("================================");

  // Abrir espacio de nombres NVS
  if (!preferencias.begin("littlefs_cfg", false)) {

    Serial.println("ERROR: No se pudo acceder a la memoria NVS.");
    Serial.println("No se realizara formateo automatico.");

    return;

  }

  // Consultar indicador de inicialización
  bool littleFSInicializado = preferencias.getBool(
    "inicializado",
    false
  );

  // ========================================
  // PRIMER INTENTO DE MONTAJE
  // ========================================

  littleFSIniciado = LittleFS.begin(false);

  // ========================================
  // FORMATEAR SOLAMENTE LA PRIMERA VEZ
  // ========================================

  if (!littleFSIniciado) {

    if (!littleFSInicializado) {

      Serial.println("Primera inicializacion de LittleFS.");
      Serial.println("Intentando formatear la particion...");

      if (LittleFS.format()) {

        Serial.println("Particion LittleFS formateada correctamente.");

        // Montar después del formato
        littleFSIniciado = LittleFS.begin(false);

      } else {

        Serial.println("ERROR: No se pudo formatear LittleFS.");

        preferencias.end();

        return;

      }

    } else {

      Serial.println("ERROR: LittleFS no pudo montarse.");
      Serial.println("El sistema ya estaba inicializado.");
      Serial.println("Se protegeran los archivos historicos.");

      preferencias.end();

      return;

    }

  }

  // ========================================
  // VERIFICAR MONTAJE
  // ========================================

  if (!littleFSIniciado) {

    Serial.println("ERROR: No se pudo montar LittleFS despues del formato.");

    preferencias.end();

    return;

  }

  Serial.println("LittleFS montado correctamente.");

  // ========================================
  // GUARDAR INDICADOR EN NVS
  // ========================================

  if (!preferencias.putBool("inicializado", true)) {

    Serial.println("ERROR: No se pudo guardar el indicador NVS.");

    littleFSIniciado = false;

    preferencias.end();

    return;

  }

  preferencias.end();

  // ========================================
  // GENERAR NOMBRE DEL ARCHIVO CSV
  // ========================================

  archivoCSV = generarNombreCSV();

  if (archivoCSV.length() == 0) {

    Serial.println("ERROR: No se pudo asignar nombre al CSV.");

    littleFSIniciado = false;

    return;

  }

  Serial.print("Archivo historico asignado: ");
  Serial.println(archivoCSV);

  // ========================================
  // CREAR ARCHIVO CSV
  // ========================================

  File archivo = LittleFS.open(
    archivoCSV.c_str(),
    FILE_WRITE
  );

  if (!archivo) {

    Serial.println("ERROR: No se pudo crear el archivo CSV.");

    littleFSIniciado = false;

    return;

  }

  // Encabezado CSV
  archivo.println("timestamp,voltaje_sensor,presion_kpa");

  archivo.close();

  Serial.println("Archivo CSV creado correctamente.");

  // ========================================
  // INFORMACIÓN DE ALMACENAMIENTO
  // ========================================

  Serial.printf(
    "Capacidad LittleFS: %u bytes\n",
    (unsigned int)LittleFS.totalBytes()
  );

  Serial.printf(
    "Espacio utilizado: %u bytes\n",
    (unsigned int)LittleFS.usedBytes()
  );

  Serial.printf(
    "Espacio disponible: %u bytes\n",
    (unsigned int)(
      LittleFS.totalBytes() - LittleFS.usedBytes()
    )
  );

  Serial.println("================================\n");

}

// ==========================================
// 3.3. REGISTRO HISTÓRICO EN LITTLEFS
// ==========================================

void registrarLittleFS() {

  if (!littleFSIniciado) return;

  // Obtener timestamp Unix del reloj interno
  // No depende de que NTP haya sincronizado.

  time_t timestamp = time(nullptr);

  // Abrir archivo en modo agregar
  File archivo = LittleFS.open(
    archivoCSV.c_str(),
    FILE_APPEND
  );

  if (!archivo) {

    logPrintln("ERROR: No se pudo abrir archivo LittleFS.");

    return;

  }

  // Registrar los datos en el orden definido
  int resultado = archivo.printf(
    "%lld,%.3f,%.3f\n",
    (long long)timestamp,
    voltajeSensor,
    presion
  );

  archivo.close();

  if (resultado > 0) {

    logPrint("LittleFS registro guardado: ");

    logPrintln(
      String((long long)timestamp) + "," +
      String(voltajeSensor, 3) + "," +
      String(presion, 3)
    );

  } else {

    logPrintln("ERROR: Fallo al escribir registro LittleFS.");

  }

}

// ==========================================
// 4. CONFIGURACIÓN NTP
// ==========================================

// Colombia: UTC-5, sin horario de verano.

const long GMT_OFFSET_SEC = -5 * 3600;
const int DAYLIGHT_OFFSET_SEC = 0;

bool ntpConfigurado = false;
bool ntpConfirmadoEnConexion = false;

// ==========================================
// 4.1. SINCRONIZACIÓN NTP
// ==========================================

void gestionarNTP() {

  // No detener el registro si no existe Wi-Fi
  if (WiFi.status() != WL_CONNECTED) {

    return;

  }

  // Solicitar sincronización cuando exista conexión Wi-Fi
  if (!ntpConfigurado) {

    configTime(
      GMT_OFFSET_SEC,
      DAYLIGHT_OFFSET_SEC,
      "pool.ntp.org",
      "time.nist.gov",
      "time.google.com"
    );

    ntpConfigurado = true;

    logPrintln("Solicitud de sincronizacion NTP enviada.");

  }

  // Comprobar si existe una fecha válida
  time_t ahora = time(nullptr);

  if (ahora >= 1700000000 && !ntpConfirmadoEnConexion) {

    ntpConfirmadoEnConexion = true;

    struct tm tiempo;

    if (getLocalTime(&tiempo, 100)) {

      char fechaHora[30];

      strftime(
        fechaHora,
        sizeof(fechaHora),
        "%Y-%m-%d %H:%M:%S",
        &tiempo
      );

      logPrintln("Reloj con fecha valida. Sincronizacion NTP disponible.");
      logPrintln("Fecha y hora local: " + String(fechaHora));

    }

  }

}

// ==========================================
// 4.2. GESTIÓN DE CONEXIÓN WI-FI
// ==========================================

bool estadoWiFiAnterior = false;

unsigned long tUltimoIntentoWiFi = 0;

const unsigned long intervaloReintentoWiFi = 10000;

// Mostrar información de la conexión Wi-Fi

void mostrarInformacionWiFi() {

  Serial.println("\n================================");
  Serial.println("WIFI CONECTADO CORRECTAMENTE");
  Serial.println("================================");

  Serial.print("SSID: ");
  Serial.println(WiFi.SSID());

  Serial.print("Direccion IP: ");
  Serial.println(WiFi.localIP());

  Serial.print("Gateway: ");
  Serial.println(WiFi.gatewayIP());

  Serial.print("Mascara de subred: ");
  Serial.println(WiFi.subnetMask());

  Serial.print("DNS: ");
  Serial.println(WiFi.dnsIP());

  Serial.print("Direccion MAC: ");
  Serial.println(WiFi.macAddress());

  Serial.print("Intensidad de senal RSSI: ");
  Serial.print(WiFi.RSSI());
  Serial.println(" dBm");

  Serial.println("================================\n");

}

// Gestionar conexión y reconexión Wi-Fi

void gestionarWiFi() {

  if (WiFi.status() == WL_CONNECTED) {

    // Detectar nueva conexión
    if (!estadoWiFiAnterior) {

      estadoWiFiAnterior = true;

      mostrarInformacionWiFi();

    }

  } else {

    // Detectar pérdida de conexión
    if (estadoWiFiAnterior) {

      Serial.println("\nAVISO: Se perdio la conexion Wi-Fi.");

      estadoWiFiAnterior = false;

      // Permitir nueva solicitud NTP
      ntpConfigurado = false;
      ntpConfirmadoEnConexion = false;

    }

    // Intentar reconectar cada 10 segundos
    unsigned long ahora = millis();

    if (ahora - tUltimoIntentoWiFi >= intervaloReintentoWiFi) {

      tUltimoIntentoWiFi = ahora;

      Serial.print("Wi-Fi no conectado. Estado: ");
      Serial.println((int)WiFi.status());

      Serial.println("Intentando reconectar...");

      WiFi.reconnect();

    }

  }

}

// ==========================================
// 5. TIEMPOS NO BLOQUEANTES
// ==========================================

unsigned long tAnteriorMedicion = 0;
unsigned long tAnteriorPublicacion = 0;
unsigned long tAnteriorReconexion = 0;

const unsigned long intervaloMedicion = 1000;
const unsigned long intervaloPublicacion = 15000;
const unsigned long intervaloReconexion = 5000;

// ==========================================
// 5.1. VERIFICACIÓN DE PARTICIONES
// ==========================================

void verificarParticiones() {

  Serial.println("\n================================");
  Serial.println("TABLA DE PARTICIONES DEL ESP32");
  Serial.println("================================");

  esp_partition_iterator_t iterator = esp_partition_find(
    ESP_PARTITION_TYPE_ANY,
    ESP_PARTITION_SUBTYPE_ANY,
    NULL
  );

  while (iterator != NULL) {

    const esp_partition_t* partition = esp_partition_get(iterator);

    Serial.printf(
      "Nombre: %s | Direccion: 0x%06X | Tamano: 0x%06X | %u bytes\n",
      partition->label,
      (unsigned int)partition->address,
      (unsigned int)partition->size,
      (unsigned int)partition->size
    );

    iterator = esp_partition_next(iterator);

  }

  Serial.println("================================\n");

}

// ==========================================
// 6. CONFIGURACIÓN INICIAL
// ==========================================

void setup() {

  Serial.begin(115200);

  delay(1000);

  // verificarParticiones();

  // ========================================
  // INICIALIZACIÓN BLUETOOTH CLASSIC
  // ========================================

  bluetoothIniciado = static_cast<bool>(
    SerialBT.begin(bluetooth_name)
  );

  if (bluetoothIniciado) {

    Serial.println("-----------------------------");
    Serial.println("Bluetooth Classic iniciado");

    Serial.print("Nombre Bluetooth: ");
    Serial.println(bluetooth_name);

  } else {

    Serial.println("ERROR: No se pudo iniciar Bluetooth.");
    Serial.println("Se continuara utilizando USB Serial y MQTT.");

  }

  // ========================================
  // CONFIGURACIÓN DEL ADC
  // ========================================

  analogReadResolution(12);

  analogSetPinAttenuation(PIN_SENSOR, ADC_11db);

  // ========================================
  // INICIALIZACIÓN LITTLEFS
  // ========================================

  iniciarLittleFS();

  // ========================================
  // INICIALIZACIÓN WI-FI
  // ========================================

  WiFi.mode(WIFI_STA);

  WiFi.setAutoReconnect(true);

  Serial.println("\n================================");
  Serial.println("INICIANDO CONEXION WIFI");
  Serial.println("================================");

  Serial.print("SSID: ");
  Serial.println(ssid);

  WiFi.begin(ssid, password);

  Serial.println("Solicitud de conexion Wi-Fi enviada.");

  // ========================================
  // CONFIGURACIÓN MQTT
  // ========================================

  client.setServer(mqtt_server, mqtt_port);

  // ========================================
  // INFORMACIÓN GENERAL DEL SISTEMA
  // ========================================

  logPrintln("-----------------------------");
  logPrintln("MONITOREO DE PRESION DIFERENCIAL + IoT");

  #if defined(NODO_EMULADOR)

    logPrintln("MODO: NODO_EMULADOR | Potenciometro B10K");

  #elif defined(NODO_SENSOR)

    logPrintln("MODO: NODO_SENSOR | MPX5010DP");

  #endif

  logPrintln("GPIO34");
  logPrintln("-----------------------------");

}

// ==========================================
// 7. RECONEXIÓN MQTT
// ==========================================

void reconectarMQTT() {

  if (WiFi.status() != WL_CONNECTED) return;

  if (!client.connected()) {

    unsigned long ahora = millis();

    if (ahora - tAnteriorReconexion >= intervaloReconexion) {

      tAnteriorReconexion = ahora;

      logPrintln("Intentando conectar a Ubidots MQTT...");

      String clientId = "ESP32-Univalle-" +
                        String(random(0xffff), HEX);

      if (client.connect(clientId.c_str(), UBIDOTS_TOKEN, "")) {

        logPrintln("¡Conectado a Ubidots!");

      } else {

        logPrint("Error MQTT, rc=");
        logPrintln(String(client.state()));

      }

    }

  } else {

    client.loop();

  }

}

// ==========================================
// 8. ADQUISICIÓN Y PROCESAMIENTO DEL SENSOR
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

  // Cálculo del nivel de agua comentado
  // nivel_cm = (presion * 1000.0 / (DENSIDAD * GRAVEDAD)) * 100.0;

  // ========================================
  // VISUALIZACIÓN SERIAL USB
  // ========================================

  logPrintln("-----------------------------");

  #if defined(NODO_EMULADOR)

    char mensajeADC[100];

    snprintf(
      mensajeADC,
      sizeof(mensajeADC),
      "ADC real: %.3f V | ADC utilizado: %.3f V",
      voltajeADC_real,
      voltajeADC
    );

    logPrintln(String(mensajeADC));

  #else

    char mensajeADC[50];

    snprintf(
      mensajeADC,
      sizeof(mensajeADC),
      "ADC: %.3f V",
      voltajeADC
    );

    logPrintln(String(mensajeADC));

  #endif

  char mensajeMedicion[100];

  snprintf(
    mensajeMedicion,
    sizeof(mensajeMedicion),
    "Voltaje sensor: %.3f V | Presion: %.3f kPa",
    voltajeSensor,
    presion
  );

  logPrintln(String(mensajeMedicion));

  if (presion < 0 || presion > 10) {

    logPrintln("AVISO: fuera del rango 0-10 kPa");

  }

}

// ==========================================
// 9. LOOP PRINCIPAL
// ==========================================

void loop() {

  unsigned long ahora = millis();

  // 1. Adquisición local y Bluetooth cada segundo

  if (ahora - tAnteriorMedicion >= intervaloMedicion) {

    tAnteriorMedicion = ahora;

    medirSensor();

    // Telemetría estructurada para Seriport
    enviarDatosBluetooth();

  }

  // 2. Gestionar conexión Wi-Fi

  gestionarWiFi();

  // 3. Gestionar sincronización NTP

  gestionarNTP();

  // 4. Reconexión automática MQTT

  reconectarMQTT();

  // 5. Registro histórico LittleFS cada 5 segundos

  if (ahora - tAnteriorRegistro >= intervaloRegistro) {

    tAnteriorRegistro = ahora;

    registrarLittleFS();

  }

  // 6. Publicación JSON a Ubidots cada 15 segundos

  if (client.connected() &&
      (ahora - tAnteriorPublicacion >= intervaloPublicacion)) {

    tAnteriorPublicacion = ahora;

    StaticJsonDocument<256> doc;

    doc["presion_kpa"] = round(presion * 1000.0) / 1000.0;

    // doc["nivel_cm"] = round(nivel_cm * 100.0) / 100.0;

    doc["voltaje_sensor"] = round(voltajeSensor * 1000.0) / 1000.0;

    char payload[256];

    serializeJson(doc, payload);

    if (client.publish(mqtt_topic, payload)) {

      logPrint("JSON enviado a Ubidots: ");

      logPrintln(String(payload));

    }

  }

}
