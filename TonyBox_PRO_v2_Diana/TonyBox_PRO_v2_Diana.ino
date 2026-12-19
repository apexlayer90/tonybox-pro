// =================================================
// TonyBox PRO - versione unita + MONITOR SERIALE COMPLETO
// Apri il Monitor Seriale a 115200 baud per vedere tutto.
//
// MODIFICHE anti "trrrr" (brownout), marcate con 🆕:
//  - SOFT-START VOLUME: il volume parte basso a ogni traccia e sale piano
//    (cosi' non serve piu' abbassare e rialzare a mano)
//  - BRIGHTNESS 70 + limite di corrente LED (setMaxPowerInVoltsAndMilliamps)
//  - stampa del motivo dell'ultimo reset (9 = BROWNOUT)
// =================================================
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
#define BRIGHTNESS 70        // ✏️🆕 luminosita' massima 0-255
#define LED_MAX_MA 250       // ✏️🆕 corrente massima LED in mA (FastLED abbassa la luminosita' da solo se serve)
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
#define TIMEOUT_TAG 2000     // ms senza tag prima di mettere in pausa

// =================================================
// 🔊 SOFT-START VOLUME 🆕
// A ogni nuova traccia il volume riparte da VOLUME_START e sale di 1
// ogni RAMP_MS fino a VOLUME_DF. Cosi' il picco di corrente iniziale
// dell'amplificatore e' molto piu' basso, anche col PAM al massimo.
// =================================================
#define VOLUME_DF 22         // ✏️ volume finale 0-30 (poi regola col potenziometro del PAM)
#define VOLUME_START 3       // ✏️ volume di partenza a ogni traccia
#define RAMP_MS 120          // ✏️ ms tra un gradino e l'altro (120 ms x 27 gradini ≈ 3 s). Piu' alto = salita piu' lenta
uint8_t volumeAttuale = VOLUME_START;
unsigned long ultimoGradino = 0;

// =================================================
// ===== STATO =====
bool tagAttivo = false;
uint8_t cartellaCorrente = 0;
unsigned long ultimoSuccess = 0;
uint8_t uidAttivoB0 = 0;
uint8_t uidAttivoB2 = 0;
bool uidAttivoValido = false;
bool dfOk = false;           // true se il DFPlayer e' stato trovato
bool nfcOk = false;          // true se il lettore tag PN532 e' stato trovato
bool micOk = false;          // true se il microfono sembra collegato
int micMin = 0, micMax = 0;  // valori letti in calibrazione (per debug)

// 🔊 Sale di 1 gradino ogni RAMP_MS fino a VOLUME_DF (chiamata dal loop) 🆕
void rampaVolume() {
  if (!dfOk) return;
  if (volumeAttuale >= VOLUME_DF) return;
  if (millis() - ultimoGradino < RAMP_MS) return;
  ultimoGradino = millis();
  player.volume(++volumeAttuale);
}

// =================================================
// ===== PLAYLIST =====
uint8_t playlist[255];
uint8_t playlistIndex = 0;

// =================================================
// ===== AUDIO =====
int micBase = 2000;

// =================================================
// ✏️✏️✏️ CONTROLLO CARTELLE SD ✏️✏️✏️
// true  = suona SOLO le cartelle elencate in cartelleSD
// false = prova a suonare QUALSIASI cartella (utile per i test)
// =================================================
#define CONTROLLO_CARTELLE_SD false   // ← false = come il vecchio codice (tutti i tag suonano)

// ✏️ Cartelle che hai davvero sulla SD (es: { 7, 14, 21, 22 })
//    Se il tag e' riconosciuto ma la cartella non e' qui → LED bianco, niente musica
const uint8_t cartelleSD[] = { 1 };   // ← usata SOLO se CONTROLLO_CARTELLE_SD e' true
const uint8_t numCartelleSD = sizeof(cartelleSD);

bool cartellaEsiste(uint8_t folder) {
  if (!CONTROLLO_CARTELLE_SD) return true;
  for (int i = 0; i < numCartelleSD; i++) {
    if (cartelleSD[i] == folder) return true;
  }
  return false;
}

