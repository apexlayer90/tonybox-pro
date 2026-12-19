#include <Wire.h>
#include <Adafruit_PN532.h>
#include <DFRobotDFPlayerMini.h>
#include <HardwareSerial.h>
#include <FastLED.h>

// =================================================
// ===== PN532 =====
#define SDA_PIN 4
#define SCL_PIN 5
Adafruit_PN532 nfc(SDA_PIN, SCL_PIN);

// =================================================
// ===== DFPLAYER =====
HardwareSerial mp3Serial(1);
DFRobotDFPlayerMini player;

// =================================================
// ===== MICROFONO =====
#define MIC_PIN 0

// =================================================
// ===== WS2812 =====
#define LED_PIN 6
#define NUM_LEDS 16          // ⚠️ CAMBIA SOLO se cambi numero LED fisici
#define BRIGHTNESS 180
CRGB leds[NUM_LEDS];

// =================================================
// ===== PULSANTI =====
#define BTN_PLAY 7
#define BTN_NEXT 8
#define BTN_PREV 9
#define BTN_DEBOUNCE 180
#define DOUBLE_CLICK_TIME 2000

bool statoPlay = true;
unsigned long lastBtnTime = 0;
unsigned long lastPrevClick = 0;
int prevClickCount = 0;
bool attesaDoppioClick = false;

// =================================================
// ===== CONFIG =====
#define TIMEOUT_TAG 500

// =================================================
// ===== STATO =====
bool tagAttivo = false;
uint8_t cartellaCorrente = 0;
unsigned long ultimoSuccess = 0;

// =================================================
// ===== PLAYLIST =====
uint8_t playlist[255];
uint8_t playlistIndex = 0;

// =================================================
// ===== AUDIO =====
int micBase = 2000;

// =================================================
// ✏️✏️✏️ MODIFICA SOLO QUI QUANDO CAMBI LA SD ✏️✏️✏️
// SINISTRA = NUMERO CARTELLA
// DESTRA   = NUMERO FILE MP3 DENTRO
// =================================================
uint8_t tracksPerFolder[21] = {
  0,   // NON TOCCARE (indice 0)

  3,   // cartella 01 → CAMBIA se modifichi i file
  3,  // cartella 02 → ESEMPIO TUO
  28,   // cartella 03
  3,   // cartella 04
  3,   // cartella 05
  3,   // cartella 06
  3,   // cartella 07
  3,   // cartella 08
  3,   // cartella 09
  3,   // cartella 10
  3,   // cartella 11
  3,   // cartella 12
  12,  // cartella 13 → ESEMPIO TUO
  3,   // cartella 14
  3,   // cartella 15
  3,   // cartella 16
  3,   // cartella 17
  3,   // cartella 18
  3,   // cartella 19
  3    // cartella 20
};

// =================================================
// 🏷️ MAPPA TAG → CARTELLE
// =================================================
uint8_t getFolderFromUID(uint8_t uid2) {
  switch(uid2) {
    case 0xBC: return 1;
    case 0xBB: return 2;
    case 0xBA: return 3;
    case 0xB9: return 4;
    case 0x06: return 5;
    case 0x05: return 6;
    case 0x04: return 7;
    case 0x03: return 8;
    case 0x02: return 9;
    case 0x01: return 10;
    case 0x00: return 11;
    case 0xFF: return 12;
    case 0xFE: return 13;
    case 0xFD: return 14;
    case 0xFC: return 15;
    case 0xFB: return 16;
    case 0x6E: return 17;
    case 0x6D: return 18;
    case 0x6C: return 19;
    case 0x6B: return 20;
    default: return 0;
  }
}

// =================================================
// 🎲 CREA PLAYLIST SHUFFLE
// =================================================
void generaPlaylistShuffle(uint8_t folder) {
  uint8_t total = tracksPerFolder[folder];
  if (total == 0) return;

  for (int i = 0; i < total; i++) {
    playlist[i] = i + 1;
  }

  for (int i = total - 1; i > 0; i--) {
    int j = random(0, i + 1);
    uint8_t t = playlist[i];
    playlist[i] = playlist[j];
    playlist[j] = t;
  }

  playlistIndex = 0;
}

// =================================================
// ▶️ PROSSIMA TRACCIA
// =================================================
uint8_t prossimaTraccia() {
  uint8_t total = tracksPerFolder[cartellaCorrente];
  if (playlistIndex >= total) {
    generaPlaylistShuffle(cartellaCorrente);
  }
  return playlist[playlistIndex++];
}

// =================================================
// ⏪ TRACCIA PRECEDENTE
// =================================================
uint8_t tracciaPrecedente() {
  uint8_t total = tracksPerFolder[cartellaCorrente];
  if (playlistIndex > 1) playlistIndex -= 2;
  else playlistIndex = total - 1;
  return playlist[playlistIndex];
}

