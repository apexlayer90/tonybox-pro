#include <Wire.h>
#include <Adafruit_PN532.h>
#include <DFRobotDFPlayerMini.h>
#include <HardwareSerial.h>
#include <FastLED.h>
#include <EEPROM.h>

// ================= CONFIG =================
#define MAX_TAGS 5
#define UID_SIZE 7
#define EEPROM_SIZE 256

#define SDA_PIN 4
#define SCL_PIN 5
#define MIC_PIN 0

#define LED_PIN 6
#define NUM_LEDS 16
#define BRIGHTNESS 180

#define BTN_LEARN 7
#define BTN_NEXT 8
#define BTN_PREV 9
#define BTN_DEBOUNCE 180
#define TIMEOUT_TAG 500
#define PREV_DOUBLE_PRESS 2000

// ================= OGGETTI =================
Adafruit_PN532 nfc(SDA_PIN, SCL_PIN);
HardwareSerial mp3Serial(1);
DFRobotDFPlayerMini player;
CRGB leds[NUM_LEDS];

// ================= STATO =================
uint8_t learnedTags[MAX_TAGS][UID_SIZE];
uint8_t learnedLen[MAX_TAGS];
uint8_t tagCount = 0;
uint8_t totalTagsLearned = 0;

bool tagAttivo = false;
uint8_t cartellaCorrente = 0;
uint8_t tracciaCorrente = 0;
uint8_t tracciaPrev = 0;
unsigned long ultimoSuccess = 0;

uint8_t playlist[255];
uint8_t playlistIndex = 0;

unsigned long lastNextBtnTime = 0;
unsigned long lastPrevBtnTime = 0;
unsigned long lastPrevPressTime = 0;
unsigned long lastDebugTime = 0;
int micBase = 2000;

// ================= CONFIGURAZIONE CARTELLE =================
uint8_t tracksPerFolder[6] = {
  0,   // indice 0 non usato
  1,   // cartella 01: 1 file
  1,   // cartella 02: 1 file
  28,  // cartella 03: 28 file
  12,  // cartella 04: 12 file
  1    // cartella 05: 1 file
};

// ================= DEBUG =================
void printUID(uint8_t *uid, uint8_t uidLen) {
  Serial.print("[");
  for (int i = 0; i < uidLen; i++) {
    if (uid[i] < 0x10) Serial.print("0");
    Serial.print(uid[i], HEX);
    if (i < uidLen - 1) Serial.print(":");
  }
  Serial.print("] len=");
  Serial.print(uidLen);
}

void dumpTagsDebug() {
  Serial.println("\n======== TAG IN MEMORIA ========");
  Serial.print("tagCount: "); Serial.println(tagCount);
  Serial.print("totalTagsLearned: "); Serial.println(totalTagsLearned);
  for (int i = 0; i < MAX_TAGS; i++) {
    Serial.print("  Slot ");
    Serial.print(i);
    Serial.print(" → Folder ");
    Serial.print(i + 1);
    Serial.print(" | ");
    if (learnedLen[i] > 0) {
      printUID(learnedTags[i], learnedLen[i]);
    } else {
      Serial.print("[ VUOTO ]");
    }
    Serial.println();
  }
  Serial.println("================================\n");
}

// ================= LED FEEDBACK =================
void flashColor(CRGB color, int times, int delayMs) {
  for (int i = 0; i < times; i++) {
    fill_solid(leds, NUM_LEDS, color);
    FastLED.show();
    delay(delayMs);
    FastLED.clear();
    FastLED.show();
    delay(delayMs);
  }
}

void feedbackRecognized() {
  flashColor(CRGB::Green, 2, 120);
}

void feedbackLearn() {
  totalTagsLearned++;

  bool showRed = false;
  if (totalTagsLearned > MAX_TAGS) {
    if ((totalTagsLearned - 1) % MAX_TAGS == 0) {
      showRed = true;
    }
  }

  if (showRed) flashColor(CRGB::Red, 2, 150);
  flashColor(CRGB::Green, 2, 120);
}

// ================= EEPROM =================
void clearEEPROM() {
  for (int i = 0; i < EEPROM_SIZE; i++) EEPROM.write(i, 0);
  EEPROM.commit();
  totalTagsLearned = 0;
  tagCount = 0;
  for (int i = 0; i < MAX_TAGS; i++) {
    learnedLen[i] = 0;
    for (int j = 0; j < UID_SIZE; j++) learnedTags[i][j] = 0;
  }
  Serial.println("EEPROM cancellata!");
}

void loadTagsFromEEPROM() {
  int addr = 0;

  tagCount = EEPROM.read(addr++);
  if (tagCount > MAX_TAGS) tagCount = 0;

  for (int i = 0; i < MAX_TAGS; i++) {
    learnedLen[i] = EEPROM.read(addr++);
    if (learnedLen[i] > UID_SIZE) learnedLen[i] = 0;
    for (int j = 0; j < UID_SIZE; j++) {
      learnedTags[i][j] = EEPROM.read(addr++);
    }
  }

  totalTagsLearned = EEPROM.read(EEPROM_SIZE - 1);
  if (totalTagsLearned == 255) totalTagsLearned = 0;

  dumpTagsDebug();
}

