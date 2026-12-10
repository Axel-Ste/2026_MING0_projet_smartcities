# correction les topics, la reconstruction des images et le format des messages de batterie
import os
from datetime import datetime

import mysql.connector
import paho.mqtt.client as mqtt

MQTT_HOST = os.getenv("MQTT_HOST", "192.168.2.105")
MQTT_PORT = int(os.getenv("MQTT_PORT", "1883"))

MYSQL_HOST = os.getenv("MYSQL_HOST", "mariadb")
MYSQL_DATABASE = os.getenv("MYSQL_DATABASE", "esp32")
MYSQL_USER = os.getenv("MYSQL_USER", "espuser")
MYSQL_PASSWORD = os.environ["MYSQL_PASSWORD"]

TOPIC_START = "nichoir/photo/start"
TOPIC_CHUNK = "nichoir/photo/chunk"
TOPIC_END = "nichoir/photo/end"
TOPIC_BATTERY = "nichoir/batterie"

transfer = None


def enregistrer_image(photo_id, image):
    cnx = mysql.connector.connect(
        host=MYSQL_HOST,
        database=MYSQL_DATABASE,
        user=MYSQL_USER,
        password=MYSQL_PASSWORD
    )

    try:
        cursor = cnx.cursor()
        cursor.execute("""
            INSERT INTO images
            (photo_id, mqtt_timestamp, image_data, image_size)
            VALUES (%s, %s, %s, %s)
        """, (
            photo_id,
            datetime.now(),
            image,
            len(image)
        ))
        cnx.commit()
        cursor.close()
        print(f"Image enregistree : {photo_id}", flush=True)
    finally:
        cnx.close()


def enregistrer_batterie(payload):
    tension, niveau = payload.decode().split(",", 1)
    tension_mv = int(tension)
    pourcentage = float(niveau)

    if tension_mv < 0 or not 0 <= pourcentage <= 100:
        raise ValueError("Mesure batterie invalide")

    cnx = mysql.connector.connect(
        host=MYSQL_HOST,
        database=MYSQL_DATABASE,
        user=MYSQL_USER,
        password=MYSQL_PASSWORD
    )

    try:
        cursor = cnx.cursor()
        cursor.execute("""
            INSERT INTO batteries (niveau, mqtt_timestamp)
            VALUES (%s, %s)
        """, (pourcentage, datetime.now()))
        cnx.commit()
        cursor.close()
        print(
            f"Batterie : {tension_mv} mV, {pourcentage} %",
            flush=True
        )
    finally:
        cnx.close()


def on_connect(client, userdata, flags, reason_code, properties):
    if reason_code != 0:
        print(f"Erreur MQTT : {reason_code}", flush=True)
        return

    print("MQTT connecte", flush=True)
    client.subscribe("nichoir/photo/#")
    client.subscribe(TOPIC_BATTERY)


def on_message(client, userdata, msg):
    global transfer

    try:
        if msg.topic == TOPIC_START:
            photo_id, taille, nombre = msg.payload.decode().split(",")

            taille = int(taille)
            nombre = int(nombre)

            if not photo_id or not 0 < taille <= 5_000_000:
                raise ValueError("Taille photo invalide")

            if nombre != (taille + 1023) // 1024:
                raise ValueError("Nombre de blocs invalide")

            transfer = {
                "id": photo_id,
                "taille": taille,
                "nombre": nombre,
                "blocs": {}
            }

            print(f"Debut photo : {photo_id}", flush=True)

        elif msg.topic == TOPIC_CHUNK:
            if transfer is None or len(msg.payload) < 4:
                return

            numero = int.from_bytes(msg.payload[:4], "big")

            if numero < transfer["nombre"]:
                transfer["blocs"][numero] = msg.payload[4:]

        elif msg.topic == TOPIC_END:
            if transfer is None:
                return

            photo = transfer
            transfer = None

            if msg.payload.decode() != photo["id"]:
                print("Identifiant incorrect", flush=True)
                return

            if len(photo["blocs"]) != photo["nombre"]:
                print("Photo incomplete", flush=True)
                return

            image = b"".join(
                photo["blocs"][i]
                for i in range(photo["nombre"])
            )

            if (len(image) != photo["taille"] or
                    not image.startswith(b"\xff\xd8") or
                    not image.endswith(b"\xff\xd9")):
                print("JPEG invalide", flush=True)
                return

            enregistrer_image(photo["id"], image)

        elif msg.topic == TOPIC_BATTERY:
            enregistrer_batterie(msg.payload)

    except (ValueError, KeyError, UnicodeDecodeError,
            mysql.connector.Error) as erreur:
        print(f"Erreur traitement : {erreur}", flush=True)


client = mqtt.Client(
    mqtt.CallbackAPIVersion.VERSION2,
    client_id="Nichoir_Connector"
)

client.on_connect = on_connect
client.on_message = on_message

print("Connexion au broker MQTT...", flush=True)

client.connect(MQTT_HOST, MQTT_PORT, 60)
client.loop_forever()
