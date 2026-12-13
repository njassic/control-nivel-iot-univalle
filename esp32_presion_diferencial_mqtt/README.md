# Monitoreo de presión diferencial con ESP32

## 1. Propósito del firmware

Este proyecto implementa un nodo de monitoreo de presión diferencial basado en la placa FireBeetle 2 ESP32-E. El nodo adquiere una señal analógica, calcula la presión y distribuye los datos mediante tres mecanismos complementarios:

- Bluetooth Classic para visualización local en tiempo real.
- LittleFS para conservar un histórico local en archivos CSV.
- MQTT para enviar telemetría a Ubidots cuando existe conectividad Wi-Fi.

La medición local no depende de Internet. Si los servicios remotos no están disponibles, el equipo termina su fase de inicialización, crea el archivo histórico y continúa adquiriendo datos.

## 2. Hardware y entorno de desarrollo

### Hardware

- DFRobot FireBeetle 2 ESP32-E.
- Sensor diferencial MPX5010DP para el modo de medición real.
- Potenciómetro B10K para emular la señal del sensor durante pruebas.
- Conexión USB para programación y diagnóstico.
- Dispositivo Android o computador compatible con Bluetooth Classic SPP.

### Software

- Arduino IDE.
- ESP32 Arduino Core de Espressif, versión 3.3.8.
- Bibliotecas `WiFi`, `PubSubClient`, `ArduinoJson`, `BluetoothSerial`, `LittleFS` y `Preferences`.
- Archivo privado `credentials.h` con las credenciales de Wi-Fi y el token de Ubidots.

El firmware utiliza la partición de archivos etiquetada `spiffs` en la tabla de particiones, pero accede a ella mediante LittleFS. Debe conservarse el esquema que reserva 1 MiB para el sistema de archivos, como `Huge APP (3MB No OTA/1MB SPIFFS)`.

## 3. Selección del modo de funcionamiento

Al comienzo del sketch se selecciona uno de estos modos:

- `NODO_EMULADOR`: utiliza la señal del potenciómetro conectado a GPIO34. La lectura ADC utilizada en los cálculos se limita a 1.905 V.
- `NODO_SENSOR`: utiliza la señal del circuito del MPX5010DP sin aplicar la saturación exclusiva del emulador.

Debe habilitarse una sola definición. El programa genera un error de compilación si se seleccionan ambas o ninguna.

## 4. Adquisición y cálculo de presión

La entrada analógica utilizada es GPIO34. En cada medición se toman 30 muestras con `analogReadMilliVolts()` y se calcula su promedio.

El voltaje medido por el ADC se convierte al voltaje reconstruido del sensor considerando el divisor resistivo:

- R1: 22 kΩ.
- R2: 15 kΩ.
- Alimentación de referencia: 5 V.

La presión se calcula con la relación de transferencia del MPX5010DP:

\[
P = \frac{(V_{sensor}/V_S)-0.04}{0.09}
\]

El resultado se expresa en kPa. El programa muestra una advertencia si el valor calculado queda fuera del intervalo de 0 a 10 kPa.

En modo emulador, el valor ADC utilizado no supera 1.905 V. El valor medido antes de aplicar ese límite se conserva en `voltajeADC_real`, lo que permite comparar ambas lecturas durante las pruebas.

## 5. Secuencia de encendido y conectividad

Al encenderse, el ESP32 inicia Bluetooth Classic y configura el ADC y el cliente MQTT. Después comienza una ventana global de inicialización de hasta 20 segundos para intentar establecer los servicios remotos.

Durante esta ventana:

1. Se inicia Wi-Fi en modo estación.
2. Al obtener conexión Wi-Fi, se solicita la sincronización NTP.
3. Se comprueba que el reloj tenga una fecha válida.
4. Se intenta establecer la conexión MQTT con Ubidots.
5. Se revisan continuamente los estados de los servicios.

La espera termina antes de los 20 segundos cuando Wi-Fi, NTP y MQTT están listos. Si alguno no se encuentra disponible, el firmware continúa hasta que finaliza la ventana inicial.

