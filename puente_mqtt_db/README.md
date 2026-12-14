# Puente MQTT: Ubidots a Supabase

Aplicación en Python que recibe mediciones de presión diferencial y
voltaje del sensor desde **Ubidots mediante MQTT**, sincroniza ambas
variables usando sus marcas de tiempo y almacena cada pareja de
mediciones en una tabla PostgreSQL de **Supabase**.

## 1. Arquitectura

``` text
ESP32 FireBeetle 2
       |
       | Publicación MQTT
       v
    Ubidots
       |
       | Suscripción a dos tópicos
       v
  Puente Python
  - Paho MQTT
  - Recepción de JSON
  - Validación de valores
  - Sincronización por timestamp
  - Clasificación del estado
       |
       | INSERT
       v
Supabase PostgreSQL
  public.historico_presion
```

El puente escucha dos variables del dispositivo `esp32-univalle`:

  -----------------------------------------------------------------------------------------------
  Variable                Tópico MQTT                                     Unidad
  ----------------------- ----------------------------------------------- -----------------------
  Presión diferencial     `/v1.6/devices/esp32-univalle/presion_kpa`      kPa

  Voltaje del sensor      `/v1.6/devices/esp32-univalle/voltaje_sensor`   V
  -----------------------------------------------------------------------------------------------

## 2. Características

-   Conexión al broker MQTT de Ubidots.
-   Autenticación mediante token de Ubidots.
-   Dos suscripciones MQTT independientes.
-   Uso de **Paho MQTT Callback API V2**.
-   Decodificación de mensajes JSON.
-   Validación de valores numéricos y finitos.
-   Sincronización de presión y voltaje mediante sus timestamps.
-   Tolerancia de sincronización configurable, inicialmente de **5000
    ms**.
-   Inserción conjunta de presión y voltaje en una sola fila de
    Supabase.
-   Clasificación automática del estado de la medición.
-   Manejo de errores SQL, MQTT y JSON.
-   Cierre de la conexión a PostgreSQL después de cada inserción.

## 3. Requisitos

-   Python 3.9 o superior.
-   Acceso a Internet.
-   Dispositivo configurado en Ubidots y publicando las variables
    indicadas.
-   Proyecto Supabase con PostgreSQL habilitado.
-   Tabla `public.historico_presion` creada con las columnas requeridas.

### Dependencias de Python

``` bash
pip install paho-mqtt psycopg2-binary
```

El programa utiliza los módulos estándar `json` y `math`, que no
requieren instalación adicional.

## 4. Estructura de archivos

Se recomienda organizar el proyecto de la siguiente manera:

``` text
puente-ubidots-supabase/
│
├── puente_mqtt_db.py
├── credentials.py
└── .gitignore
```

### Archivo `credentials.py`

Este archivo contiene las credenciales privadas:

``` python
UBIDOTS_TOKEN = "TU_TOKEN_DE_UBIDOTS"
DB_PASSWORD = "TU_PASSWORD_DE_SUPABASE"
```

**Importante:** no publiques este archivo en repositorios públicos ni
compartas sus credenciales.

### Archivo `.gitignore`

Incluye, como mínimo:

``` gitignore
credentials.py
__pycache__/
*.py[cod]
.venv/
venv/
.env
```

## 5. Configuración

Los principales parámetros se encuentran al inicio de
`puente_mqtt_db.py`.

### Ubidots MQTT

``` python
MQTT_BROKER = "industrial.api.ubidots.com"
MQTT_PORT = 1883

MQTT_TOPIC_PRESION = "/v1.6/devices/esp32-univalle/presion_kpa"
MQTT_TOPIC_VOLTAJE = "/v1.6/devices/esp32-univalle/voltaje_sensor"

NODO_ID = "ESP32-Univalle"

TOLERANCIA_TIMESTAMP = 5000
```

`TOLERANCIA_TIMESTAMP` representa la diferencia máxima permitida entre
las marcas de tiempo de presión y voltaje, expresada en milisegundos.

### Supabase PostgreSQL

La conexión utiliza estos parámetros:

  Parámetro       Configuración
  --------------- ---------------------------------------
  Host            `aws-1-us-west-2.pooler.supabase.com`
  Puerto          `5432`
  Base de datos   `postgres`
  Usuario         `postgres.lyykouoxditzacwrrfzf`
  Contraseña      Se importa desde `credentials.py`
  SSL             Requerido

Si cambian los datos de conexión del proyecto Supabase, actualiza
`DB_CONFIG`.

## 6. Estructura de la tabla en Supabase

El código realiza inserciones en:

``` sql
public.historico_presion
```

Las columnas utilizadas por el `INSERT` son:

  Columna                 Descripción
  ----------------------- ---------------------------------------
  `nodo_origen`           Identificador del nodo IoT.
  `presion_diferencial`   Presión diferencial recibida, en kPa.
  `voltaje_sensor`        Voltaje medido por el sensor, en V.
  `estado`                Clasificación de la medición.

Además, el código espera que la tabla tenga:

-   `id`: identificador generado por la base de datos.
-   `fecha_registro`: fecha de registro generada por la base de datos.

La sentencia SQL utiliza `RETURNING id, fecha_registro` para mostrar
esos datos después de insertar.

La columna `unidad` no se utiliza en esta versión del puente. Si todavía
existe en la tabla, debe permitir `NULL` o tener un valor predeterminado
para que el `INSERT` pueda ejecutarse sin especificarla.