void saveTagsToEEPROM() {
  int addr = 0;

  EEPROM.write(addr++, tagCount);
  for (int i = 0; i < MAX_TAGS; i++) {
    EEPROM.write(addr++, learnedLen[i]);
    for (int j = 0; j < UID_SIZE; j++) {
      EEPROM.write(addr++, learnedTags[i][j]);
    }
  }
  EEPROM.write(EEPROM_SIZE - 1, totalTagsLearned);
  EEPROM.commit();
}

// ================= UID MATCHING =================
bool uidMatch(uint8_t *uid, uint8_t uidLen, int slot) {
  if (uidLen != learnedLen[slot]) return false;
  for (int i = 0; i < uidLen; i++) {
    if (uid[i] != learnedTags[slot][i]) return false;
  }
  return true;
}

// Lettura NFC con doppia conferma per UID instabili
bool leggiTagAffidabile(uint8_t *uid, uint8_t *uidLen) {
  uint8_t uid1[UID_SIZE], uid2[UID_SIZE];
  uint8_t len1, len2;

  // Prima lettura
  if (!nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid1, &len1, 50)) return false;
  delay(10);
  // Seconda lettura di conferma
  if (!nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid2, &len2, 50)) return false;

  // Confronta le due letture
  if (len1 != len2) {
    Serial.println("[NFC] UID instabile! Lunghezze diverse tra le due letture.");
    return false;
  }
  for (int i = 0; i < len1; i++) {
    if (uid1[i] != uid2[i]) {
      Serial.println("[NFC] UID instabile! Bytes diversi tra le due letture.");
      return false;
    }
  }

  // UID confermato stabile
  *uidLen = len1;
  for (int i = 0; i < len1; i++) uid[i] = uid1[i];
  return true;
}

uint8_t getFolderFromUID(uint8_t *uid, uint8_t uidLen) {
  for (int i = 0; i < MAX_TAGS; i++) {
    if (learnedLen[i] > 0 && uidMatch(uid, uidLen, i)) {
      return i + 1;
    }
  }
  return 0;
}

// ================= CIRCULAR BUFFER LEARNING =================
void handleLearn(uint8_t *uid, uint8_t uidLen) {
  Serial.print("[LEARN] Tag: ");
  printUID(uid, uidLen);
  Serial.println();

  // Controlla se già memorizzato
  for (int i = 0; i < MAX_TAGS; i++) {
    if (learnedLen[i] > 0 && uidMatch(uid, uidLen, i)) {
      Serial.print("  → Già in slot ");
      Serial.print(i);
      Serial.print(" (folder ");
      Serial.print(i + 1);
      Serial.println(")");
      flashColor(CRGB::Yellow, 3, 100);
      return;
    }
  }

  // Buffer circolare
  uint8_t writeIndex = totalTagsLearned % MAX_TAGS;

  learnedLen[writeIndex] = uidLen;
  for (int j = 0; j < UID_SIZE; j++) {
    learnedTags[writeIndex][j] = (j < uidLen) ? uid[j] : 0;
  }

  if (tagCount < MAX_TAGS) tagCount++;

  feedbackLearn(); // Incrementa totalTagsLearned
  saveTagsToEEPROM();

  Serial.print("  → Scritto in slot ");
  Serial.print(writeIndex);
  Serial.print(" (folder ");
  Serial.print(writeIndex + 1);
  Serial.println(")");
  dumpTagsDebug();
}

// ================= SHUFFLE E LOOP =================
void generaPlaylistShuffle(uint8_t folder) {
  if (folder < 1 || folder > 5) return;
  uint8_t total = tracksPerFolder[folder];
  if (total == 0) return;

  for (int i = 0; i < total; i++) playlist[i] = i + 1;

  for (int i = total - 1; i > 0; i--) {
    int j = random(0, i + 1);
    uint8_t t = playlist[i];
    playlist[i] = playlist[j];
    playlist[j] = t;
  }
  playlistIndex = 0;
}

uint8_t prossimaTraccia() {
  if (cartellaCorrente < 1 || cartellaCorrente > 5) return 1;
  uint8_t total = tracksPerFolder[cartellaCorrente];
  if (playlistIndex >= total) {
    generaPlaylistShuffle(cartellaCorrente);
  }
  return playlist[playlistIndex++];
}

