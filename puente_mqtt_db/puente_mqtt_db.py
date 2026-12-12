
import json
import paho.mqtt.client as mqtt
import psycopg2

from credentials import UBIDOTS_TOKEN, DB_PASSWORD


# ============================================================
# CONFIGURACIÓN UBIDOTS MQTT
# ============================================================

MQTT_BROKER = "industrial.api.ubidots.com"
MQTT_PORT = 1883

MQTT_TOPIC = "/v1.6/devices/esp32-univalle/presion_kpa"

NODO_ID = "ESP32-Univalle"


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

def guardar_medicion(nodo_id, presion, unidad="kPa"):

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
                    unidad,
                    estado
                )
                VALUES (%s, %s, %s, %s)
                RETURNING id, fecha_registro;
                """,
                (
                    nodo_id,
                    presion,
                    unidad,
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
        print(f"Presión diferencial: {presion} {unidad}")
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

        resultado, message_id = client.subscribe(
            MQTT_TOPIC,
            qos=0
        )

        if resultado == mqtt.MQTT_ERR_SUCCESS:

            print(
                f"[MQTT] Solicitud de suscripción enviada. "
                f"MID: {message_id}"
            )

        else:

            print(
                f"[MQTT ERROR] No se pudo solicitar "
                f"la suscripción. Código: {resultado}"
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
        f"[MQTT OK] Confirmación de suscripción recibida. "
        f"MID: {mid}"
    )

    print(
        f"[MQTT] Resultado de suscripción: {reason_code_list}"
    )

# def on_subscribe(
    # client,
    # userdata,
    # mid,
    # reason_code_list,
    # properties
# ):

    # print("\n============================================")
    # print("[MQTT DEBUG] CONFIRMACIÓN DE SUSCRIPCIÓN")
    # print("============================================")

    # print(f"[MQTT DEBUG] MID: {mid}")
    # print(f"[MQTT DEBUG] Broker: {MQTT_BROKER}")
    # print(f"[MQTT DEBUG] Tópico solicitado: {MQTT_TOPIC}")
    # print(f"[MQTT DEBUG] Códigos recibidos: {reason_code_list}")

    # for index, code in enumerate(reason_code_list):

        # print(f"\n[MQTT DEBUG] Resultado #{index + 1}")
        # print(f"  - Código: {code}")
        # print(f"  - Valor numérico: {code.value}")
        # print(f"  - Nombre: {code.getName()}")
        # print(f"  - Es fallo: {code.is_failure}")

        # if code.is_failure:

            # print(
                # "[MQTT ERROR] El broker rechazó "
                # "la suscripción."
            # )

        # else:

            # print(
                # "[MQTT OK] El broker aceptó "
                # "la suscripción."
            # )

    # print("\n============================================\n")


# ============================================================
# CALLBACK: RECEPCIÓN DE MENSAJES MQTT
# ============================================================

def on_message(client, userdata, msg):

    try:

        print("\n[MQTT] Mensaje recibido desde Ubidots.")

        payload = json.loads(msg.payload.decode("utf-8"))

        print(f"[MQTT] Payload: {payload}")

        # Obtener el valor de presión publicado por Ubidots
        presion = payload.get("value")

        if presion is None:

            print(
                "[MQTT WARNING] El campo 'value' "
                "no está presente en el mensaje."
            )

            return

        # Convertir a número decimal
        presion = float(presion)

        print(
            f"[MQTT OK] Presión recibida: {presion} kPa"
        )

        # Almacenar en Supabase
        guardar_medicion(
            NODO_ID,
            presion,
            "kPa"
        )

    except json.JSONDecodeError as error:

        print(
            f"[MQTT ERROR] No se pudo interpretar "
            f"el JSON: {error}"
        )

    except (TypeError, ValueError) as error:

        print(
            f"[MQTT ERROR] Valor de presión inválido: {error}"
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

    # Asignar callbacks
    client.on_connect = on_connect
    client.on_subscribe = on_subscribe
    client.on_message = on_message
    client.on_disconnect = on_disconnect

    try:

        print("[MQTT] Conectando con Ubidots...")

        client.connect(
            MQTT_BROKER,
            MQTT_PORT,
            keepalive=60
        )

        print("[MQTT] Iniciando ciclo de escucha...")

        client.loop_forever()

    except KeyboardInterrupt:

        print("\n[INFO] Interrupción solicitada por el usuario.")

    except Exception as error:

        print(f"[ERROR] Error en el puente MQTT: {error}")

    finally:

        client.disconnect()

        print("[INFO] Puente MQTT finalizado.")
