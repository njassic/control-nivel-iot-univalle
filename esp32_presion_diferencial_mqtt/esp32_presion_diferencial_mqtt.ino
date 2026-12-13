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

#define NODO_EMULADOR
// #define NODO_SENSOR

#if defined(NODO_EMULADOR) && defined(NODO_SENSOR)
  #error "ERROR: Seleccione solamente un tipo de nodo."
#elif !defined(NODO_EMULADOR) && !defined(NODO_SENSOR)
  #error "ERROR: Debe seleccionar NODO_EMULADOR o NODO_SENSOR."
#endif

// ==========================================
// 1. CONFIGURACIÓN DEL SENSOR
// ==========================================

const int PIN_SENSOR = 34;
const float R1 = 22000.0;
const float R2 = 15000.0;
const float VS = 5.0;
const float DENSIDAD = 1000.0;
const float GRAVEDAD = 9.80665;
const int NUM_MUESTRAS = 30;
const float VOLTAJE_ADC_MAX = 1.905;

float voltajeADC = 0.0;
float voltajeADC_real = 0.0;
float voltajeSensor = 0.0;
float presion = 0.0;

// float nivel_cm = 0.0;

// ==========================================
// 2. MQTT / UBIDOTS
// ==========================================

const char* mqtt_server = "industrial.api.ubidots.com";
const int mqtt_port = 1883;
const char* mqtt_topic = "/v1.6/devices/esp32-univalle";

WiFiClient espClient;
PubSubClient client(espClient);

// ==========================================
// 2.1. BLUETOOTH CLASSIC
// ==========================================

BluetoothSerial SerialBT;
const char* bluetooth_name = "ESP32-PRESION";
bool bluetoothIniciado = false;

// ==========================================
// 2.2. SALIDA SERIAL USB
// ==========================================

void logPrint(const String& mensaje) {
  Serial.print(mensaje);
}

void logPrintln(const String& mensaje) {
  Serial.println(mensaje);
}

// ==========================================
// 3. TIEMPOS Y ESTADOS DE CONECTIVIDAD
// ==========================================

const unsigned long tiempoMaximoInicializacion = 20000;

const unsigned long intervaloReintentoWiFi = 15000;
const unsigned long intervaloReconexionMQTT = 5000;
const unsigned long intervaloMQTTInicial = 1000;

const long GMT_OFFSET_SEC = -5 * 3600;
const int DAYLIGHT_OFFSET_SEC = 0;

bool ntpConfigurado = false;
bool ntpSincronizado = false;
bool estadoWiFiAnterior = false;

unsigned long tUltimoIntentoWiFi = 0;
unsigned long tAnteriorReconexionMQTT = 0;

// ==========================================
// 4. LITTLEFS
// ==========================================

String archivoCSV;
bool littleFSIniciado = false;
Preferences preferencias;

unsigned long tAnteriorRegistro = 0;
const unsigned long intervaloRegistro = 5000;

// ==========================================
// 5. INTERVALOS DE OPERACIÓN
// ==========================================

unsigned long tAnteriorMedicion = 0;
unsigned long tAnteriorPublicacion = 0;

const unsigned long intervaloMedicion = 1000;
const unsigned long intervaloPublicacion = 15000;

// ==========================================
// 6. PROTOTIPOS
// ==========================================

void medirSensor();
void enviarDatosBluetooth();
void iniciarLittleFS();
void registrarLittleFS();
void listarArchivosLittleFS();
void gestionarWiFi();
void gestionarNTP();
void reconectarMQTT();
void mostrarInformacionWiFi();
void inicializarComunicaciones();
String generarNombreCSV();
void verificarParticiones();

// ==========================================
// 7. BLUETOOTH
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
// 8. INFORMACIÓN DE WI-FI
// ==========================================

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

// ==========================================
// 9. SINCRONIZACIÓN NTP
// ==========================================

void gestionarNTP() {
  if (WiFi.status() != WL_CONNECTED) {
    return;
  }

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

  time_t ahora = time(nullptr);

  if (ahora >= 1700000000 && !ntpSincronizado) {
    ntpSincronizado = true;

    struct tm tiempoLocal;
    if (localtime_r(&ahora, &tiempoLocal) != nullptr) {
      char fechaHora[30];

      strftime(
        fechaHora,
        sizeof(fechaHora),
        "%Y-%m-%d %H:%M:%S",
        &tiempoLocal
      );

      logPrintln("Reloj con fecha valida; NTP disponible.");
      logPrintln("Fecha y hora local: " + String(fechaHora));
    }
  }
}

// ==========================================
// 10. RECONEXIÓN WI-FI
// ==========================================

