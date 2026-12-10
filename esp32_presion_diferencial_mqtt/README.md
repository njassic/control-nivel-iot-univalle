# ESP32 – Monitoreo de Presión Diferencial mediante MQTT

Sistema de adquisición, procesamiento y transmisión de presión diferencial utilizando un ESP32, con comunicación MQTT hacia la plataforma Ubidots STEM.

El proyecto permite trabajar con un sensor de presión diferencial MPX5010DP o con un potenciómetro B10K para emular su señal analógica.

---

## 1. Descripción del proyecto

El sistema implementa dos modalidades de funcionamiento:

- **NODO_SENSOR:** adquisición de la señal analógica de un sensor de presión diferencial MPX5010DP mediante un divisor de tensión.
- **NODO_EMULADOR:** generación de una señal analógica variable mediante un potenciómetro lineal B10K.

El ESP32 realiza la adquisición y el procesamiento local de las señales, calcula la presión diferencial y transmite los resultados mediante MQTT a Ubidots STEM.

## 2. Características principales

- Microcontrolador ESP32.
- Conversión analógica-digital de 12 bits.
- Promedio de 30 muestras por medición.
- Intervalo de adquisición de 1 segundo.
- Publicación MQTT cada 5 segundos.
- Reconexión automática al broker MQTT.
- Procesamiento local independiente de la disponibilidad de Internet.
- Selección del modo de operación mediante directivas del preprocesador.
- Separación de credenciales para proteger información sensible.
- Emulación de señales analógicas mediante potenciómetro B10K.

## 3. Hardware utilizado

### 3.1. Microcontrolador

- ESP32.
- Entrada analógica: GPIO34.

### 3.2. Sensor de presión diferencial MPX5010DP

En el modo `NODO_SENSOR`, se utiliza el MPX5010DP, alimentado a 5 V.

La salida del sensor se conecta al ADC del ESP32 mediante un divisor de tensión:

| Componente | Valor |
|---|---:|
| R1 | 22 kΩ |
| R2 | 15 kΩ |
| Alimentación del sensor | 5 V |
| Entrada ADC | GPIO34 |

El programa reconstruye el voltaje original del sensor mediante la relación del divisor de tensión.

### 3.3. Potenciómetro B10K

En el modo `NODO_EMULADOR`, se utiliza un potenciómetro lineal de 10 kΩ para generar una señal analógica variable.

**Conexiones:**

| Terminal del potenciómetro | Conexión ESP32 |
|---|---|
| Terminal izquierdo | GND |
| Terminal central (cursor) | GPIO34 |
| Terminal derecho | 3V3 |

El potenciómetro se conecta directamente al ADC, sin utilizar el divisor físico de tensión del sensor.

El programa limita el voltaje ADC utilizado en los cálculos a un máximo de 1.905 V. La lectura real se conserva para su visualización en el monitor serial.

## 4. Selección del modo de funcionamiento

La selección se realiza al inicio del archivo `esp32_presion_diferencial_mqtt.ino`.

**Modo emulador:**

```cpp
#define NODO_EMULADOR
// #define NODO_SENSOR
```

**Modo sensor:**

```cpp
// #define NODO_EMULADOR
#define NODO_SENSOR
```

Solamente debe habilitarse una de las dos definiciones.

El programa incluye una validación mediante el preprocesador para evitar que ambos modos estén activos simultáneamente o que ninguno esté seleccionado.

## 5. Procesamiento de las mediciones

### 5.1. Reconstrucción del voltaje del sensor

Se utiliza la relación del divisor de tensión:

\[
V_{sensor}=V_{ADC}\frac{R_1+R_2}{R_2}
\]

Donde:

- \(V_{sensor}\): voltaje reconstruido del sensor.
- \(V_{ADC}\): voltaje medido por el ADC.
- \(R_1\): resistencia de 22 kΩ.
- \(R_2\): resistencia de 15 kΩ.

En el modo emulador se utiliza la misma reconstrucción matemática, después de aplicar la saturación superior.

### 5.2. Cálculo de presión diferencial

Se utiliza la ecuación de transferencia del MPX5010DP:

\[
P=\frac{(V_{sensor}/V_S)-0.04}{0.09}
\]

Donde:

- \(P\): presión diferencial en kPa.
- \(V_{sensor}\): voltaje reconstruido.
- \(V_S\): alimentación del sensor, configurada en 5 V.

### 5.3. Cálculo del nivel equivalente

El programa también calcula una altura equivalente de columna de agua:

\[
h=\frac{P\cdot1000}{\rho g}\cdot100
\]

Donde:

- \(h\): altura equivalente en centímetros.
- \(P\): presión en kPa.
- \(\rho\): densidad del agua (1000 kg/m³).
- \(g\): gravedad (9.80665 m/s²).

Este resultado es una magnitud derivada matemáticamente de la presión, no una medición directa de nivel.

## 6. Comunicación MQTT con Ubidots STEM

El sistema utiliza los siguientes parámetros:

| Parámetro | Configuración |
|---|---|
| Broker MQTT | industrial.api.ubidots.com |
| Puerto | 1883 |
| Protocolo | MQTT |
| Plataforma | Ubidots STEM |
| Tópico | `/v1.6/devices/esp32-univalle` |
| Identificador del dispositivo | esp32-univalle |

Los datos se transmiten mediante mensajes JSON:

```json
{
  "presion_kpa": 0.000,
  "nivel_cm": 0.00,
  "voltaje_sensor": 0.000
}
```

Las variables publicadas son:

