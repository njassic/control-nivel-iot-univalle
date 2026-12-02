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