// =================================================
// 🔘 GESTIONE PULSANTI
// =================================================
void gestisciPulsanti() {
  unsigned long now = millis();

  if (attesaDoppioClick && (now - lastPrevClick > DOUBLE_CLICK_TIME)) {
    if (tagAttivo && prevClickCount == 1) {
      uint8_t idx = (playlistIndex == 0) ? 0 : playlistIndex - 1;
      uint8_t traccia = playlist[idx];
      player.stop();
      delay(120);
      player.playFolder(cartellaCorrente, traccia);
      statoPlay = true;
    }
    attesaDoppioClick = false;
    prevClickCount = 0;
  }

  if (millis() - lastBtnTime < BTN_DEBOUNCE) return;

  if (!digitalRead(BTN_PLAY)) {
    lastBtnTime = millis();
    if (!tagAttivo) return;
    statoPlay = !statoPlay;
    if (statoPlay) player.start();
    else player.pause();
  }

  if (!digitalRead(BTN_NEXT)) {
    lastBtnTime = millis();
    if (tagAttivo) {
      uint8_t traccia = prossimaTraccia();
      player.stop();
      delay(120);
      player.playFolder(cartellaCorrente, traccia);
      statoPlay = true;
    }
  }

  if (!digitalRead(BTN_PREV)) {
    lastBtnTime = millis();

    if (!tagAttivo) {
      prevClickCount = 0;
      attesaDoppioClick = false;
      return;
    }

    if (!attesaDoppioClick) {
      lastPrevClick = now;
      prevClickCount = 1;
      attesaDoppioClick = true;
    } else {
      if (now - lastPrevClick <= DOUBLE_CLICK_TIME) {
        uint8_t traccia = tracciaPrecedente();
        player.stop();
        delay(120);
        player.playFolder(cartellaCorrente, traccia);
        statoPlay = true;
        attesaDoppioClick = false;
        prevClickCount = 0;
      }
    }
  }
}

// =================================================
// 🎤 CALIBRA MICROFONO
// =================================================
void calibraMicrofono() {
  long sum = 0;
  for (int i = 0; i < 200; i++) {
    sum += analogRead(MIC_PIN);
    delay(5);
  }
  micBase = sum / 200;
}

// =================================================
// 🌈 LED AUDIO REACTIVE
// =================================================
void aggiornaLED() {
  int val = analogRead(MIC_PIN);
  int diff = abs(val - micBase);
  diff *= 8;

  int brightness = map(diff, 0, 600, 30, BRIGHTNESS);
  brightness = constrain(brightness, 30, BRIGHTNESS);

  static uint8_t hue = 0;
  hue += 2;

  fill_solid(leds, NUM_LEDS, CHSV(hue, 255, brightness));
  FastLED.show();
}

// =================================================
// ================== SETUP ========================
// =================================================
void setup() {
  Serial.begin(115200);
  delay(1000);

  randomSeed(micros());

  pinMode(2, OUTPUT);
  pinMode(MIC_PIN, INPUT);
  analogSetPinAttenuation(MIC_PIN, ADC_11db);

  pinMode(BTN_PLAY, INPUT_PULLUP);
  pinMode(BTN_NEXT, INPUT_PULLUP);
  pinMode(BTN_PREV, INPUT_PULLUP);

  FastLED.addLeds<WS2812, LED_PIN, GRB>(leds, NUM_LEDS);
  FastLED.setBrightness(BRIGHTNESS);
  FastLED.clear();
  FastLED.show();

  Wire.begin(SDA_PIN, SCL_PIN);

  nfc.begin();
  if (!nfc.getFirmwareVersion()) while (1);
  nfc.SAMConfig();

  mp3Serial.begin(9600, SERIAL_8N1, 20, 21);
  if (!player.begin(mp3Serial)) while (1);

  player.volume(25);

  calibraMicrofono();

  Serial.println("✅ TonyBox PRO pronto!");
}

// =================================================
// =================== LOOP ========================
// =================================================
void loop() {
  unsigned long now = millis();

  gestisciPulsanti();

  if (tagAttivo) {
    aggiornaLED();
  }

  if (player.available()) {
    if (player.readType() == DFPlayerPlayFinished && tagAttivo) {
      uint8_t traccia = prossimaTraccia();
      player.stop();
      delay(120);
      player.playFolder(cartellaCorrente, traccia);
      statoPlay = true;
    }
  }

  uint8_t uid[7];
  uint8_t uidLength;

  bool success = nfc.readPassiveTargetID(
      PN532_MIFARE_ISO14443A,
      uid,
      &uidLength,
      50);

  if (success) {
    ultimoSuccess = now;
    uint8_t folder = getFolderFromUID(uid[2]);

    if (folder > 0 && !tagAttivo) {
      digitalWrite(2, HIGH);

      cartellaCorrente = folder;
      generaPlaylistShuffle(cartellaCorrente);

      uint8_t traccia = prossimaTraccia();
      player.stop();
      delay(120);
      player.playFolder(cartellaCorrente, traccia);

      tagAttivo = true;
      statoPlay = true;
    }
  }

  if (tagAttivo && (now - ultimoSuccess > TIMEOUT_TAG)) {
    digitalWrite(2, LOW);
    player.pause();
    tagAttivo = false;
    statoPlay = false;
  }

  delay(20);
}