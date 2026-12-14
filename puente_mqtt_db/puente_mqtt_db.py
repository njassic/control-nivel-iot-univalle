
import json
import math
import paho.mqtt.client as mqtt
import psycopg2

from credentials import UBIDOTS_TOKEN, DB_PASSWORD


# ============================================================
# CONFIGURACIÓN UBIDOTS MQTT
# ============================================================

MQTT_BROKER = "industrial.api.ubidots.com"
MQTT_PORT = 1883

MQTT_TOPIC_PRESION = "/v1.6/devices/esp32-univalle/presion_kpa"
MQTT_TOPIC_VOLTAJE = "/v1.6/devices/esp32-univalle/voltaje_sensor"

NODO_ID = "ESP32-Univalle"

# Tolerancia máxima entre timestamps (milisegundos)
TOLERANCIA_TIMESTAMP = 5000


# ============================================================
# CONFIGURACIÓN SUPABASE POSTGRESQL
# ============================================================

DB_CONFIG = {
    "host": "aws-1-us-west-2.pooler.supabase.com",
    "port": 5432,
    "dbname": "postgres",
    "user": "postgres.lyykouoxditzacwrrfzf",
    "password": DB_PASSWORD,
    "sslmode": "require"
}


# ============================================================
# ALMACENAMIENTO TEMPORAL DE VARIABLES MQTT
# ============================================================

mediciones_pendientes = {
    "presion": None,
    "voltaje": None,
    "timestamp_presion": None,
    "timestamp_voltaje": None
}


# ============================================================
# CONEXIÓN A SUPABASE
# ============================================================

def obtener_conexion():

    return psycopg2.connect(**DB_CONFIG)


def verificar_supabase():

    try:

        conn = obtener_conexion()

        with conn.cursor() as cursor:

            cursor.execute("SELECT NOW();")
            resultado = cursor.fetchone()

        conn.close()

        print("[SUPABASE OK] Conexión establecida.")
        print(f"[SUPABASE] Fecha del servidor: {resultado[0]}")

        return True

    except Exception as error:

        print(f"[SUPABASE ERROR] No fue posible conectar: {error}")

        return False


# ============================================================
# ALMACENAMIENTO DE MEDICIONES
# ============================================================

def guardar_medicion(nodo_id, presion, voltaje_sensor):

    conn = None

    try:

        # Determinar estado de la medición
        estado = "Normal" if 0 <= presion <= 9 else "Alerta"

        conn = obtener_conexion()

        with conn.cursor() as cursor:

            cursor.execute(
                """
                INSERT INTO public.historico_presion (
                    nodo_origen,
                    presion_diferencial,
                    voltaje_sensor,
                    estado
                )
                VALUES (%s, %s, %s, %s)
                RETURNING id, fecha_registro;
                """,
                (
                    nodo_id,
                    presion,
                    voltaje_sensor,
                    estado
                )
            )

            resultado = cursor.fetchone()

            medicion_id = resultado[0]
            fecha_registro = resultado[1]

        conn.commit()

        print("\n--------------------------------------------")
        print("[ÉXITO] MEDICIÓN ALMACENADA EN SUPABASE")
        print("--------------------------------------------")

        print(f"Nodo: {nodo_id}")
        print(f"Presión diferencial: {presion} kPa")
        print(f"Voltaje del sensor: {voltaje_sensor} V")
        print(f"Estado: {estado}")
        print(f"ID medición: {medicion_id}")
        print(f"Fecha registro: {fecha_registro}")

        print("--------------------------------------------\n")

        return True

    except Exception as error:

        if conn:
            conn.rollback()

        print(
            f"[SUPABASE ERROR] No se pudo almacenar "
            f"la medición: {error}"
        )

        return False

    finally:

        if conn:
            conn.close()


# ============================================================
# LIMPIEZA DE MEDICIONES PENDIENTES
# ============================================================

def limpiar_mediciones_pendientes():

    for clave in mediciones_pendientes:

        mediciones_pendientes[clave] = None


# ============================================================
# CALLBACK: CONEXIÓN MQTT (API V2)
# ============================================================

