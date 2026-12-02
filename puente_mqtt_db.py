import json
import paho.mqtt.client as mqtt
import psycopg2

# ==========================================
# 1. CONFIGURACIÓN MQTT (UBIDOTS STEM)
# ==========================================
MQTT_BROKER = "industrial.api.ubidots.com"
MQTT_PORT = 1883
MQTT_TOPIC = "/v1.6/devices/esp32-univalle"
UBIDOTS_TOKEN = "BBFF-xxxxxxxxxxxxxxxxxxxxxxxxxx"  # Token de Ubidots

# ==========================================
# 2. CONFIGURACIÓN POSTGRESQL (SUPABASE)
# ==========================================
# Nota: Usa el usuario limitado 'puente_iot' (Principio de menor privilegio)
# Si tu red solo soporta IPv4, usa el host del "Session pooler" en Supabase
DB_CONFIG = {
    "host": "db.lyykouoxditzacwrrfzf.supabase.co",
    "port": 5432,
    "dbname": "postgres",
    "user": "puente_iot",
    "password": "TU_CLAVE_DE_BASE_DE_DATOS",
    "sslmode": "require"
}

def guardar_medicion(nodo, presion, unidad="kPa"):
    estado = "Normal" if 0 <= presion <= 10 else "Alerta"
    try:
        conn = psycopg2.connect(**DB_CONFIG)
        cursor = conn.cursor()
        query = """
            INSERT INTO historico_presion (nodo_origen, presion_diferencial, unidad, estado)
            VALUES (%s, %s, %s, %s);
        """
        cursor.execute(query, (nodo, presion, unidad, estado))
        conn.commit()
        cursor.close()
        conn.close()
        print(f"[DB OK] Guardado -> Nodo: {nodo} | Presión: {presion} {unidad} | Estado: {estado}")
    except Exception as e:
        print(f"[DB ERROR] No se pudo insertar el registro: {e}")

# ==========================================
# 3. CALLBACKS DE CONEXIÓN MQTT
# ==========================================
def on_connect(client, userdata, flags, rc):
    if rc == 0:
        print("Conectado al broker MQTT de Ubidots. Escuchando datos...")
        client.subscribe(MQTT_TOPIC)
    else:
        print(f"Error de conexión MQTT, código: {rc}")

def on_message(client, userdata, msg):
    try:
        payload = json.loads(msg.payload.decode("utf-8"))
        # Ubidots envía el valor dentro de la llave de la variable
        dato_presion = payload.get("presion_kpa")
        
        if isinstance(dato_presion, dict):
            presion = float(dato_presion.get("value", 0))
        elif dato_presion is not None:
            presion = float(dato_presion)
        else:
            return

        guardar_medicion("ESP32-Univalle", presion)
    except Exception as e:
        print(f"[JSON ERROR] Error procesando mensaje: {e}")

if __name__ == "__main__":
    client = mqtt.Client()
    client.username_pw_set(UBIDOTS_TOKEN, "")
    client.on_connect = on_connect
    client.on_message = on_message

    client.connect(MQTT_BROKER, MQTT_PORT, 60)
    client.loop_forever()
