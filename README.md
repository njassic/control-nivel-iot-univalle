# control-nivel-iot-univalle
Sistema de monitoreo y control diferencial de nivel con almacenamiento local y en la nube

## Dashboard
[Ver Dashboard en tiempo real (Ubidots)](https://stem.ubidots.com/app/dashboards/public/dashboard/ygjB6hnLKC0btwvDato3raa1gh1TcLy2?navbar=true&contextbar=false&layersBar=false)
## Configuración del Protocolo MQTT

El microcontrolador ESP32 se comunica con la nube de Ubidots STEM mediante el protocolo MQTT bajo las siguientes especificaciones:

* **Broker:** `industrial.api.ubidots.com` (Puerto `1883`)
* **Topic de publicación:** `/v1.6/devices/esp32-univalle`
* **Nivel de QoS:** `QoS 0` (At most once — configuración estándar de publicación en `PubSubClient` para telemetría continua)
* **Frecuencia de muestreo:** `1000 ms` (1 segundo, ejecución local no bloqueante)
* **Frecuencia de publicación:** `5000 ms` (5 segundos)

### Estructura del Payload (JSON)
```json
{
  "presion_kpa": 1.245,
  "nivel_cm": 12.70,
  "voltaje_sensor": 0.760
}
```
## Almacenamiento Remoto en Base de Datos (PostgreSQL / Supabase)

Los datos enviados por el ESP32 vía MQTT son capturados por el script puente (`puente_mqtt_db.py`) y almacenados de forma persistente en **PostgreSQL (Supabase)**.

### 1. Esquema de la Tabla (`historico_presion`)

| Columna | Tipo de Dato | Descripción |
| :--- | :--- | :--- |
| `id` | `int8` (PK) | Identificador autoincremental del registro |
| `nodo_origen` | `text` | Identificador del microcontrolador (`ESP32-Univalle`) |
| `presion_diferencial` | `numeric` | Lectura del sensor MPX5010DP en kilopascales |
| `unidad` | `text` | Unidad de medida (`kPa`) |
| `estado` | `text` | Clasificación automática (`Normal` entre 0–10 kPa, `Alerta` fuera de rango) |
| `fecha_registro` | `timestamptz` | Marca de tiempo automática de inserción |

### 2. Seguridad y Permisos Mínimos
Siguiendo el principio de menor privilegio, el script puente no utiliza el usuario administrador (`postgres`), sino un rol dedicado (`puente_iot`) con permisos restringidos exclusivamente a inserción y lectura:
```sql
CREATE USER puente_iot WITH PASSWORD '********';
GRANT CONNECT ON DATABASE postgres TO puente_iot;
GRANT USAGE ON SCHEMA public TO puente_iot;
GRANT INSERT, SELECT ON TABLE historico_presion TO puente_iot;
GRANT USAGE, SELECT ON ALL SEQUENCES IN SCHEMA public TO puente_iot;
```

### 3. Consultas SQL de Ejemplo
**Obtener las últimas 10 muestras registradas:**
```sql
SELECT id, nodo_origen, presion_diferencial, unidad, estado, fecha_registro
FROM historico_presion
ORDER BY fecha_registro DESC
LIMIT 10;
```

**Calcular el promedio de presión por hora:**
```sql
SELECT DATE_TRUNC('hour', fecha_registro) AS hora,
       ROUND(AVG(presion_diferencial), 3) AS promedio_presion_kpa,
       COUNT(*) AS total_muestras
FROM historico_presion
GROUP BY hora
ORDER BY hora DESC;
```
