import io
import struct
import threading

import paho.mqtt.client as mqtt
from PIL import Image

MQTT_SERVER = "192.168.2.105"
MQTT_PORT = 1883

TOPIC_START = "nichoir/photo/start"
TOPIC_CHUNK = "nichoir/photo/chunk"
TOPIC_END = "nichoir/photo/end"

current_id = None
expected_size = 0
expected_chunks = 0

received_chunks = {}
received_count = 0

finished = threading.Event()


def on_connect(client, userdata, flags, rc, properties=None):
    print("Connecté MQTT :", rc)

    client.subscribe(TOPIC_START)
    client.subscribe(TOPIC_CHUNK)
    client.subscribe(TOPIC_END)


def on_message(client, userdata, msg):
    global current_id
    global expected_size
    global expected_chunks
    global received_chunks
    global received_count

    if msg.topic == TOPIC_START:

        payload = msg.payload.decode()

        current_id, size_str, chunks_str = payload.split(",")

        expected_size = int(size_str)
        expected_chunks = int(chunks_str)

        received_chunks = {}
        received_count = 0

        print(f"Nouvelle image : {current_id}")
        print(f"Taille : {expected_size} octets")
        print(f"Chunks attendus : {expected_chunks}")

    elif msg.topic == TOPIC_CHUNK:

        if current_id is None:
            return

        payload = msg.payload

        if len(payload) < 4:
            return

        chunk_number = struct.unpack(">I", payload[:4])[0]
        chunk_data = payload[4:]

        received_chunks[chunk_number] = chunk_data
        received_count += 1

        print(
            f"Chunk {chunk_number + 1}/{expected_chunks}",
            end="\r"
        )

    elif msg.topic == TOPIC_END:

        received_id = msg.payload.decode()

        if received_id != current_id:
            return

        print("\nFin de transmission")

        image_data = bytearray()

        for i in range(expected_chunks):

            if i not in received_chunks:
                print(f"Chunk manquant : {i}")
                return

            image_data.extend(received_chunks[i])

        image_data = image_data[:expected_size]

        print(f"Image reconstruite : {len(image_data)} octets")

        try:
            image = Image.open(io.BytesIO(image_data))

            client.disconnect()

            image.show()

            print("Fermez la fenêtre image pour terminer.")
            finished.set()

        except Exception as e:
            print("Erreur ouverture image :", e)


client = mqtt.Client(
    mqtt.CallbackAPIVersion.VERSION2
)

client.on_connect = on_connect
client.on_message = on_message

client.connect(MQTT_SERVER, MQTT_PORT, 60)

client.loop_start()

finished.wait()

client.loop_stop()