// =================================================
// ✏️✏️✏️ NUMERO DI FILE MP3 PER OGNI CARTELLA ✏️✏️✏️
// Indice = numero cartella, valore = numero file MP3 dentro
// =================================================
uint8_t tracksPerFolder[51] = {
  0,    // 00 - NON TOCCARE
  27,   // 01
  27,   // 02
  28,   // 03
  28,   // 04
  54,   // 05
  50,   // 06
  0,    // 07 - RIMOSSA (appartiene a un altro box)
  3,    // 08
  3,    // 09
  3,    // 10
  3,    // 11
  5,    // 12
  11,   // 13
  3,    // 14
  3,    // 15
  3,    // 16
  3,    // 17
  3,    // 18
  3,    // 19
  3,    // 20
  3,    // 21
  3,    // 22
  3,    // 23
  3,    // 24
  3,    // 25
  3,    // 26
  3,    // 27
  3,    // 28
  3,    // 29
  3,    // 30
  3,    // 31
  3,    // 32
  3,    // 33
  3,    // 34
  3,    // 35
  3,    // 36
  3,    // 37
  3,    // 38
  3,    // 39
  3,    // 40
  3,    // 41
  3,    // 42
  3,    // 43
  3,    // 44
  3,    // 45
  3,    // 46
  3,    // 47
  3,    // 48
  3,    // 49
  3     // 50
};

// =================================================
// 🏷️ MAPPA TAG → CARTELLA
//
// ✏️✏️✏️ QUI VANNO GLI UID DEI TAG NFC CHE USI ✏️✏️✏️
// Apri il Monitor Seriale (115200 baud), avvicina un tag e leggi
// "Tag SCONOSCIUTO, UID: 0x.. 0x.. ..." poi aggiungi qui sotto
// un "case" per ogni tag, con il numero della cartella SD da suonare.
//
// Esempio (togli i // e adatta ai TUOI byte):
//   if (uid[0] == 0xXX) {        // 1° byte del tuo UID
//     switch (uid[2]) {          // 3° byte = distingue un tag dall'altro
//       case 0xAA: return 1;     // tag 0xAA → cartella 01
//       case 0xBB: return 2;     // tag 0xBB → cartella 02
//       default:   return 0;
//     }
//   }
// =================================================
uint8_t getFolderFromUID(uint8_t *uid, uint8_t uidLength) {
  if (uidLength != 7) return 0;

  // 👉👉👉 INSERISCI QUI GLI UID DEI TAG NFC CHE USI 👈👈👈

  return 0;   // tag non in elenco → nessuna cartella
}

// =================================================
// 🐞 DEBUG: stampa gli eventi/errori del DFPlayer
// =================================================
void printDetail(uint8_t type, int value) {
  switch (type) {
    case TimeOut:               Serial.println("DF: timeout (nessuna risposta)"); break;
    case WrongStack:            Serial.println("DF: stack errato"); break;
    case DFPlayerCardInserted:  Serial.println("DF: SD inserita"); break;
    case DFPlayerCardRemoved:   Serial.println("DF: SD RIMOSSA"); break;
    case DFPlayerCardOnline:    Serial.println("DF: SD online"); break;
    case DFPlayerUSBInserted:   Serial.println("DF: USB inserita"); break;
    case DFPlayerUSBRemoved:    Serial.println("DF: USB rimossa"); break;
    case DFPlayerPlayFinished:
      Serial.print("DF: finita traccia n. ");
      Serial.println(value);
      break;
    case DFPlayerError:
      Serial.print("DF ERRORE: ");
      switch (value) {
        case Busy:             Serial.println("SD non trovata / modulo occupato"); break;
        case Sleeping:         Serial.println("modulo in sleep"); break;
        case SerialWrongStack: Serial.println("risposta seriale errata"); break;
        case CheckSumNotMatch: Serial.println("checksum errato (cablaggio TX/RX?)"); break;
        case FileIndexOut:     Serial.println("indice file fuori range"); break;
        case FileMismatch:     Serial.println("FILE NON TROVATO (controlla nome cartella 01..99 e file 001.mp3)"); break;
        case Advertise:        Serial.println("in modalita' advertise"); break;
        default:               Serial.println(value); break;
      }
      break;
    default: break;
  }
}

