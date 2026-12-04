import os
import paho.mqtt.client as mqtt
import mysql.connector
from datetime import datetime

MQTT_HOST = os.getenv("MQTT_HOST")
MQTT_PORT = int(os.getenv("MQTT_PORT", 1883))

MYSQL_HOST = os.getenv("MYSQL_HOST")
MYSQL_DATABASE = os.getenv("MYSQL_DATABASE")
MYSQL_USER = os.getenv("MYSQL_USER")
MYSQL_PASSWORD = os.getenv("MYSQL_PASSWORD")

TOPIC_START = "camera/start"
TOPIC_CHUNK = "camera/chunk"
TOPIC_END = "camera/end"

TOPIC_BATTERY = "battery/level"

cnx = mysql.connector.connect(
    host=MYSQL_HOST,
    database=MYSQL_DATABASE,
    user=MYSQL_USER,
    password=MYSQL_PASSWORD
)

cursor = cnx.cursor()

current_transfer = {
    "photo_id": None,
    "size": 0,
    "chunks": 0,
    "data": bytearray()
}


def on_connect(client, userdata, flags, rc, properties=None):
    print("MQTT connecté")

    client.subscribe(TOPIC_START)
    client.subscribe(TOPIC_CHUNK)
    client.subscribe(TOPIC_END)
    client.subscribe(TOPIC_BATTERY)


def save_image():
    global current_transfer

    cursor.execute("""
        INSERT INTO images
        (
            photo_id,
            mqtt_timestamp,
            image_data,
            image_size
        )
        VALUES (%s,%s,%s,%s)
    """, (
        current_transfer["photo_id"],
        datetime.now(),
        bytes(current_transfer["data"]),
        len(current_transfer["data"])
    ))

    cnx.commit()

    print(
        f"Image enregistrée : "
        f"{current_transfer['photo_id']} "
        f"({len(current_transfer['data'])} octets)"
    )


def save_battery(level):

    cursor.execute("""
        INSERT INTO batteries
        (
            niveau,
            mqtt_timestamp
        )
        VALUES (%s,%s)
    """, (
        float(level),
        datetime.now()
    ))

    cnx.commit()


def on_message(client, userdata, msg):

    global current_transfer

    if msg.topic == TOPIC_START:

        photo_id, size, chunks = msg.payload.decode().split(",")

        current_transfer = {
            "photo_id": photo_id,
            "size": int(size),
            "chunks": int(chunks),
            "data": bytearray()
        }

        print(f"Début transfert {photo_id}")

    elif msg.topic == TOPIC_CHUNK:

        payload = msg.payload

        chunk_number = int.from_bytes(
            payload[:4],
            byteorder='big'
        )

        jpeg_data = payload[4:]

        current_transfer["data"].extend(jpeg_data)

        print(
            f"Chunk {chunk_number}/"
            f"{current_transfer['chunks']}"
        )

    elif msg.topic == TOPIC_END:

        received_id = msg.payload.decode()

        if received_id == current_transfer["photo_id"]:

            save_image()

        current_transfer = {
            "photo_id": None,
            "size": 0,
            "chunks": 0,
            "data": bytearray()
        }

    elif msg.topic == TOPIC_BATTERY:

        level = msg.payload.decode()

        save_battery(level)

        print(f"Batterie : {level}")


client = mqtt.Client(
    mqtt.CallbackAPIVersion.VERSION2
)

client.on_connect = on_connect
client.on_message = on_message

client.connect(MQTT_HOST, MQTT_PORT)

client.loop_forever()