## 7. Funcionamiento del puente

### 7.1 Inicio y verificación de Supabase

Al iniciar, el programa intenta conectarse a PostgreSQL y ejecuta:

``` sql
SELECT NOW();
```

Si la conexión falla, el programa termina y no inicia la escucha MQTT.

### 7.2 Conexión y suscripción MQTT

El cliente se autentica con el token de Ubidots y se suscribe a los dos
tópicos con QoS 0.

Cuando se restablece una conexión MQTT, `on_connect()` vuelve a
solicitar las suscripciones.

### 7.3 Recepción de las variables

Cada mensaje se interpreta como JSON. El puente extrae:

``` python
valor = payload.get("value")
timestamp = payload.get("timestamp")
```

Después identifica el tópico de origen y almacena temporalmente el valor
y su timestamp:

-   Si llega presión, actualiza los datos pendientes de presión.
-   Si llega voltaje, actualiza los datos pendientes de voltaje.

### 7.4 Sincronización

Cuando ambas variables están disponibles, se calcula:

``` python
diferencia = abs(
    timestamp_presion - timestamp_voltaje
)
```

Si la diferencia es menor o igual a `TOLERANCIA_TIMESTAMP`, se considera
que los mensajes cumplen el criterio de sincronización y se continúa con
la inserción.

Si la diferencia supera la tolerancia, el puente descarta el dato
pendiente más antiguo y espera una nueva pareja.

### 7.5 Clasificación del estado

El estado se determina a partir de la presión diferencial:

``` python
estado = "Normal" if 0 <= presion <= 9 else "Alerta"
```

  Condición de presión            Estado
  ------------------------------- ----------
  `0 <= presion <= 9`             `Normal`
  `presion < 0` o `presion > 9`   `Alerta`

El voltaje no interviene en esta clasificación.

### 7.6 Inserción en Supabase

Cuando las dos variables cumplen el criterio de sincronización, el
puente ejecuta una única inserción con:

-   Identificador del nodo.
-   Presión diferencial.
-   Voltaje del sensor.
-   Estado calculado.

Si la inserción es exitosa, limpia los valores temporales para recibir
la siguiente pareja.

## 8. Ejemplo de registro almacenado

  Campo                                     Ejemplo
  ----------------------- -------------------------
  `nodo_origen`                    `ESP32-Univalle`
  `presion_diferencial`                     `4.520`
  `voltaje_sensor`                          `1.235`
  `estado`                                 `Normal`
  `fecha_registro`          Generada por PostgreSQL

Cada pareja de mensajes que supera la validación genera una fila en el
histórico.

## 9. Ejecución

Desde la carpeta del proyecto, ejecuta:

``` bash
python puente_mqtt_db.py
```

Al iniciar correctamente, se espera observar mensajes similares a:

``` text
============================================
 PUENTE MQTT - UBIDOTS A SUPABASE
============================================

Nodo: ESP32-Univalle
Broker: industrial.api.ubidots.com
Tópico presión: /v1.6/devices/esp32-univalle/presion_kpa
Tópico voltaje: /v1.6/devices/esp32-univalle/voltaje_sensor

[SUPABASE OK] Conexión establecida.

[MQTT] Conectando con Ubidots...
[MQTT OK] Conexión establecida con Ubidots.
```

Cuando se reciben ambas variables, el puente muestra los valores, la
diferencia entre timestamps y el resultado de la inserción.

Para detener la ejecución, utiliza `Ctrl + C`.

## 10. Consulta del último registro

Para consultar la medición más reciente almacenada:

``` sql
SELECT
    nodo_origen,
    presion_diferencial,
    voltaje_sensor,
    estado,
    fecha_registro
FROM public.historico_presion
ORDER BY fecha_registro DESC
LIMIT 1;
```

## 11. Consideraciones y limitaciones

-   **Sincronización:** el criterio de 5000 ms es una tolerancia
    configurada, no una garantía de que los dos mensajes pertenezcan a
    la misma adquisición del sensor. La correspondencia depende de los
    timestamps que entregue Ubidots.
-   **Mensajes perdidos o duplicados:** el código mantiene en memoria el
    último valor recibido de cada variable. No utiliza un identificador
    de ciclo de adquisición ni una cola de mensajes.
-   **Reinicio del proceso:** las mediciones pendientes se pierden si el
    programa se detiene o reinicia.
-   **Fallo de Supabase:** si una inserción falla, el programa conserva
    los valores pendientes en memoria, pero no implementa una cola
    persistente ni un mecanismo de reintentos programados.
-   **Frecuencia de publicación:** el registro depende de la llegada de
    mensajes MQTT y de que ambas variables superen el criterio de
    sincronización.
-   **Seguridad:** la conexión MQTT configurada utiliza el puerto 1883.
    Para proteger el tráfico MQTT en tránsito, evalúa utilizar TLS si el
    servicio y la configuración de Ubidots lo permiten.

## 12. Tecnologías utilizadas

  Tecnología   Función
  ------------ -----------------------------------------
  Python       Lógica del puente.
  Paho MQTT    Comunicación con el broker MQTT.
  Ubidots      Recepción y distribución de telemetría.
  psycopg2     Conexión e inserción en PostgreSQL.
  Supabase     Almacenamiento histórico de mediciones.
  PostgreSQL   Base de datos relacional.

------------------------------------------------------------------------

**Proyecto:** Monitoreo de presión diferencial mediante ESP32, MQTT y
almacenamiento histórico en Supabase.
