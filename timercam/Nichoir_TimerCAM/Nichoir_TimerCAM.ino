#include "M5TimerCAM.h"
#include <WiFi.h>
#include <PubSubClient.h>

// CONFIG

const char* WIFI_SSID = "NOM_DU_WIFI";
const char* WIFI_PASSWORD = "MOT_DE_PASSE";

const char* MQTT_SERVER = "192.168.2.105";
const int MQTT_PORT = 1883;

const char* MQTT_USER = "nichoir";
const char* MQTT_PASSWORD = "MOT_DE_PASSE_MQTT";

// Topics MQTT
const char* TOPIC_START = "nichoir/photo/start";
const char* TOPIC_CHUNK = "nichoir/photo/chunk";
const char* TOPIC_END = "nichoir/photo/end";

const size_t CHUNK_SIZE = 1024;

WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);
WiFiServer webServer(80);

bool cameraOK = false;

// CONNEXION MQTT

bool connecterMQTT() {

  if (mqtt.connected()) return true;

  Serial.println("Connexion MQTT...");

  if (mqtt.connect("TimerCAM_Nichoir",
                   MQTT_USER,
                   MQTT_PASSWORD)) {

    Serial.println("MQTT connecte !");
    return true;
  }

  Serial.printf("Erreur MQTT : %d\n", mqtt.state());
  return false;
}

// CAPTURE ET ENVOI

bool envoyerPhoto() {

  if (!cameraOK ||
      WiFi.status() != WL_CONNECTED ||
      !connecterMQTT()) {

    Serial.println("Camera ou reseau indisponible");
    return false;
  }

  Serial.println("Capture JPEG...");

  if (!TimerCAM.Camera.get()) {
    Serial.println("Erreur capture");
    return false;
  }

  uint8_t* image = TimerCAM.Camera.fb->buf;
  size_t taille = TimerCAM.Camera.fb->len;

  if (taille == 0) {
    TimerCAM.Camera.free();
    return false;
  }

  size_t nombreBlocs =
      (taille + CHUNK_SIZE - 1) / CHUNK_SIZE;

  // Id unique pour cette session de test
  String id = String((uint32_t)ESP.getEfuseMac(), HEX)
            + "_" + String(millis());

  String start = id + "," +
                 String(taille) + "," +
                 String(nombreBlocs);

  Serial.printf("Photo : %u octets\n", (unsigned)taille);
  Serial.printf("Nombre de blocs : %u\n",
                (unsigned)nombreBlocs);

  bool succes = mqtt.publish(
      TOPIC_START, start.c_str(), false);

  if (succes) {
    delay(100);
    mqtt.loop();
  }

  // Chaque message commence par un numero de bloc
  uint8_t paquet[CHUNK_SIZE + 4];

  for (size_t i = 0; i < nombreBlocs && succes; i++) {

    size_t debut = i * CHUNK_SIZE;
    size_t longueur = min(CHUNK_SIZE, taille - debut);

    // Numero de bloc sur 4 octets
    paquet[0] = (i >> 24) & 0xFF;
    paquet[1] = (i >> 16) & 0xFF;
    paquet[2] = (i >> 8) & 0xFF;
    paquet[3] = i & 0xFF;

    memcpy(paquet + 4, image + debut, longueur);

    succes = mqtt.publish(
        TOPIC_CHUNK,
        paquet,
        (unsigned int)(longueur + 4),
        false
    );

    mqtt.loop();
    delay(10);
  }

  if (succes) {
    delay(100);
    succes = mqtt.publish(
        TOPIC_END, id.c_str(), false);
    mqtt.loop();
  }

  TimerCAM.Camera.free();

  Serial.println(succes ?
      "Envoi MQTT termine" :
      "Erreur pendant l'envoi MQTT");

  return succes;
}

// INIT

void setup() {

  TimerCAM.begin();

  Serial.println();
  Serial.println("=== NICHOIR CONNECTE ===");

  cameraOK = TimerCAM.Camera.begin();

  if (!cameraOK) {
    Serial.println("Erreur camera");
    return;
  }

  Serial.println("Camera initialisee");

  TimerCAM.Camera.sensor->set_pixformat(
      TimerCAM.Camera.sensor, PIXFORMAT_JPEG);

  TimerCAM.Camera.sensor->set_framesize(
      TimerCAM.Camera.sensor, FRAMESIZE_QVGA);

  TimerCAM.Camera.sensor->set_vflip(
      TimerCAM.Camera.sensor, 1);

  TimerCAM.Camera.sensor->set_hmirror(
      TimerCAM.Camera.sensor, 0);

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("Connexion Wi-Fi");

  unsigned long debut = millis();

  while (WiFi.status() != WL_CONNECTED &&
         millis() - debut < 20000) {

    delay(500);
    Serial.print(".");
  }

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("\nErreur Wi-Fi");
    return;
  }

  Serial.println("\nWi-Fi connecte");

  Serial.print("IP TimerCAM : ");
  Serial.println(WiFi.localIP());

  mqtt.setServer(MQTT_SERVER, MQTT_PORT);

  if (!mqtt.setBufferSize(2048)) {
    Serial.println("Erreur buffer MQTT");
    return;
  }

  connecterMQTT();

  webServer.begin();

  Serial.println("Serveur Web pret");
}

void loop() {

  if (!cameraOK || WiFi.status() != WL_CONNECTED) {
    delay(500);
    return;
  }

  if (!mqtt.connected()) {
    static unsigned long dernierEssai = 0;

    if (millis() - dernierEssai > 5000) {
      dernierEssai = millis();
      connecterMQTT();
    }
  }

  mqtt.loop();

  WiFiClient client = webServer.available();

  if (!client) {
    delay(10);
    return;
  }

  client.setTimeout(2000);

  String request = client.readStringUntil('\n');
  request.trim();

  while (client.connected()) {
    String line = client.readStringUntil('\n');

    if (line == "\r" || line.length() == 0)
      break;
  }

  // Page Web
  if (request.startsWith("GET /capture ")) {

    bool resultat = envoyerPhoto();

    client.println("HTTP/1.1 200 OK");
    client.println("Content-Type: text/html; charset=utf-8");
    client.println("Connection: close");
    client.println();

    client.println("<h2>Nichoir Connecte</h2>");

    if (resultat) {
      client.println("<p>Photo publiee via MQTT !</p>");
    } else {
      client.println("<p>Echec de transmission.</p>");
    }

    client.println("<a href='/'>Retour</a>");

  } else {

    client.println("HTTP/1.1 200 OK");
    client.println("Content-Type: text/html; charset=utf-8");
    client.println("Connection: close");
    client.println();

    client.println("<h2>Projet Nichoir Connecte</h2>");
    client.println("<a href='/capture'>Prendre une photo</a>");
  }

  client.stop();
}