// =================================================
// 🎲 PLAYLIST SHUFFLE
// =================================================
void generaPlaylistShuffle(uint8_t folder) {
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

// ▶️ Prossima traccia
uint8_t prossimaTraccia() {
  uint8_t total = tracksPerFolder[cartellaCorrente];
  if (playlistIndex >= total) generaPlaylistShuffle(cartellaCorrente);
  return playlist[playlistIndex++];
}

// ⏪ Traccia precedente
uint8_t tracciaPrecedente() {
  if (playlistIndex > 1) playlistIndex -= 2;
  else playlistIndex = tracksPerFolder[cartellaCorrente] - 1;
  return playlist[playlistIndex];
}

// 🔊 Fa partire una traccia (con debug + soft-start volume)
void suonaTraccia(uint8_t traccia) {
  Serial.print("▶️ playFolder(cartella ");
  Serial.print(cartellaCorrente);
  Serial.print(", traccia ");
  Serial.print(traccia);
  Serial.println(")");
  player.stop();
  delay(120);

  volumeAttuale = VOLUME_START;            // 🆕 riparte da volume basso
  player.volume(volumeAttuale);            // 🆕
  delay(50);                               // 🆕 lascia al DFPlayer il tempo di applicarlo
  ultimoGradino = millis();                // 🆕

  player.playFolder(cartellaCorrente, traccia);
  statoPlay = true;
}

// =================================================
// 🔘 GESTIONE PULSANTI
// =================================================
void gestisciPulsanti() {
  unsigned long now = millis();

  // Click singolo su PREV scaduto il tempo del doppio click → riavvia traccia
  if (attesaDoppioClick && (now - lastPrevClick > DOUBLE_CLICK_TIME)) {
    if (tagAttivo && prevClickCount == 1 && cartellaEsiste(cartellaCorrente)) {
      Serial.println("🔘 PREV x1 → riavvia traccia");
      uint8_t idx = (playlistIndex == 0) ? 0 : playlistIndex - 1;
      suonaTraccia(playlist[idx]);
    }
    attesaDoppioClick = false;
    prevClickCount = 0;
  }

  if (now - lastBtnTime < BTN_DEBOUNCE) return;

  // --- PLAY / PAUSA ---
  if (!digitalRead(BTN_PLAY)) {
    lastBtnTime = now;
    if (!tagAttivo || !cartellaEsiste(cartellaCorrente)) return;
    statoPlay = !statoPlay;
    Serial.println(statoPlay ? "🔘 PLAY" : "🔘 PAUSA");
    if (statoPlay) player.start();
    else player.pause();
  }

  // --- NEXT ---
  if (!digitalRead(BTN_NEXT)) {
    lastBtnTime = now;
    if (tagAttivo && cartellaEsiste(cartellaCorrente)) {
      Serial.println("🔘 NEXT");
      suonaTraccia(prossimaTraccia());
    }
  }

  // --- PREV (1 click = riavvia, 2 click = precedente) ---
  if (!digitalRead(BTN_PREV)) {
    lastBtnTime = now;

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
      if (now - lastPrevClick <= DOUBLE_CLICK_TIME && cartellaEsiste(cartellaCorrente)) {
        Serial.println("🔘 PREV x2 → traccia precedente");
        suonaTraccia(tracciaPrecedente());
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
  micMin = 4095;
  micMax = 0;
  for (int i = 0; i < 200; i++) {
    int v = analogRead(MIC_PIN);
    sum += v;
    if (v < micMin) micMin = v;
    if (v > micMax) micMax = v;
    delay(5);
  }
  micBase = sum / 200;

  // Controllo: un microfono collegato legge un valore "a meta' scala".
  // Vicino a 0 o a 4095 = probabilmente scollegato o in corto.
  micOk = (micBase > 50 && micBase < 4000);   // ✏️ soglie modificabili
}

// =================================================
// 🌈 LED
// =================================================
void aggiornaLED() {                 // audio reactive (musica in riproduzione)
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

void ledAttesa() {                   // bianco tenue = cartella NON in cartelleSD
  fill_solid(leds, NUM_LEDS, CRGB(15, 15, 15));
  FastLED.show();
}

// =================================================
// ================== SETUP ========================
// =================================================
void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 5000);   // aspetta il monitor seriale (max 5 s)
  delay(1000);
  Serial.println();
  Serial.println("=========== TonyBox PRO - avvio ===========");

  // 🆕 Diagnostica: perche' l'ESP32 si e' riavviato?
  //    1 = accensione normale | 9 = BROWNOUT (alimentazione debole) | 4 = crash software
  Serial.print("Motivo ultimo reset: ");
  Serial.println((int)esp_reset_reason());

  randomSeed(micros());

  pinMode(2, OUTPUT);
  pinMode(MIC_PIN, INPUT);
  analogSetPinAttenuation(MIC_PIN, ADC_11db);

  pinMode(BTN_PLAY, INPUT_PULLUP);
  pinMode(BTN_NEXT, INPUT_PULLUP);
  pinMode(BTN_PREV, INPUT_PULLUP);

  FastLED.addLeds<WS2812, LED_PIN, GRB>(leds, NUM_LEDS);
  FastLED.setMaxPowerInVoltsAndMilliamps(5, LED_MAX_MA);   // 🆕 limite corrente LED
  FastLED.setBrightness(BRIGHTNESS);
  FastLED.clear();
  FastLED.show();

  Wire.begin(SDA_PIN, SCL_PIN);

  // ---------- PN532 ----------
  Serial.println("Avvio PN532...");
  nfc.begin();
  uint32_t versiondata = nfc.getFirmwareVersion();
  if (!versiondata) {
    nfcOk = false;
    Serial.println("ERRORE: PN532 NON TROVATO (controlla SDA/SCL e modalita' I2C)");
  } else {
    nfcOk = true;
    Serial.print("PN532 TROVATO - firmware v");
    Serial.print((versiondata >> 16) & 0xFF);
    Serial.print('.');
    Serial.println((versiondata >> 8) & 0xFF);
    nfc.SAMConfig();
  }

  // ---------- DFPLAYER (10 tentativi) ----------
  mp3Serial.begin(9600, SERIAL_8N1, 20, 21);   // RX=20, TX=21

  Serial.println("Attendo DFPlayer...");
  delay(5000);

  for (int i = 0; i < 10; i++) {
    Serial.print("Tentativo DFPlayer ");
    Serial.println(i + 1);

    if (player.begin(mp3Serial)) {
      dfOk = true;
      break;
    }
    delay(1000);
  }

  if (!dfOk) {
    Serial.println("DFPLAYER NON TROVATO (controlla TX/RX, alimentazione, SD)");
  } else {
    Serial.println("DFPLAYER TROVATO");
    volumeAttuale = VOLUME_START;
    player.volume(volumeAttuale);               // ✏️🆕 parte basso, poi sale con rampaVolume()
  }

  Serial.print("Controllo cartelle SD: ");
  Serial.println(CONTROLLO_CARTELLE_SD ? "ATTIVO" : "DISATTIVATO (suonano tutte le cartelle)");
  if (CONTROLLO_CARTELLE_SD) {
    Serial.print("Cartelle abilitate: ");
    for (int i = 0; i < numCartelleSD; i++) {
      Serial.print(cartelleSD[i]);
      Serial.print(' ');
    }
    Serial.println();
  }

  calibraMicrofono();
  Serial.print("Microfono: base = ");
  Serial.print(micBase);
  Serial.print(", min = ");
  Serial.print(micMin);
  Serial.print(", max = ");
  Serial.println(micMax);

  // ---------- RIEPILOGO COMPONENTI ----------
  Serial.println();
  Serial.println("======= RIEPILOGO COMPONENTI =======");
  Serial.print("Lettore tag (PN532): ");
  Serial.println(nfcOk ? "✅ TROVATO" : "❌ NON TROVATO");
  Serial.print("DFPlayer Mini:       ");
  Serial.println(dfOk ? "✅ TROVATO" : "❌ NON TROVATO");
  Serial.print("Microfono:           ");
  Serial.println(micOk ? "✅ TROVATO" : "❌ NON TROVATO / valore anomalo");
  Serial.println("====================================");

  if (nfcOk && dfOk && micOk) {
    Serial.println("✅ TonyBox PRO pronto! Avvicina un tag.");
  } else {
    Serial.println("⚠️ Alcuni componenti mancano: controlla i collegamenti.");
  }
}

// =================================================
// =================== LOOP ========================
// =================================================
void loop() {
  unsigned long now = millis();

  gestisciPulsanti();
  rampaVolume();                         // 🆕 fa salire il volume a piccoli passi

  // LED: arcobaleno se la cartella esiste, bianco tenue altrimenti
  if (tagAttivo) {
    if (cartellaEsiste(cartellaCorrente)) aggiornaLED();
    else ledAttesa();
  }

  // Eventi del DFPlayer (errori, fine traccia, ecc.)
  if (player.available()) {
    uint8_t type = player.readType();
    int value = player.read();
    printDetail(type, value);

    if (type == DFPlayerPlayFinished && tagAttivo && cartellaEsiste(cartellaCorrente)) {
      suonaTraccia(prossimaTraccia());
    }
  }

  // ---------- LETTURA TAG ----------
  uint8_t uid[7];
  uint8_t uidLength;

  // Se il PN532 non e' stato trovato non lo interroghiamo (evita blocchi)
  bool success = nfcOk && nfc.readPassiveTargetID(
      PN532_MIFARE_ISO14443A, uid, &uidLength, 50);

  if (success) {
    ultimoSuccess = now;

    uint8_t folder = getFolderFromUID(uid, uidLength);

    if (folder > 0) {
      bool tagCambiato = !uidAttivoValido ||
                         (uid[0] != uidAttivoB0) ||
                         (uid[2] != uidAttivoB2);

      if (tagCambiato) {
        // ----- DEBUG: UID completo -----
        Serial.println("---------------------------");
        Serial.print("Tag letto, UID (");
        Serial.print(uidLength);
        Serial.print(" byte): ");
        for (uint8_t i = 0; i < uidLength; i++) {
          Serial.print("0x");
          if (uid[i] < 0x10) Serial.print('0');
          Serial.print(uid[i], HEX);
          Serial.print(' ');
        }
        Serial.println();
        Serial.print("→ cartella: ");
        Serial.println(folder);

        uidAttivoB0 = uid[0];
        uidAttivoB2 = uid[2];
        uidAttivoValido = true;
        cartellaCorrente = folder;
        tagAttivo = true;
        statoPlay = false;

        if (cartellaEsiste(folder)) {
          digitalWrite(2, HIGH);
          Serial.print("File previsti nel codice: ");
          Serial.println(tracksPerFolder[folder]);
          generaPlaylistShuffle(cartellaCorrente);
          suonaTraccia(prossimaTraccia());
        } else {
          digitalWrite(2, LOW);
          ledAttesa();
          Serial.print("⏸ Cartella ");
          Serial.print(folder);
          Serial.println(" NON presente in cartelleSD → aggiungila alla lista (o metti CONTROLLO_CARTELLE_SD false)");
        }
      }
    } else {
      // Tag letto ma non nella mappa: stampa l'UID per poterlo aggiungere
      static unsigned long ultimoSconosciuto = 0;
      if (now - ultimoSconosciuto > 1000) {   // evita di inondare il monitor
        ultimoSconosciuto = now;
        Serial.print("❓ Tag SCONOSCIUTO, UID: ");
        for (uint8_t i = 0; i < uidLength; i++) {
          Serial.print("0x");
          if (uid[i] < 0x10) Serial.print('0');
          Serial.print(uid[i], HEX);
          Serial.print(' ');
        }
        Serial.println();
      }
    }
  }

  // Tag rimosso → pausa
  if (tagAttivo && (now - ultimoSuccess > TIMEOUT_TAG)) {
    Serial.println("Tag rimosso → pausa");
    digitalWrite(2, LOW);
    player.pause();
    tagAttivo = false;
    statoPlay = false;
    uidAttivoValido = false;
    FastLED.clear();
    FastLED.show();
  }

  delay(20);
}