- `presion_kpa`: presión diferencial calculada en kPa.
- `nivel_cm`: altura equivalente de columna de agua en centímetros.
- `voltaje_sensor`: voltaje reconstruido del sensor en V.

La publicación se realiza cada 5 segundos, siempre que exista una conexión MQTT activa.

## 7. Configuración de credenciales

Para proteger la información sensible, las credenciales se almacenan en un archivo independiente llamado `credentials.h`.

Este archivo contiene los datos de conexión Wi-Fi y el token de autenticación de Ubidots.

### 7.1. Estructura de credentials.h

```cpp
#ifndef CREDENTIALS_H
#define CREDENTIALS_H

const char* ssid = "NOMBRE_DE_TU_WIFI";
const char* password = "CLAVE_DE_TU_WIFI";
const char* UBIDOTS_TOKEN = "TU_TOKEN";

#endif
```

### 7.2. Inclusión en el archivo principal

En `esp32_presion_diferencial_mqtt.ino` se incorpora el archivo mediante:

```cpp
#include "credentials.h"
```

De esta manera, el programa puede utilizar directamente las variables:

- `ssid`
- `password`
- `UBIDOTS_TOKEN`

No es necesario declarar nuevamente estas variables en el archivo principal.

**Importante:** `credentials.h` debe permanecer en la carpeta local del proyecto, pero no debe publicarse en GitHub.

## 8. Protección de archivos mediante .gitignore

El archivo `.gitignore` permite indicar a Git cuáles archivos y carpetas deben excluirse del seguimiento del repositorio.

Para este proyecto se utiliza la siguiente configuración:

```gitignore
# ==========================================
# CREDENCIALES Y CONFIGURACIONES SENSIBLES
# ==========================================

credentials.h
secrets.h
.env

# ==========================================
# ARCHIVOS TEMPORALES
# ==========================================

*.tmp
*.bak
```

### Archivos excluidos

| Archivo o patrón | Motivo |
|---|---|
| `credentials.h` | Protege credenciales Wi-Fi y token de Ubidots. |
| `secrets.h` | Evita publicar otros archivos de credenciales. |
| `.env` | Excluye archivos de variables de entorno. |
| `*.tmp` | Excluye archivos temporales. |
| `*.bak` | Excluye copias de respaldo. |

**Nota:** `.gitignore` no elimina archivos que ya estén siendo seguidos por Git. Si `credentials.h` ya fue agregado al repositorio, debe retirarse del seguimiento mediante:

```bash
git rm --cached credentials.h
```

Esto conserva el archivo en el equipo local.

Si las credenciales ya fueron publicadas, se recomienda cambiar la contraseña Wi-Fi si corresponde y revocar o regenerar el token de Ubidots.

## 9. Bibliotecas requeridas

Para compilar el proyecto se requieren:

| Biblioteca | Función |
|---|---|
| WiFi.h | Conectividad Wi-Fi del ESP32. |
| PubSubClient | Comunicación mediante MQTT. |
| ArduinoJson | Construcción y serialización de mensajes JSON. |

`WiFi.h` está incluida en el paquete de placas ESP32 para Arduino IDE.

Las bibliotecas PubSubClient y ArduinoJson pueden instalarse desde el Administrador de bibliotecas del Arduino IDE.

## 10. Parámetros de adquisición y comunicación

| Parámetro | Valor |
|---|---:|
| Resolución ADC | 12 bits |
| Atenuación ADC | 11 dB |
| Número de muestras | 30 |
| Retardo entre muestras | 5 ms |
| Intervalo de medición | 1000 ms |
| Intervalo de publicación MQTT | 5000 ms |
| Intervalo de reconexión MQTT | 5000 ms |
| Límite superior ADC del emulador | 1.905 V |

## 11. Instalación y ejecución

1. Clonar o descargar el repositorio.
2. Abrir la carpeta `esp32_presion_diferencial_mqtt` en Arduino IDE.
3. Crear el archivo local `credentials.h` utilizando la estructura indicada.
4. Configurar las credenciales de Wi-Fi y el token de Ubidots.
5. Seleccionar el modo de operación (`NODO_SENSOR` o `NODO_EMULADOR`).
6. Conectar el hardware correspondiente al GPIO34.
7. Seleccionar la placa ESP32 y el puerto COM.
8. Compilar y cargar el programa.
9. Abrir el monitor serial a 115200 baudios.
10. Verificar la conexión MQTT y la recepción de variables en Ubidots STEM.

## 12. Estructura del repositorio

```text
esp32_presion_diferencial_mqtt/
│
├── esp32_presion_diferencial_mqtt.ino  # Programa principal
├── credentials.h                       # Credenciales locales (no publicar)
├── .gitignore                           # Exclusión de archivos privados
└── README.md                            # Documentación del proyecto
```

El archivo `credentials.h` se crea localmente después de clonar el repositorio. No se incluye en GitHub.

## 13. Seguridad

- No publicar tokens de Ubidots.
- No publicar contraseñas de redes Wi-Fi.
- Mantener `credentials.h` excluido del seguimiento de Git.
- No compartir capturas de pantalla que expongan credenciales.
- Si un token se expone accidentalmente, revocarlo y generar uno nuevo.

---

**Nombre del proyecto:** esp32_presion_diferencial_mqtt  
**Microcontrolador:** ESP32  
**Lenguaje:** C++ (Arduino Framework)  
**Plataforma IoT:** Ubidots STEM  
**Protocolo de comunicación:** MQTT  
**Sensor:** MPX5010DP  
**Modo de emulación:** Potenciómetro B10K