def on_connect(
    client,
    userdata,
    connect_flags,
    reason_code,
    properties
):

    if reason_code == 0:

        print("\n[MQTT OK] Conexión establecida con Ubidots.")

        # Suscribirse a los dos tópicos
        for topic in [
            MQTT_TOPIC_PRESION,
            MQTT_TOPIC_VOLTAJE
        ]:

            resultado, message_id = client.subscribe(
                topic,
                qos=0
            )

            if resultado == mqtt.MQTT_ERR_SUCCESS:

                print(
                    f"[MQTT] Solicitud de suscripción enviada. "
                    f"Tópico: {topic} | MID: {message_id}"
                )

            else:

                print(
                    f"[MQTT ERROR] No se pudo solicitar "
                    f"la suscripción: {topic}"
                )

    else:

        print(
            f"[MQTT ERROR] Falló la conexión con Ubidots. "
            f"Código: {reason_code}"
        )


# ============================================================
# CALLBACK: CONFIRMACIÓN DE SUSCRIPCIÓN (API V2)
# ============================================================

def on_subscribe(
    client,
    userdata,
    mid,
    reason_code_list,
    properties
):

    print(
        f"\n[MQTT] Confirmación de suscripción recibida. "
        f"MID: {mid}"
    )

    for code in reason_code_list:

        if code.is_failure:

            print(
                f"[MQTT ERROR] Suscripción rechazada: {code}"
            )

        else:

            print(
                f"[MQTT OK] Suscripción aceptada: {code}"
            )


# ============================================================
# CALLBACK: RECEPCIÓN DE MENSAJES MQTT
# ============================================================

def on_message(client, userdata, msg):

    try:

        print("\n--------------------------------------------")
        print("[MQTT] MENSAJE RECIBIDO DESDE UBIDOTS")
        print("--------------------------------------------")

        payload = json.loads(msg.payload.decode("utf-8"))

        print(f"[MQTT] Tópico: {msg.topic}")
        print(f"[MQTT] Payload: {payload}")

        # Obtener valor y timestamp
        valor = payload.get("value")
        timestamp = payload.get("timestamp")

        if valor is None:

            print(
                "[MQTT WARNING] No se recibió el campo 'value'."
            )

            return

        if timestamp is None:

            print(
                "[MQTT WARNING] No se recibió el timestamp."
            )

            return

        # Validar valor numérico
        valor = float(valor)

        if not math.isfinite(valor):

            print("[MQTT WARNING] El valor no es finito.")

            return

        timestamp = int(timestamp)

        # Identificar variable recibida
        if msg.topic == MQTT_TOPIC_PRESION:

            mediciones_pendientes["presion"] = valor

            mediciones_pendientes["timestamp_presion"] = timestamp

            print(f"[MQTT OK] Presión recibida: {valor} kPa")

        elif msg.topic == MQTT_TOPIC_VOLTAJE:

            mediciones_pendientes["voltaje"] = valor

            mediciones_pendientes["timestamp_voltaje"] = timestamp

            print(f"[MQTT OK] Voltaje recibido: {valor} V")

        else:

            print("[MQTT WARNING] Tópico no reconocido.")

            return

        # Recuperar variables pendientes
        presion = mediciones_pendientes["presion"]
        voltaje = mediciones_pendientes["voltaje"]

        timestamp_presion = (
            mediciones_pendientes["timestamp_presion"]
        )

        timestamp_voltaje = (
            mediciones_pendientes["timestamp_voltaje"]
        )

        # Verificar disponibilidad de ambas variables
        if presion is None or voltaje is None:

            print(
                "[MQTT] Esperando recepción de la otra variable..."
            )

            return

        # Verificar disponibilidad de timestamps
        if timestamp_presion is None or timestamp_voltaje is None:

            print(
                "[MQTT WARNING] No se pueden verificar "
                "los timestamps."
            )

            return

        # Calcular diferencia entre timestamps
        diferencia = abs(
            timestamp_presion - timestamp_voltaje
        )

        print(
            f"[MQTT] Diferencia entre timestamps: "
            f"{diferencia} ms"
        )

        # Verificar sincronización
        if diferencia > TOLERANCIA_TIMESTAMP:

            print(
                "[MQTT WARNING] Las mediciones no están "
                "sincronizadas."
            )

            # Conservar únicamente la medición más reciente
            if timestamp_presion > timestamp_voltaje:

                mediciones_pendientes["voltaje"] = None

                mediciones_pendientes["timestamp_voltaje"] = None

            else:

                mediciones_pendientes["presion"] = None

                mediciones_pendientes["timestamp_presion"] = None

            print(
                "[MQTT] Se descartó la variable más antigua. "
                "Esperando una nueva pareja."
            )

            return

        # Ambas variables están disponibles y sincronizadas
        print("\n[MQTT OK] VARIABLES SINCRONIZADAS")

        print(f"Presión: {presion} kPa")
        print(f"Voltaje: {voltaje} V")

        # Almacenar una única fila en Supabase
        resultado = guardar_medicion(
            NODO_ID,
            presion,
            voltaje
        )

        # Limpiar únicamente si el almacenamiento fue exitoso
        if resultado:

            limpiar_mediciones_pendientes()

            print(
                "[MQTT] Mediciones pendientes limpiadas."
            )

        else:

            print(
                "[MQTT WARNING] Se conservan los valores "
                "pendientes para permitir un nuevo intento."
            )

    except json.JSONDecodeError as error:

        print(
            f"[MQTT ERROR] No se pudo interpretar "
            f"el JSON: {error}"
        )

    except (TypeError, ValueError, OverflowError) as error:

        print(
            f"[MQTT ERROR] Valor o timestamp inválido: {error}"
        )

    except Exception as error:

        print(
            f"[MQTT ERROR] Error procesando mensaje: {error}"
        )