Los 20 segundos son un límite global, no un tiempo asignado por separado a cada servicio. El tiempo efectivo puede variar ligeramente por las operaciones de conexión y la respuesta de la red.

Al finalizar la ventana, el programa informa el estado de cada servicio. La ausencia de conectividad no impide iniciar el almacenamiento local ni la adquisición.

## 6. Sincronización horaria

Cuando Wi-Fi está disponible, el firmware solicita la hora a servidores NTP públicos. Se configura el horario de Colombia (UTC-5), sin horario de verano.

Se considera que el reloj tiene una fecha válida cuando supera el umbral Unix definido en el código. El timestamp almacenado en cada fila CSV corresponde a tiempo Unix UTC. La hora local se utiliza para formar el nombre del archivo.

Si NTP no sincroniza durante la inicialización, el sistema comienza igualmente. Cuando Wi-Fi se recupera, vuelve a solicitar la configuración horaria. Una vez sincronizado, los registros posteriores contienen timestamps válidos.

Mientras el ESP32 permanece encendido, su reloj interno continúa avanzando aunque pierda Wi-Fi. Después de un apagado o reinicio, necesita volver a sincronizar NTP para recuperar una fecha real.

## 7. Inicialización y nombres de archivos LittleFS

LittleFS se inicializa después de la ventana de conectividad. En ese momento se decide el nombre del archivo que recibirá todos los registros de esa ejecución.

### Si NTP está sincronizado al terminar la ventana

Se utiliza la fecha y hora local de Colombia:

`historico_presion_YYYYMMDD_HHMMSS.csv`

Por ejemplo:

`historico_presion_20261213_183045.csv`

Si ya existe un archivo con el mismo nombre —por ejemplo, debido a dos reinicios durante el mismo segundo— se añade un sufijo consecutivo para evitar sobrescribir datos anteriores.

### Si NTP no está sincronizado al terminar la ventana

Se crea un nombre consecutivo:

- `historico_presion_sin_timestamp_01.csv`
- `historico_presion_sin_timestamp_02.csv`
- `historico_presion_sin_timestamp_03.csv`

La decisión se toma una sola vez por arranque. Si Wi-Fi o NTP se recuperan durante el experimento, el nombre del archivo no cambia. Los registros posteriores sí pueden contener timestamps correctos.

### Formato de los archivos CSV

Todos los archivos comienzan con el encabezado:

```csv
timestamp,voltaje_sensor,presion_kpa
```

Cada fila contiene el tiempo Unix, el voltaje reconstruido del sensor en voltios y la presión calculada en kPa.

El registro se realiza cada cinco segundos. Si NTP todavía no se ha sincronizado, el timestamp puede corresponder a una fecha cercana a 1970; esto no impide almacenar la medición.

## 8. Protección de los históricos

La biblioteca `Preferences` utiliza NVS para conservar un indicador de inicialización de LittleFS.

El procedimiento de montaje es deliberadamente conservador:

- Primero se intenta montar LittleFS sin formatear.
- Si el montaje falla y NVS indica que es la primera inicialización, se permite formatear la partición y se intenta montar nuevamente.
- Si NVS indica que LittleFS ya fue inicializado y el montaje falla, no se formatea. Se informa el error para proteger los archivos históricos.
- Si NVS no está disponible, se intenta montar LittleFS, pero no se autoriza el formateo automático.
- Si LittleFS monta correctamente, pero no se puede actualizar el indicador NVS, se conserva el montaje y se continúa.

El formateo elimina los archivos de la partición y no debe utilizarse como procedimiento rutinario de recuperación.

## 9. Operación durante el experimento

Una vez creado el archivo, las tareas periódicas funcionan con estos intervalos:

| Proceso | Intervalo |
|---|---:|
| Adquisición del sensor | 1 segundo |
| Envío Bluetooth | 1 segundo |
| Registro LittleFS | 5 segundos |
| Publicación MQTT a Ubidots | 15 segundos |
| Reintento Wi-Fi | 15 segundos |
| Reintento MQTT | 5 segundos |

La primera medición se realiza inmediatamente después de crear el archivo. A continuación, la adquisición y el envío Bluetooth se repiten cada segundo.

