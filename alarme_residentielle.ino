/*
  alarme_residentielle
  Projet de session 420-5A3-UC — Équipe 9
  Sujet : alarme résidentielle (ESP32 dans Wokwi)

  Capteurs
    GPIO 27  PIR          HIGH = mouvement
    GPIO 14  porte (slide)  gauche = fermée (LOW), droite = ouverte (HIGH)
    clavier 4x4  code PIN local

  Actionneurs
    GPIO 25  buzzer (sirène)
    GPIO 26  LED rouge  = armé / temporisation / alerte
    GPIO 33  LED verte  = désarmé

  Décisions en périphérie (sans Internet)
    - sirène locale
    - temporisation d'entrée 15 s
    - blocage du clavier 60 s après 3 codes erronés

  Clavier : chiffres, # valide, * efface, A arme. Code : 1234
  MQTT    : college-universel/equipe9/{mesures,commande,etat}
*/

#include <WiFi.h>
#include <PubSubClient.h>
#include <Keypad.h>

const char* WIFI_SSID   = "Wokwi-GUEST";
const char* WIFI_PASS   = "";
const char* MQTT_SERVER = "broker.hivemq.com";
const int   MQTT_PORT   = 1883;

const char* T_MESURES  = "college-universel/equipe9/mesures";
const char* T_COMMANDE = "college-universel/equipe9/commande";
const char* T_ETAT     = "college-universel/equipe9/etat";

WiFiClient   wifiClient;
PubSubClient mqtt(wifiClient);

const int PIN_PIR    = 27;
const int PIN_PORTE  = 14;
const int PIN_BUZZER = 25;
const int PIN_LED_R  = 26;
const int PIN_LED_V  = 33;

const byte ROWS = 4, COLS = 4;
char touches[ROWS][COLS] = {
  {'1', '2', '3', 'A'},
  {'4', '5', '6', 'B'},
  {'7', '8', '9', 'C'},
  {'*', '0', '#', 'D'}
};
byte rowPins[ROWS] = {13, 21, 22, 23};
byte colPins[COLS] = {19, 18, 5, 17};
Keypad clavier = Keypad(makeKeymap(touches), rowPins, colPins, ROWS, COLS);

const String CODE_PIN             = "1234";
const unsigned long DELAI_ENTREE  = 15000;
const unsigned long DUREE_BLOCAGE = 60000;
const int MAX_TENTATIVES          = 3;
const unsigned long PERIODE_MESURES = 2000;

enum Etat { DESARME, ARME, TEMPO, ALERTE };
Etat etat = DESARME;

String codeSaisi = "";
int tentatives = 0;
unsigned long blocageJusqua = 0;
unsigned long debutTempo = 0;
unsigned long dernierMesures = 0;
unsigned long dernierWifi = 0;
unsigned long dernierMqtt = 0;
unsigned long dernierSon = 0;
bool sonHaut = false;

bool mouvement = false;
bool porteOuverte = false;
bool dernierMouvement = false;
bool dernierePorte = false;

const char* nomEtat(Etat e) {
  switch (e) {
    case DESARME: return "desarme";
    case ARME:    return "arme";
    case TEMPO:   return "temporisation";
    case ALERTE:  return "alerte";
  }
  return "inconnu";
}

bool clavierBloque() {
  return (long)(blocageJusqua - millis()) > 0;
}

void publierEtat(const char* evenement = nullptr) {
  if (!mqtt.connected()) return;
  String msg = "{\"statut\":\"";
  msg += nomEtat(etat);
  msg += "\"";
  if (evenement) {
    msg += ",\"evenement\":\"";
    msg += evenement;
    msg += "\"";
  }
  msg += "}";
  mqtt.publish(T_ETAT, msg.c_str(), true);
  Serial.println("[ETAT] " + msg);
}

void publierMesures() {
  if (!mqtt.connected()) return;
  String msg = "{\"mouvement\":\"";
  msg += mouvement ? "detecte" : "aucun";
  msg += "\",\"porte\":\"";
  msg += porteOuverte ? "ouverte" : "fermee";
  msg += "\"}";
  mqtt.publish(T_MESURES, msg.c_str());
  Serial.println("[MESURES] " + msg);
}

void armer() {
  if (porteOuverte) {
    Serial.println("Armement refuse : porte ouverte");
    publierEtat("armement_refuse_porte_ouverte");
    return;
  }
  etat = ARME;
  codeSaisi = "";
  tentatives = 0;
  publierEtat("arme");
  Serial.println("Systeme ARME");
}

void desarmer() {
  etat = DESARME;
  codeSaisi = "";
  tentatives = 0;
  noTone(PIN_BUZZER);
  publierEtat("desarme");
  Serial.println("Systeme DESARME");
}

void declencherAlerte(const char* raison) {
  etat = ALERTE;
  codeSaisi = "";
  Serial.print("ALERTE : ");
  Serial.println(raison);
  publierEtat(raison);
}

