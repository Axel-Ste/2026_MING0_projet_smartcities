
#include "M5TimerCAM.h"
#include <WiFi.h>
#include <PubSubClient.h>
#include "esp_sleep.h"

// CONFIGURATION

const char* WIFI_SSID = "electroProjectWifi";
const char* WIFI_PASSWORD = "B1MesureEnv";

const char* MQTT_SERVER = "192.168.2.105";
const int MQTT_PORT = 1883;

const char* TOPIC_START = "nichoir/photo/start";
const char* TOPIC_CHUNK = "nichoir/photo/chunk";
const char* TOPIC_END = "nichoir/photo/end";
const char* TOPIC_BATTERIE = "nichoir/batterie";

const int PIR_PIN = 13;
const int IR_PIN = 4;

const bool UTILISER_LED_IR = false;

const uint32_t TEMPORISATION = 15;
const uint32_t STABILISATION_PIR = 30000;
const size_t CHUNK_SIZE = 1024;

RTC_DATA_ATTR bool temporisationActive = false;

WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);

// CONNEXIONS

bool connecterWiFi() {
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
    return false;
  }

  Serial.println("\nWi-Fi connecte");
  Serial.print("IP TimerCAM : ");
  Serial.println(WiFi.localIP());

  return true;
}

bool connecterMQTT() {
  mqtt.setServer(MQTT_SERVER, MQTT_PORT);

  if (!mqtt.setBufferSize(2048)) {
    Serial.println("Erreur buffer MQTT");
    return false;
  }

  for (int i = 0; i < 3; i++) {
    Serial.println("Connexion MQTT...");

    String clientId = "TimerCAM_" +
                      String((uint32_t)ESP.getEfuseMac(), HEX);

    if (mqtt.connect(clientId.c_str())) {
      Serial.println("MQTT connecte !");
      return true;
    }

    Serial.printf("Erreur MQTT : %d\n", mqtt.state());
    delay(1000);
  }

  return false;
}

// PHOTOGRAPHIE

bool envoyerPhoto() {
  Serial.println("Initialisation camera...");

  if (!TimerCAM.Camera.begin()) {
    Serial.println("Erreur camera");
    return false;
  }

  TimerCAM.Camera.sensor->set_pixformat(
      TimerCAM.Camera.sensor, PIXFORMAT_JPEG);

  TimerCAM.Camera.sensor->set_framesize(
      TimerCAM.Camera.sensor, FRAMESIZE_VGA);

  TimerCAM.Camera.sensor->set_vflip(
      TimerCAM.Camera.sensor, 1);

  TimerCAM.Camera.sensor->set_hmirror(
      TimerCAM.Camera.sensor, 0);

  if (UTILISER_LED_IR) {
    digitalWrite(IR_PIN, HIGH);
    delay(200);
  }

  Serial.println("Capture JPEG...");

  bool captureOK = TimerCAM.Camera.get();

  if (UTILISER_LED_IR) {
    digitalWrite(IR_PIN, LOW);
  }

  if (!captureOK) {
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

  String id = String((uint32_t)ESP.getEfuseMac(), HEX)
            + "_" + String(esp_random(), HEX);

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

  uint8_t paquet[CHUNK_SIZE + 4];

  for (size_t i = 0; i < nombreBlocs && succes; i++) {
    size_t debut = i * CHUNK_SIZE;
    size_t longueur = min(CHUNK_SIZE, taille - debut);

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
    delay(20);
  }

  if (succes) {
    delay(100);
    succes = mqtt.publish(
        TOPIC_END, id.c_str(), false);

    mqtt.loop();
    delay(200);
  }

  TimerCAM.Camera.free();

  Serial.println(succes ?
      "Envoi MQTT termine" :
      "Erreur pendant l'envoi MQTT");

  return succes;
}

// BATTERIE

void envoyerBatterie() {
  int tension = TimerCAM.Power.getBatteryVoltage();
  int niveau = TimerCAM.Power.getBatteryLevel();

  niveau = constrain(niveau, 0, 100);

  String message = String(tension) + "," + String(niveau);

  Serial.printf("Batterie : %d mV - %d %%\n",
                tension, niveau);

  if (mqtt.publish(TOPIC_BATTERIE, message.c_str())) {
    mqtt.loop();
    delay(200);
  } else {
    Serial.println("Erreur envoi batterie");
  }
}

// DEEP SLEEP

void attendreMouvement() {
  Serial.println("Attente du prochain mouvement...");

  while (digitalRead(PIR_PIN) == HIGH) {
    delay(100);
  }

  delay(300);

  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  esp_sleep_enable_ext0_wakeup(GPIO_NUM_13, 1);

  Serial.println("Deep sleep : attente PIR");
  Serial.flush();

  esp_deep_sleep_start();
}

void dormirTemporisation() {
  temporisationActive = true;

  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);

  esp_sleep_enable_timer_wakeup(
      (uint64_t)TEMPORISATION * 1000000ULL);

  Serial.printf("Temporisation : %lu secondes\n",
                (unsigned long)TEMPORISATION);

  Serial.println("Entree en deep sleep");
  Serial.flush();

  esp_deep_sleep_start();
}

// PROGRAMME PRINCIPAL

void setup() {
  TimerCAM.begin(true);

  pinMode(PIR_PIN, INPUT);
  pinMode(IR_PIN, OUTPUT);
  digitalWrite(IR_PIN, LOW);

  Serial.println();
  Serial.println("=== NICHOIR CONNECTE ===");

  esp_sleep_wakeup_cause_t reveil =
      esp_sleep_get_wakeup_cause();

  if (reveil == ESP_SLEEP_WAKEUP_TIMER &&
      temporisationActive) {

    temporisationActive = false;

    Serial.println("Fin de temporisation");
    attendreMouvement();
  }

  if (reveil == ESP_SLEEP_WAKEUP_EXT0 &&
      !temporisationActive) {

    Serial.println("Mouvement detecte !");

    if (connecterWiFi() && connecterMQTT()) {
      envoyerPhoto();
      envoyerBatterie();

      mqtt.disconnect();
    } else {
      Serial.println("Transmission impossible");
    }

    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);

    dormirTemporisation();
  }

  temporisationActive = false;

  Serial.println("Demarrage initial");
  Serial.println("Stabilisation du PIR...");

  delay(STABILISATION_PIR);

  Serial.println("PIR stabilise");
  attendreMouvement();
}

void loop() {
}