void gestionarWiFi() {
  if (WiFi.status() == WL_CONNECTED) {
    if (!estadoWiFiAnterior) {
      estadoWiFiAnterior = true;
      mostrarInformacionWiFi();
    }
  } else {
    if (estadoWiFiAnterior) {
      Serial.println("\nAVISO: Se perdio la conexion Wi-Fi.");
      estadoWiFiAnterior = false;
      ntpConfigurado = false;
    }

    unsigned long ahora = millis();

    if (ahora - tUltimoIntentoWiFi >= intervaloReintentoWiFi) {
      tUltimoIntentoWiFi = ahora;

      Serial.print("Wi-Fi no conectado. Estado: ");
      Serial.println((int)WiFi.status());

      Serial.println("Intentando reconectar Wi-Fi...");
      WiFi.reconnect();
    }
  }
}

// ==========================================
// 11. CONEXIÓN MQTT
// ==========================================

bool intentarConexionMQTT() {
  if (WiFi.status() != WL_CONNECTED) {
    return false;
  }

  if (client.connected()) {
    return true;
  }

  String clientId = "ESP32-Univalle-" +
                    String((uint32_t)ESP.getEfuseMac(), HEX);

  logPrintln("Intentando conectar a Ubidots MQTT...");

  if (client.connect(clientId.c_str(), UBIDOTS_TOKEN, "")) {
    logPrintln("¡Conectado a Ubidots MQTT!");
    return true;
  }

  logPrint("Error MQTT, rc=");
  logPrintln(String(client.state()));

  return false;
}

void reconectarMQTT() {
  if (WiFi.status() != WL_CONNECTED) {
    return;
  }

  if (client.connected()) {
    client.loop();
    return;
  }

  unsigned long ahora = millis();

  if (ahora - tAnteriorReconexionMQTT >= intervaloReconexionMQTT) {
    tAnteriorReconexionMQTT = ahora;
    intentarConexionMQTT();
  }
}

// ==========================================
// 12. INICIALIZACIÓN DE COMUNICACIONES
// ==========================================

void inicializarComunicaciones() {
  Serial.println("\n================================");
  Serial.println("INICIALIZACION DE COMUNICACIONES");
  Serial.println("Tiempo maximo: 20 segundos");
  Serial.println("================================");

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);

  Serial.print("Conectando a Wi-Fi: ");
  Serial.println(ssid);

  WiFi.begin(ssid, password);

  const unsigned long inicio = millis();
  unsigned long tUltimoIntentoMQTTInicial = 0;

  while (millis() - inicio < tiempoMaximoInicializacion) {
    unsigned long ahora = millis();

    if (WiFi.status() == WL_CONNECTED) {
      if (!estadoWiFiAnterior) {
        estadoWiFiAnterior = true;
        mostrarInformacionWiFi();
      }

      gestionarNTP();

      if (!client.connected() &&
          (tUltimoIntentoMQTTInicial == 0 ||
           ahora - tUltimoIntentoMQTTInicial >= intervaloMQTTInicial)) {
        tUltimoIntentoMQTTInicial = ahora;
        intentarConexionMQTT();
      }

      if (client.connected()) {
        client.loop();
      }

      if (WiFi.status() == WL_CONNECTED &&
          ntpSincronizado &&
          client.connected()) {
        Serial.println("Wi-Fi, NTP y MQTT listos.");
        break;
      }
    } else {
      if (estadoWiFiAnterior) {
        Serial.println("Se perdio Wi-Fi durante la inicializacion.");
        estadoWiFiAnterior = false;
        ntpConfigurado = false;
      }
    }

    delay(50);
  }

  const unsigned long duracion = millis() - inicio;

  Serial.println("\n===== RESULTADO DE INICIALIZACION =====");

  Serial.print("Tiempo transcurrido: ");
  Serial.print(duracion);
  Serial.println(" ms");

  Serial.print("Wi-Fi: ");
  Serial.println(
    WiFi.status() == WL_CONNECTED ? "CONECTADO" : "NO CONECTADO"
  );

  Serial.print("NTP: ");
  Serial.println(ntpSincronizado ? "FECHA VALIDA" : "SIN SINCRONIZAR");

  Serial.print("MQTT: ");
  Serial.println(client.connected() ? "CONECTADO" : "NO CONECTADO");

  if (WiFi.status() == WL_CONNECTED &&
      ntpSincronizado &&
      client.connected()) {
    Serial.println("Inicializacion completa antes del tiempo limite.");
  } else {
    Serial.println("Finalizo la ventana inicial; se continuara en modo autonomo.");
  }

  Serial.println("=======================================\n");

  tUltimoIntentoWiFi = millis();
  tAnteriorReconexionMQTT = millis();
}