void validerCode() {
  if (clavierBloque()) return;

  if (codeSaisi == CODE_PIN) {
    Serial.println("Code correct");
    tentatives = 0;
    if (etat != DESARME) desarmer();
    else publierEtat("code_correct");
  } else {
    tentatives++;
    Serial.printf("Code errone (%d/%d)\n", tentatives, MAX_TENTATIVES);
    if (tentatives >= MAX_TENTATIVES) {
      blocageJusqua = millis() + DUREE_BLOCAGE;
      tentatives = 0;
      Serial.println("Clavier bloque 60 s");
      declencherAlerte("code_errone_x3");
    }
  }
  codeSaisi = "";
}

void gererClavier() {
  char k = clavier.getKey();
  if (!k) return;

  if (clavierBloque()) {
    Serial.println("Clavier bloque");
    return;
  }

  if (k == '#') {
    validerCode();
  } else if (k == '*') {
    codeSaisi = "";
    Serial.println("Saisie effacee");
  } else if (k == 'A') {
    if (etat == DESARME) armer();
  } else if (k >= '0' && k <= '9') {
    if (codeSaisi.length() < 8) codeSaisi += k;
    Serial.println("Saisie : " + String(codeSaisi.length()) + " chiffre(s)");
  }
}

void lireCapteurs() {
  mouvement    = digitalRead(PIN_PIR) == HIGH;
  porteOuverte = digitalRead(PIN_PORTE) == HIGH;

  if (mouvement != dernierMouvement || porteOuverte != dernierePorte) {
    dernierMouvement = mouvement;
    dernierePorte = porteOuverte;
    Serial.print("Porte ");
    Serial.print(porteOuverte ? "OUVERTE" : "FERMEE");
    Serial.print(" | mouvement ");
    Serial.println(mouvement ? "DETECTE" : "aucun");
    publierMesures();
  }
}

void gererEtat() {
  if (etat == ARME) {
    if (mouvement || porteOuverte) {
      etat = TEMPO;
      debutTempo = millis();
      codeSaisi = "";
      Serial.println("Intrusion : 15 s pour saisir le code");
      publierEtat("temporisation");
    }
  } else if (etat == TEMPO) {
    if (millis() - debutTempo >= DELAI_ENTREE) {
      declencherAlerte("delai_expire");
    }
  }
}

void gererSorties() {
  bool desarme = (etat == DESARME);
  digitalWrite(PIN_LED_V, desarme ? HIGH : LOW);
  digitalWrite(PIN_LED_R, desarme ? LOW : HIGH);

  if (etat == ALERTE) {
    if (millis() - dernierSon >= 300) {
      dernierSon = millis();
      sonHaut = !sonHaut;
      tone(PIN_BUZZER, sonHaut ? 1500 : 1000);
    }
  } else if (etat == TEMPO) {
    if (millis() - dernierSon >= 500) {
      dernierSon = millis();
      sonHaut = !sonHaut;
      if (sonHaut) tone(PIN_BUZZER, 2000);
      else noTone(PIN_BUZZER);
    }
  } else {
    noTone(PIN_BUZZER);
  }
}

void callbackMqtt(char* topic, byte* payload, unsigned int length) {
  String msg = "";
  for (unsigned int i = 0; i < length; i++) msg += (char)payload[i];
  msg.toLowerCase();
  Serial.println("[COMMANDE] " + msg);

  if (msg.indexOf("desarmer") >= 0) {
    desarmer();
  } else if (msg.indexOf("armer") >= 0) {
    armer();
  }
}

void gererWifiMqtt() {
  if (WiFi.status() != WL_CONNECTED) {
    if (millis() - dernierWifi > 5000) {
      dernierWifi = millis();
      Serial.println("Connexion Wi-Fi...");
      WiFi.begin(WIFI_SSID, WIFI_PASS, 6);
    }
    return;
  }

  if (!mqtt.connected()) {
    if (millis() - dernierMqtt > 5000) {
      dernierMqtt = millis();
      String id = "esp32-equipe9-" + String((uint32_t)esp_random(), HEX);
      Serial.println("Connexion MQTT...");
      if (mqtt.connect(id.c_str())) {
        mqtt.subscribe(T_COMMANDE);
        Serial.println("MQTT connecte, abonne a " + String(T_COMMANDE));
        publierEtat("connecte");
        publierMesures();
      }
    }
  } else {
    mqtt.loop();
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(PIN_PIR, INPUT);
  pinMode(PIN_PORTE, INPUT_PULLUP);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_V, OUTPUT);
  digitalWrite(PIN_LED_V, HIGH);

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS, 6);

  mqtt.setServer(MQTT_SERVER, MQTT_PORT);
  mqtt.setCallback(callbackMqtt);
  mqtt.setBufferSize(256);

  Serial.println("Alarme residentielle — equipe 9");
  Serial.println("Interrupteur a GAUCHE = porte fermee. A droite = ouverte.");
  Serial.println("Code 1234 puis #. Touche A = armer. * = effacer.");
  Serial.println("PIR : cliquer le capteur puis Simulate Motion.");
}

void loop() {
  gererWifiMqtt();
  lireCapteurs();
  gererClavier();
  gererEtat();
  gererSorties();

  if (millis() - dernierMesures >= PERIODE_MESURES) {
    dernierMesures = millis();
    publierMesures();
  }
}