// ================= PULSANTI =================
void handleButtons() {
  unsigned long now = millis();

  // ===== NEXT: prossima traccia casuale =====
  if (!digitalRead(BTN_NEXT) && (now - lastNextBtnTime >= BTN_DEBOUNCE)) {
    lastNextBtnTime = now;
    if (!tagAttivo) return;

    tracciaPrev = tracciaCorrente;
    uint8_t t = prossimaTraccia();
    player.stop();
    delay(120);
    player.playFolder(cartellaCorrente, t);
    tracciaCorrente = t;

    Serial.print("[BTN] NEXT → Traccia: ");
    Serial.println(t);
  }

  // ===== PREV: logica doppia pressione =====
  if (!digitalRead(BTN_PREV) && (now - lastPrevBtnTime >= BTN_DEBOUNCE)) {
    lastPrevBtnTime = now;
    if (!tagAttivo) return;

    bool isDouble = (now - lastPrevPressTime < PREV_DOUBLE_PRESS) && (tracciaPrev > 0);
    lastPrevPressTime = now;

    uint8_t t;
    if (isDouble) {
      t = tracciaPrev;
      tracciaCorrente = t;
      Serial.print("[BTN] PREV x2 → Precedente: ");
    } else {
      t = tracciaCorrente;
      Serial.print("[BTN] PREV x1 → Ricomincia: ");
    }
    Serial.println(t);

    player.stop();
    delay(120);
    player.playFolder(cartellaCorrente, t);
  }
}

// ================= LED AUDIO REACTIVE =================
void calibraMicrofono() {
  long sum = 0;
  for (int i = 0; i < 200; i++) {
    sum += analogRead(MIC_PIN);
    delay(5);
  }
  micBase = sum / 200;
}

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

// ================= RIPRODUZIONE AUTOMATICA =================
void checkAutoNext() {
  if (!tagAttivo) return;
  if (player.readState() == 512) {
    delay(100);
    tracciaPrev = tracciaCorrente;
    uint8_t t = prossimaTraccia();
    player.playFolder(cartellaCorrente, t);
    tracciaCorrente = t;
    Serial.print("[AUTO] Prossima traccia: ");
    Serial.println(t);
  }
}

// ================= SETUP =================
void setup() {
  Serial.begin(115200);

  EEPROM.begin(EEPROM_SIZE);

  FastLED.addLeds<WS2812, LED_PIN, GRB>(leds, NUM_LEDS);
  FastLED.setBrightness(BRIGHTNESS);

  pinMode(BTN_LEARN, INPUT_PULLUP);

  delay(2000);
  if (!digitalRead(BTN_LEARN)) {
    clearEEPROM();
    flashColor(CRGB::Red, 5, 150);
  }

  loadTagsFromEEPROM();

  pinMode(BTN_NEXT, INPUT_PULLUP);
  pinMode(BTN_PREV, INPUT_PULLUP);
  pinMode(2, OUTPUT);

  Wire.begin(SDA_PIN, SCL_PIN);

  nfc.begin();
  if (!nfc.getFirmwareVersion()) {
    Serial.println("Errore NFC!");
    while (1);
  }
  nfc.SAMConfig();

  mp3Serial.begin(9600, SERIAL_8N1, 20, 21);
  if (!player.begin(mp3Serial)) {
    Serial.println("Errore DFPlayer!");
    while (1);
  }

  player.volume(25);
  calibraMicrofono();
  randomSeed(analogRead(A0));

  Serial.println("TonyBox PRO V2 - Pronto!");
}

// ================= LOOP =================
void loop() {
  unsigned long now = millis();

  handleButtons();
  checkAutoNext();
  if (tagAttivo) aggiornaLED();

  uint8_t uid[UID_SIZE];
  uint8_t uidLength;

  bool success = leggiTagAffidabile(uid, &uidLength);

  if (success) {
    ultimoSuccess = now;

    // Modalità learning
    if (!digitalRead(BTN_LEARN)) {
      handleLearn(uid, uidLength);
      delay(1000);
      return;
    }

    uint8_t folder = getFolderFromUID(uid, uidLength);

    // Debug throttled: stampa solo ogni secondo quando il tag non viene riconosciuto
    if (folder == 0 && !tagAttivo && (now - lastDebugTime > 1000)) {
      lastDebugTime = now;
      Serial.print("[NFC] Tag letto: ");
      printUID(uid, uidLength);
      Serial.println(" → NESSUN MATCH!");
      Serial.println("  Controlla il Serial Monitor: i bytes sopra devono coincidere con uno slot.");
      dumpTagsDebug();
    }

    if (folder > 0 && !tagAttivo) {
      Serial.print("[NFC] Tag riconosciuto → Folder ");
      Serial.print(folder);
      Serial.print(" | UID: ");
      printUID(uid, uidLength);
      Serial.println();

      feedbackRecognized();
      digitalWrite(2, HIGH);

      cartellaCorrente = folder;
      tracciaPrev = 0;
      generaPlaylistShuffle(cartellaCorrente);

      uint8_t traccia = prossimaTraccia();
      player.stop();
      delay(120);
      player.playFolder(cartellaCorrente, traccia);
      tracciaCorrente = traccia;
      tagAttivo = true;

      Serial.print("[PLAY] Folder ");
      Serial.print(cartellaCorrente);
      Serial.print(" - Traccia ");
      Serial.println(traccia);
    }
  }

  if (tagAttivo && (now - ultimoSuccess > TIMEOUT_TAG)) {
    digitalWrite(2, LOW);
    player.pause();
    tagAttivo = false;
    Serial.println("[NFC] Tag rimosso - Stop");
  }

  delay(20);
}