// ==========================================
// 13. GENERACIÓN DEL NOMBRE CSV
// ==========================================

String generarNombreCSV() {
  if (ntpSincronizado) {
    time_t ahora = time(nullptr);
    struct tm tiempoLocal;

    if (ahora >= 1700000000 &&
        localtime_r(&ahora, &tiempoLocal) != nullptr) {
      char base[64];

      strftime(
        base,
        sizeof(base),
        "/historico_presion_%Y%m%d_%H%M%S.csv",
        &tiempoLocal
      );

      String nombreBase(base);

      if (!LittleFS.exists(nombreBase.c_str())) {
        return nombreBase;
      }

      // Si ya existe el nombre del mismo segundo, agregar sufijo
      // para no sobrescribir un archivo anterior.
      String marcaTiempo = nombreBase.substring(
        String("/historico_presion_").length(),
        nombreBase.length() - String(".csv").length()
      );

      for (unsigned int numero = 1; numero < 1000000; numero++) {
        char alternativo[80];

        snprintf(
          alternativo,
          sizeof(alternativo),
          "/historico_presion_%s_%02u.csv",
          marcaTiempo.c_str(),
          numero
        );

        if (!LittleFS.exists(alternativo)) {
          return String(alternativo);
        }
      }
    }
  }

  // Sin fecha válida al finalizar la ventana inicial:
  // usar secuencia consecutiva durante toda esta ejecución.
  for (unsigned int numero = 1; numero < 1000000; numero++) {
    char nombre[70];

    snprintf(
      nombre,
      sizeof(nombre),
      "/historico_presion_sin_timestamp_%02u.csv",
      numero
    );

    if (!LittleFS.exists(nombre)) {
      return String(nombre);
    }
  }

  return "";
}

// ==========================================
// 14. INICIALIZACIÓN DE LITTLEFS
// ==========================================

void iniciarLittleFS() {
  Serial.println("\n================================");
  Serial.println("INICIALIZANDO LITTLEFS");
  Serial.println("================================");

  bool nvsDisponible = preferencias.begin("littlefs_cfg", false);
  bool littleFSInicializado = false;

  if (nvsDisponible) {
    littleFSInicializado = preferencias.getBool("inicializado", false);
  } else {
    Serial.println("AVISO: No se pudo acceder a NVS.");
    Serial.println("No se autorizara un formateo automatico.");
  }

  // Montar sin formatear en el primer intento.
  littleFSIniciado = LittleFS.begin(false);

  if (!littleFSIniciado) {
    if (nvsDisponible && !littleFSInicializado) {
      Serial.println("Primera inicializacion de LittleFS.");
      Serial.println("Intentando formatear la particion...");

      if (LittleFS.format()) {
        Serial.println("Particion LittleFS formateada correctamente.");
        littleFSIniciado = LittleFS.begin(false);
      } else {
        Serial.println("ERROR: No se pudo formatear LittleFS.");
      }
    } else {
      Serial.println("ERROR: LittleFS no pudo montarse.");
      Serial.println("No se formateara para proteger los historicos.");
    }
  }

  if (!littleFSIniciado) {
    if (nvsDisponible) {
      preferencias.end();
    }

    Serial.println("LittleFS no esta disponible. Se continuara sin registro local.");
    return;
  }

  Serial.println("LittleFS montado correctamente.");

  // Un fallo al escribir el indicador NVS no invalida un montaje
  // de LittleFS que ya se realizó correctamente.
  if (nvsDisponible) {
    if (!preferencias.putBool("inicializado", true)) {
      Serial.println("AVISO: No se pudo actualizar el indicador NVS.");
    }

    preferencias.end();
  }

  // El nombre se selecciona una sola vez por ejecución.
  archivoCSV = generarNombreCSV();

  if (archivoCSV.length() == 0) {
    Serial.println("ERROR: No se pudo asignar nombre al CSV.");
    littleFSIniciado = false;
    return;
  }

  Serial.print("Archivo historico asignado: ");
  Serial.println(archivoCSV);

  File archivo = LittleFS.open(archivoCSV.c_str(), FILE_WRITE);

  if (!archivo) {
    Serial.println("ERROR: No se pudo crear el archivo CSV.");
    littleFSIniciado = false;
    return;
  }

  archivo.println("timestamp,voltaje_sensor,presion_kpa");
  archivo.close();

  Serial.println("Archivo CSV creado correctamente.");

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
    (unsigned int)(LittleFS.totalBytes() - LittleFS.usedBytes())
  );

  Serial.println("================================\n");
}

