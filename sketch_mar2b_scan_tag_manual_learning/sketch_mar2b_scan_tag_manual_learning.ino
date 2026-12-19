#include <Wire.h>
#include <Adafruit_PN532.h>

// ================= CONFIG =================
#define SDA_PIN 4
#define SCL_PIN 5

Adafruit_PN532 nfc(SDA_PIN, SCL_PIN);

// ================= UTILITY =================
void printUID(uint8_t *uid, uint8_t uidLen) {
  Serial.print("UID HEX: ");

  for (int i = 0; i < uidLen; i++) {
    if (uid[i] < 0x10) Serial.print("0");
    Serial.print(uid[i], HEX);
    if (i < uidLen - 1) Serial.print(":");
  }

  Serial.print("   | Length: ");
  Serial.println(uidLen);
}

// ================= LETTURA STABILE =================
bool readTagStable(uint8_t *uidOut, uint8_t *uidLenOut) {
  uint8_t uid1[7], uid2[7];
  uint8_t len1, len2;

  // Prima lettura
  if (!nfc.readPassiveTargetID(
          PN532_MIFARE_ISO14443A,
          uid1,
          &len1,
          50))
    return false;

  delay(10);

  // Seconda lettura di conferma
  if (!nfc.readPassiveTargetID(
          PN532_MIFARE_ISO14443A,
          uid2,
          &len2,
          50))
    return false;

  // Controllo lunghezza
  if (len1 != len2) {
    Serial.println("⚠️ UID instabile (length mismatch)");
    return false;
  }

  // Controllo byte
  for (int i = 0; i < len1; i++) {
    if (uid1[i] != uid2[i]) {
      Serial.println("⚠️ UID instabile (byte mismatch)");
      return false;
    }
  }

  // Copia UID stabile
  *uidLenOut = len1;
  for (int i = 0; i < len1; i++) uidOut[i] = uid1[i];

  return true;
}

// ================= SETUP =================
void setup() {
  Serial.begin(115200);
  delay(1000);

  Serial.println();
  Serial.println("=================================");
  Serial.println("   PN532 UID READER READY");
  Serial.println("   Avvicina un tag NFC...");
  Serial.println("=================================");

  Wire.begin(SDA_PIN, SCL_PIN);

  nfc.begin();

  uint32_t versiondata = nfc.getFirmwareVersion();
  if (!versiondata) {
    Serial.println("❌ PN532 non trovato!");
    while (1);
  }

  Serial.println("✅ PN532 inizializzato");
  nfc.SAMConfig();
}

// ================= LOOP =================
void loop() {
  uint8_t uid[7];
  uint8_t uidLength;

  if (readTagStable(uid, &uidLength)) {
    Serial.println();
    Serial.println("🎯 TAG RILEVATO");
    printUID(uid, uidLength);
    Serial.println("-----------------------------");

    // attesa per evitare spam
    delay(1500);
  }

  delay(50);
}