MQTT publica únicamente cuando el cliente está conectado. Si se pierde Wi-Fi, Bluetooth y LittleFS continúan funcionando. El firmware intenta recuperar la conectividad en segundo plano.

La recuperación de Wi-Fi puede reactivar NTP y MQTT, pero no modifica el nombre del archivo creado al comienzo del experimento.

## 10. Telemetría Bluetooth

El ESP32 anuncia el servicio Bluetooth Classic SPP con el nombre:

`ESP32-PRESION`

Cuando un cliente está conectado, transmite una línea de texto por segundo con este formato:

```text
voltaje_sensor=2.097,presion_kpa=4.625
```

El formato puede ser interpretado por aplicaciones Android de puerto serie Bluetooth, como Seriport, y otras herramientas compatibles con Bluetooth Classic SPP.

La salida Bluetooth es independiente del Monitor Serie USB, que se reserva para mensajes de diagnóstico.

## 11. Telemetría MQTT y Ubidots

El firmware utiliza los siguientes parámetros:

- Servidor: `industrial.api.ubidots.com`
- Puerto: `1883`
- Tópico: `/v1.6/devices/esp32-univalle`

El cliente utiliza `UBIDOTS_TOKEN` como credencial MQTT. Cada 15 segundos, si está conectado, publica un objeto JSON con `presion_kpa` y `voltaje_sensor`, ambos redondeados a tres decimales. Durante la conexión inicial se configura un timeout de conexión TCP de 1 segundo y un timeout de socket MQTT de 1 segundo para limitar la duración de los intentos.

Las credenciales se deben guardar en `credentials.h`, mantener fuera del repositorio y excluir mediante `.gitignore`.

## 12. Preparación y puesta en marcha

1. Verificar el cableado del sensor o del potenciómetro emulador.
2. Seleccionar el modo `NODO_EMULADOR` o `NODO_SENSOR` de acuerdo con el hardware.
3. Crear `credentials.h` con las variables `ssid`, `password` y `UBIDOTS_TOKEN`.
4. Seleccionar la placa FireBeetle 2 ESP32-E y el esquema de particiones con 1 MiB para archivos.
5. Mantener ESP32 Arduino Core 3.3.8.
6. Compilar y cargar el firmware.
7. Abrir el Monitor Serie a 115200 baudios para observar la secuencia de conexión, el resultado de la inicialización y el nombre del archivo.
8. Conectar el dispositivo Android mediante Bluetooth Classic al dispositivo `ESP32-PRESION`.
9. Consultar LittleFS con una herramienta compatible y comprobar que se hayan creado los archivos CSV.

La función `listarArchivosLittleFS()` muestra en el Monitor Serie los archivos existentes y sus tamaños. Se conserva como ayuda de diagnóstico.

## 13. Lectura de los resultados

- Un archivo con fecha en su nombre indica que el reloj tenía una fecha válida al finalizar la ventana inicial.
- Un archivo `sin_timestamp` indica que no había una fecha válida al crear el archivo; no significa que el almacenamiento haya fallado.
- Si el archivo se creó como `sin_timestamp` y NTP se recuperó posteriormente, las filas nuevas pueden tener timestamps válidos.
- Cada reinicio crea un archivo nuevo. Los anteriores permanecen en LittleFS mientras no se borren o se formatee la partición.
- Si LittleFS no puede montarse después de haber sido inicializado, el firmware evita formatearlo automáticamente y continúa sin registro local.
- La partición de archivos tiene capacidad limitada a 1 MiB. Conviene descargar y respaldar periódicamente los CSV.

## 14. Resumen de funcionamiento

El nodo intenta establecer Wi-Fi, sincronizar NTP y conectar MQTT antes de iniciar el almacenamiento. Esta fase tiene una duración máxima global de 20 segundos y termina anticipadamente si los tres servicios están listos.

Al finalizar, se inicializa LittleFS y se crea un archivo cuyo nombre refleja si había una fecha válida en ese momento. A partir de ahí, el ESP32 adquiere datos, transmite por Bluetooth y registra localmente sin depender de Internet. La conectividad remota puede recuperarse durante el experimento sin interrumpir la medición ni cambiar el archivo histórico.