// ==========================================
// 15. REGISTRO HISTÓRICO EN LITTLEFS
// ==========================================

void registrarLittleFS() {
  if (!littleFSIniciado || archivoCSV.length() == 0) {
    return;
  }

  time_t timestamp = time(nullptr);

  File archivo = LittleFS.open(archivoCSV.c_str(), FILE_APPEND);

  if (!archivo) {
    logPrintln("ERROR: No se pudo abrir archivo LittleFS.");
    return;
  }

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
// 16. LISTAR ARCHIVOS LITTLEFS
// ==========================================

void listarArchivosLittleFS() {
  if (!littleFSIniciado) {
    Serial.println("LittleFS no esta disponible.");
    return;
  }

  Serial.println("\n===== ARCHIVOS LITTLEFS =====");

  File raiz = LittleFS.open("/");

  if (!raiz || !raiz.isDirectory()) {
    Serial.println("ERROR: No se pudo abrir la raiz.");
    return;
  }

  File archivo = raiz.openNextFile();

  while (archivo) {
    Serial.print("Archivo: ");
    Serial.print(archivo.name());

    Serial.print(" | Tamano: ");
    Serial.print(archivo.size());

    Serial.println(" bytes");

    archivo = raiz.openNextFile();
  }

  raiz.close();

  Serial.println("=============================\n");
}

// ==========================================
// 17. VERIFICACIÓN DE PARTICIONES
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
// 18. ADQUISICIÓN Y PROCESAMIENTO DEL SENSOR
// ==========================================

void medirSensor() {
  float suma_mV = 0;

  for (int i = 0; i < NUM_MUESTRAS; i++) {
    suma_mV += analogReadMilliVolts(PIN_SENSOR);
    delay(5);
  }

  voltajeADC_real = (suma_mV / NUM_MUESTRAS) / 1000.0;
  voltajeADC = voltajeADC_real;

  #if defined(NODO_EMULADOR)
    if (voltajeADC > VOLTAJE_ADC_MAX) {
      voltajeADC = VOLTAJE_ADC_MAX;
    }
  #endif

  voltajeSensor = voltajeADC * (R1 + R2) / R2;
  presion = ((voltajeSensor / VS) - 0.04) / 0.09;

  // nivel_cm = (presion * 1000.0 / (DENSIDAD * GRAVEDAD)) * 100.0;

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
// 19. CONFIGURACIÓN INICIAL
// ==========================================

void setup() {
  Serial.begin(115200);
  delay(1000);

  // verificarParticiones();

  // Bluetooth se inicia antes de intentar la conectividad.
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
  }

  analogReadResolution(12);
  analogSetPinAttenuation(PIN_SENSOR, ADC_11db);

  client.setServer(mqtt_server, mqtt_port);
  espClient.setConnectionTimeout(1000);
  client.setSocketTimeout(1);

  // Ventana de conectividad: máximo 20 segundos.
  inicializarComunicaciones();

  // LittleFS se inicializa después de la ventana de comunicaciones.
  iniciarLittleFS();
  listarArchivosLittleFS();

  logPrintln("-----------------------------");
  logPrintln("MONITOREO DE PRESION DIFERENCIAL + IoT");

  #if defined(NODO_EMULADOR)
    logPrintln("MODO: NODO_EMULADOR | Potenciometro B10K");
  #elif defined(NODO_SENSOR)
    logPrintln("MODO: NODO_SENSOR | MPX5010DP");
  #endif

  logPrintln("GPIO34");
  logPrintln("-----------------------------");

  // Primera adquisición inmediatamente después de crear el CSV.
  medirSensor();
  enviarDatosBluetooth();

  unsigned long ahora = millis();

  tAnteriorMedicion = ahora;
  tAnteriorRegistro = ahora;
  tAnteriorPublicacion = ahora;

  logPrintln("Adquisicion de datos iniciada.");
}

// ==========================================
// 20. LOOP PRINCIPAL
// ==========================================

void loop() {
  unsigned long ahora = millis();

  // Adquisición y Bluetooth cada segundo.
  if (ahora - tAnteriorMedicion >= intervaloMedicion) {
    tAnteriorMedicion = ahora;
    medirSensor();
    enviarDatosBluetooth();
  }

  // Gestionar Wi-Fi y NTP.
  gestionarWiFi();
  gestionarNTP();

  // Mantener la conexión MQTT.
  reconectarMQTT();

  // Registrar en LittleFS cada cinco segundos.
  if (ahora - tAnteriorRegistro >= intervaloRegistro) {
    tAnteriorRegistro = ahora;
    registrarLittleFS();
  }

  // Publicar en Ubidots cada quince segundos.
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