# ============================================================
# CALLBACK: DESCONEXIÓN MQTT (API V2)
# ============================================================

def on_disconnect(
    client,
    userdata,
    disconnect_flags,
    reason_code,
    properties
):

    print(
        f"\n[MQTT] Desconectado de Ubidots. "
        f"Código: {reason_code}"
    )

    if reason_code != 0:

        print(
            "[MQTT WARNING] La desconexión fue inesperada."
        )

    else:

        print(
            "[MQTT] Desconexión solicitada correctamente."
        )


# ============================================================
# PROGRAMA PRINCIPAL
# ============================================================

if __name__ == "__main__":

    print("\n============================================")
    print(" PUENTE MQTT - UBIDOTS A SUPABASE")
    print("============================================\n")

    print(f"Nodo: {NODO_ID}")
    print(f"Broker: {MQTT_BROKER}")
    print(f"Tópico presión: {MQTT_TOPIC_PRESION}")
    print(f"Tópico voltaje: {MQTT_TOPIC_VOLTAJE}")

    # Verificar conexión con Supabase
    if not verificar_supabase():

        print(
            "[ERROR] No se puede iniciar el puente "
            "sin conexión a Supabase."
        )

        raise SystemExit(1)

    # Crear cliente MQTT con Callback API V2
    client = mqtt.Client(
        callback_api_version=mqtt.CallbackAPIVersion.VERSION2
    )

    # Configurar autenticación Ubidots
    client.username_pw_set(
        UBIDOTS_TOKEN,
        password=""
    )

    # Configurar tiempos de reconexión
    client.reconnect_delay_set(
        min_delay=1,
        max_delay=30
    )

    # Asignar callbacks
    client.on_connect = on_connect
    client.on_subscribe = on_subscribe
    client.on_message = on_message
    client.on_disconnect = on_disconnect

    try:

        print("\n[MQTT] Conectando con Ubidots...")

        client.connect(
            MQTT_BROKER,
            MQTT_PORT,
            keepalive=60
        )

        print("[MQTT] Iniciando ciclo de escucha...")

        client.loop_forever()

    except KeyboardInterrupt:

        print(
            "\n[INFO] Interrupción solicitada por el usuario."
        )

    except Exception as error:

        print(
            f"[ERROR] Error en el puente MQTT: {error}"
        )

    finally:

        client.disconnect()

        print("[INFO] Puente MQTT finalizado.")
