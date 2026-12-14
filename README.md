# control-nivel-iot-univalle

Sistema IoT para el monitoreo y control de presión diferencial mediante un sensor MPX5010DP, con adquisición de datos en un ESP32, visualización local por Bluetooth, almacenamiento histórico en la nube y memoria flash.

El sistema permite operar de manera autónoma cuando no hay conectividad a Internet, conservando las mediciones localmente y reanudando las comunicaciones remotas cuando la conexión está disponible.

## Dashboard

[Ver Dashboard en tiempo real (Ubidots)](https://stem.ubidots.com/app/dashboards/public/dashboard/ygjB6hnLKC0btwvDato3raa1gh1TcLy2?navbar=true&contextbar=false&layersBar=false)

## 1. Arquitectura general del sistema

El sistema está compuesto por los siguientes elementos:

- **Nodo de adquisición:** FireBeetle 2 ESP32-E, encargado de adquirir y procesar las señales del sensor de presión diferencial MPX5010DP.
- **Sensor:** MPX5010DP, utilizado para medir la presión diferencial en un rango de 0 a 10 kPa.
- **Modo emulador:** permite simular la señal del sensor mediante un potenciómetro B10K, facilitando las pruebas y validaciones del sistema.
- **Comunicación Bluetooth Classic:** transmite las mediciones en tiempo real a un dispositivo Android.
- **Almacenamiento local:** LittleFS almacena el histórico de mediciones en archivos CSV dentro de la memoria flash del ESP32.
- **Comunicación MQTT:** transmite las variables de telemetría hacia Ubidots STEM.
- **Almacenamiento remoto:** un script en Python recibe los mensajes MQTT y los registra en una base de datos PostgreSQL alojada en Supabase.

## 2. Adquisición y procesamiento de datos

El ESP32 realiza la adquisición de la señal analógica del sensor mediante el ADC.

La lectura se procesa utilizando un promedio de 30 muestras para reducir las fluctuaciones de la señal.

### Parámetros de adquisición

| Parámetro | Configuración |
| :--- | :--- |
| Microcontrolador | FireBeetle 2 ESP32-E |
| Sensor | MPX5010DP |
| Pin ADC | GPIO 34 |
| Número de muestras | 30 |
| Intervalo de adquisición | 1000 ms |
| Rango de presión | 0–10 kPa |
| Unidad de presión | kPa |

En el modo emulador se utiliza un potenciómetro B10K conectado a la entrada analógica. La señal se limita al voltaje máximo de referencia establecido para reproducir el comportamiento del sensor real.

## 3. Comunicación Bluetooth Classic

El ESP32 utiliza Bluetooth Classic mediante el perfil Serial Port Profile (SPP), permitiendo visualizar las mediciones desde aplicaciones Android compatibles con comunicación serial Bluetooth.

**Nombre del dispositivo:** `ESP32-PRESION`

**Frecuencia de transmisión:** 1000 ms (1 segundo).

### Formato de transmisión

Los datos se envían en formato de texto plano, separados por comas:

```text
voltaje_sensor=2.097,presion_kpa=4.625
```

Esta estructura permite utilizar aplicaciones de terminal Bluetooth y herramientas de visualización gráfica que admitan comunicación serial.

## 4. Almacenamiento local mediante LittleFS

El ESP32 utiliza LittleFS para conservar un histórico de las mediciones en su memoria flash, independientemente de la disponibilidad de Wi-Fi o de los servicios en la nube.

### Configuración

| Parámetro | Configuración |
| :--- | :--- |
| Sistema de archivos | LittleFS |
| Partición utilizada | SPIFFS (etiqueta de partición) |
| Capacidad de partición | 1 MiB |
| Frecuencia de registro | 5000 ms (5 segundos) |
| Formato | CSV |

### Estructura del archivo CSV

```csv
timestamp,voltaje_sensor,presion_kpa
```

Cada registro contiene:

| Columna | Descripción |
| :--- | :--- |
| `timestamp` | Marca de tiempo Unix UTC |
| `voltaje_sensor` | Voltaje calculado de la señal del sensor |
| `presion_kpa` | Presión diferencial calculada en kPa |

### Nomenclatura de archivos

Cuando el ESP32 dispone de una fecha válida obtenida mediante NTP, genera archivos con la siguiente nomenclatura:

```text
historico_presion_YYYYMMDD_HHMMSS.csv
```

Si no dispone de una fecha válida al iniciar, utiliza nombres secuenciales:

```text
historico_presion_sin_timestamp_01.csv
historico_presion_sin_timestamp_02.csv
```

La nomenclatura se establece una sola vez al inicio de cada ejecución. Si la sincronización NTP ocurre posteriormente, los registros nuevos incorporan marcas de tiempo válidas, pero el nombre del archivo no cambia.

**Protección de históricos:** el sistema evita el formateo automático de LittleFS después de su inicialización inicial, con el propósito de proteger los archivos almacenados ante errores de montaje.

## 5. Comunicación Wi-Fi, NTP y MQTT

El ESP32 utiliza Wi-Fi para sincronizar su reloj mediante NTP y transmitir las mediciones a Ubidots STEM mediante MQTT.

### Configuración MQTT

| Parámetro | Configuración |
| :--- | :--- |
| Broker | `industrial.api.ubidots.com` |
| Puerto | `1883` |
| Topic de publicación | `/v1.6/devices/esp32-univalle` |
| QoS | `0` |
| Frecuencia de publicación | 15000 ms (15 segundos) |
| Cliente MQTT | PubSubClient |

### Estructura del payload JSON

```json
{
  "presion_kpa": 4.625,
  "voltaje_sensor": 2.097
}
```

Los valores numéricos se publican con tres cifras decimales.

### Sincronización NTP

El sistema utiliza Network Time Protocol (NTP) para obtener la fecha y hora de referencia.

La configuración horaria corresponde a Colombia:

- Zona horaria: UTC-5.
- Desfase: `GMT_OFFSET_SEC = -5 * 3600`.
- Las marcas de tiempo almacenadas en CSV corresponden a Unix UTC.

## 6. Gestión de conectividad y operación autónoma

El sistema está diseñado para continuar adquiriendo y almacenando datos incluso cuando no dispone de conectividad remota.

Durante el arranque se inicia Bluetooth y posteriormente se dispone de una ventana global de hasta 20 segundos para establecer los servicios Wi-Fi, NTP y MQTT.

Si los servicios se encuentran disponibles antes de finalizar la ventana, el proceso continúa inmediatamente. Si alguno falla, el ESP32 continúa su operación en modo autónomo.

### Frecuencias de ejecución

| Proceso | Intervalo |
| :--- | :--- |
| Adquisición del sensor | 1 segundo |
| Transmisión Bluetooth | 1 segundo |
| Registro en LittleFS | 5 segundos |
| Publicación MQTT | 15 segundos |
| Reintento de conexión Wi-Fi | 15 segundos |
| Reintento de conexión MQTT | 5 segundos |

Los procesos de reconexión no deben detener la adquisición de datos, la transmisión Bluetooth ni el almacenamiento local.

## 7. Almacenamiento remoto en PostgreSQL / Supabase

Los mensajes publicados por el ESP32 mediante MQTT son recibidos por un script puente desarrollado en Python:

```text
puente_mqtt_db.py
```

Este servicio se suscribe al tópico de telemetría de Ubidots y almacena los registros recibidos en una base de datos PostgreSQL alojada en Supabase.

### Flujo de información

```text
MPX5010DP / Potenciómetro
          |
          v
    ESP32 FireBeetle
          |
          +------ Bluetooth Classic ------> Android
          |
          +------ LittleFS ---------------> Archivos CSV
          |
          +------ Wi-Fi / MQTT -----------> Ubidots STEM
                                                |
                                                v
                                         puente_mqtt_db.py
                                                |
                                                v
                                          PostgreSQL
                                           (Supabase)
```

### Tabla de almacenamiento

La tabla utilizada por el puente MQTT es:

`historico_presion`

| Columna | Tipo de dato | Descripción |
| :--- | :--- | :--- |
| `id` | `int8` (PK) | Identificador autoincremental del registro. |
| `nodo_origen` | `text` | Identificador del microcontrolador (`ESP32-Univalle`). |
| `presion_diferencial` | `numeric` | Lectura del sensor MPX5010DP en kilopascales. |
| `unidad` | `text` | Unidad de medida (`kPa`). |
| `estado` | `text` | Clasificación automática (`Normal` entre 0–10 kPa, `Alerta` fuera de rango). |
| `fecha_registro` | `timestamptz` | Marca de tiempo automática de inserción. |

### Seguridad y configuración

Las credenciales de conexión se almacenan en archivos de configuración locales y no deben publicarse en el repositorio.

Se recomienda:

- Utilizar variables de entorno para almacenar credenciales.
- Excluir `.env` y `credentials.h` mediante `.gitignore`.
- No incluir tokens de Ubidots ni contraseñas de Supabase en el código publicado.
- Utilizar un usuario de base de datos con permisos limitados a las operaciones requeridas por el puente.

## 8. Tecnologías y herramientas

| Componente | Tecnología |
| :--- | :--- |
| Microcontrolador | FireBeetle 2 ESP32-E |
| Programación del nodo | Arduino IDE |
| Framework | ESP32 Arduino Core 3.3.8 |
| Sensor | MPX5010DP |
| Comunicación local | Bluetooth Classic (SPP) |
| Comunicación remota | Wi-Fi / MQTT |
| Plataforma IoT | Ubidots STEM |
| Almacenamiento local | LittleFS |
| Formato histórico | CSV |
| Sincronización horaria | NTP |
| Puente de comunicación | Python |
| Base de datos | PostgreSQL |
| Plataforma de base de datos | Supabase |
| Control de versiones | Git / GitHub |

## 9. Consideraciones para instalación y ejecución

1. Instalar Arduino IDE y configurar el soporte para ESP32.
2. Seleccionar la placa FireBeetle 2 ESP32-E.
3. Mantener la versión ESP32 Arduino Core 3.3.8.
4. Seleccionar la partición `Huge APP (3MB No OTA/1MB SPIFFS)`.
5. Configurar las credenciales de Wi-Fi y el token de Ubidots en `credentials.h`.
6. Verificar que `credentials.h` esté excluido del control de versiones.
7. Cargar el firmware al ESP32.
8. Conectar un dispositivo Android al Bluetooth `ESP32-PRESION` para visualizar las mediciones.
9. Verificar la recepción de telemetría en el dashboard de Ubidots.
10. Ejecutar `puente_mqtt_db.py` para almacenar los datos en Supabase.

**Importante:** la disponibilidad de Wi-Fi, NTP, MQTT o Supabase no es un requisito para que el nodo continúe adquiriendo y almacenando mediciones localmente.