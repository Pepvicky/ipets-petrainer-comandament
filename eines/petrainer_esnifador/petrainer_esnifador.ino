/*
  petrainer_esnifador.ino  —  Esnifador de ràdio en MODE ASÍNCRON (abans "pla B v2")
  -------------------------------------------------------------------------------
  ESP32 Dev Module + CC1101. NOMÉS RECEPCIÓ: aquest programa no emet res.
  Serveix per capturar i analitzar el senyal de qualsevol comandament (OOK o 2-FSK).

  Què fa:
    - Posa el CC1101 en mode asíncron: el bit demodulat surt directament pel GDO0.
    - Vigila el RSSI. Quan supera el llindar (algú prem un botó de l'emissor),
      enregistra durant 400 ms la durada de cada pols (en µs) amb una interrupció.
    - Mostra pel monitor sèrie: resum, trames detectades, histograma de durades
      i la llista de polsos (+ = nivell alt, - = nivell baix).

  Per escoltar el collar PET619A / un comandament a 433,92 MHz: canvia freqMHz a 433.92
  i fes servir OOK. (Es va escriure per a l'emissor de 915 MHz; a Europa a 915 MHz només es pot escoltar.)

  Llibreria: SmartRC-CC1101-Driver-Lib (ELECHOUSE_CC1101_SRC_DRV.h)
  Monitor sèrie: 115200 baud.  Escriu "h" per veure les ordres.

  Connexions:
    CC1101 1 GND  -> GND        CC1101 5 SCK  -> GPIO18
    CC1101 2 VCC  -> 3V3        CC1101 6 MOSI -> GPIO23
    CC1101 3 GDO0 -> GPIO4      CC1101 7 MISO -> GPIO19
    CC1101 4 CSN  -> GPIO5      CC1101 8 GDO2 -> lliure
*/

#include <ELECHOUSE_CC1101_SRC_DRV.h>
#include "driver/gpio.h"

// ---------- Pins ----------
const int PIN_SCK  = 18;
const int PIN_MISO = 19;
const int PIN_MOSI = 23;
const int PIN_CSN  = 5;
const int PIN_GDO0 = 4;

// ---------- Configuració de ràdio (es canvia amb ordres) ----------
float freqMHz = 915.10;          // freqüència central d'escolta (433.92 per al PET619A)
bool  modFSK  = false;           // false = OOK (ASK), true = 2-FSK

const float DEVS[] = {20.6, 47.6, 95.2, 190.4};   // desviació FSK (kHz)
const int   N_DEVS = 4;
int devIdx = 1;

const float BWS[] = {203.0, 325.0, 541.0};        // ample de banda de recepció (kHz)
const int   N_BWS = 3;
int bwIdx = 1;

const int THRS[] = {-85, -80, -75, -70};          // llindar de disparament (dBm)
const int N_THRS = 4;
int thrIdx = 1;

// ---------- Paràmetres de captura ----------
const uint32_t CAPTURE_MS   = 400;
const uint32_t COOLDOWN_MS  = 1500;
const uint16_t MAX_EDGES    = 2000;
const int32_t  MIN_PULSE_US = 30;     // polsos més curts = espurnes (es fusionen)
const int32_t  GAP_US       = 3000;   // silenci més llarg = separació entre trames
const int      BIN_US       = 25;
const int      HIST_MAX_US  = 4000;

// ---------- Buffers ----------
volatile int32_t  rawPulses[MAX_EDGES];
volatile uint16_t rawN = 0;
volatile uint32_t lastEdgeUs = 0;
volatile bool     overflow = false;

int32_t  cap[MAX_EDGES];
uint16_t capN = 0;
int      capPeak = -120;
uint32_t capCount = 0;
bool     capOverflow = false;

// ---------- Interrupció: una entrada per cada canvi del GDO0 ----------
void IRAM_ATTR onEdge() {
  uint32_t now = micros();
  int32_t d = (int32_t)(now - lastEdgeUs);
  lastEdgeUs = now;
  if (rawN >= MAX_EDGES) { overflow = true; return; }
  int levelNow = gpio_get_level((gpio_num_t)PIN_GDO0);
  rawPulses[rawN++] = levelNow ? -d : d;
}

// ---------- RSSI llegit directament del registre ----------
int readRssi() {
  uint8_t raw = ELECHOUSE_cc1101.SpiReadStatus(0x34);   // CC1101_RSSI
  return (raw >= 128) ? ((int)raw - 256) / 2 - 74 : raw / 2 - 74;
}

void applyConfig() {
  ELECHOUSE_cc1101.Init();
  ELECHOUSE_cc1101.setCCMode(0);                  // 0 = mode asíncron: dades pel GDO0
  ELECHOUSE_cc1101.setModulation(modFSK ? 0 : 2); // 0 = 2-FSK, 2 = ASK/OOK
  ELECHOUSE_cc1101.setMHZ(freqMHz);
  ELECHOUSE_cc1101.setDeviation(DEVS[devIdx]);
  ELECHOUSE_cc1101.setRxBW(BWS[bwIdx]);
  ELECHOUSE_cc1101.SetRx();
}

void printState() {
  Serial.println();
  Serial.println(F("=========== CONFIGURACIÓ ACTUAL ==========="));
  Serial.printf("  Modulació : %s\n", modFSK ? "2-FSK" : "OOK (ASK)");
  Serial.printf("  Freqüència: %.2f MHz\n", freqMHz);
  if (modFSK) Serial.printf("  Desviació : %.1f kHz\n", DEVS[devIdx]);
  Serial.printf("  Ample RX  : %.0f kHz\n", BWS[bwIdx]);
  Serial.printf("  Llindar   : %d dBm\n", THRS[thrIdx]);
  Serial.printf("  RSSI ara  : %d dBm (fons)\n", readRssi());
  Serial.println(F("  Esperant senyal... prem un botó de l'emissor."));
  Serial.println(F("==========================================="));
}

void printHelp() {
  Serial.println();
  Serial.println(F("--------------- ORDRES ---------------"));
  Serial.println(F("  o  -> modulació OOK"));
  Serial.println(F("  f  -> modulació 2-FSK"));
  Serial.println(F("  d  -> següent desviació FSK (20 / 47 / 95 / 190 kHz)"));
  Serial.println(F("  w  -> següent ample de recepció (203 / 325 / 541 kHz)"));
  Serial.println(F("  +  -> freqüència +50 kHz"));
  Serial.println(F("  -  -> freqüència -50 kHz"));
  Serial.println(F("  t  -> següent llindar (-85 / -80 / -75 / -70 dBm)"));
  Serial.println(F("  x  -> escombrat freqüència actual ±0,3 MHz (mantén premut un botó)"));
  Serial.println(F("  r  -> RSSI en directe durant 5 s"));
  Serial.println(F("  p  -> torna a imprimir l'última captura"));
  Serial.println(F("  s  -> mostra la configuració"));
  Serial.println(F("  h  -> aquesta ajuda"));
  Serial.println(F("--------------------------------------"));
}

void sweep() {
  float f0 = freqMHz - 0.30, f1 = freqMHz + 0.30;
  Serial.printf("\nESCOMBRAT %.2f-%.2f MHz: prem i deixa anar un botó de l'emissor sense parar...\n", f0, f1);
  for (float f = f0; f <= f1 + 0.001; f += 0.05) {
    ELECHOUSE_cc1101.setSidle();
    ELECHOUSE_cc1101.setMHZ(f);
    ELECHOUSE_cc1101.SetRx();
    int mx = -120;
    uint32_t t = millis();
    while (millis() - t < 500) { int r = readRssi(); if (r > mx) mx = r; delay(2); }
    Serial.printf("  %.2f MHz  %4d dBm  ", f, mx);
    int bars = constrain((mx + 100) / 2, 0, 40);
    for (int i = 0; i < bars; i++) Serial.print('#');
    Serial.println();
  }
  applyConfig();
  Serial.println(F("Fi de l'escombrat. Si el pic no és a la freqüència actual, ajusta-la amb + / -."));
  printState();
}

void liveRssi() {
  Serial.println(F("\nRSSI en directe (5 s):"));
  uint32_t t = millis();
  while (millis() - t < 5000) {
    int r = readRssi();
    Serial.printf("  %4d dBm  ", r);
    int bars = constrain((r + 100) / 2, 0, 40);
    for (int i = 0; i < bars; i++) Serial.print('#');
    Serial.println();
    delay(100);
  }
}

// Neteja: descarta el primer pols i fusiona espurnes
void cleanCapture(uint16_t n) {
  capN = 0;
  for (uint16_t i = 1; i < n; i++) {
    int32_t p = rawPulses[i];
    if (abs(p) < MIN_PULSE_US && capN > 0 && i + 1 < n) {
      int32_t add = abs(p) + abs((int32_t)rawPulses[i + 1]);
      cap[capN - 1] += (cap[capN - 1] > 0) ? add : -add;
      i++;
      continue;
    }
    cap[capN++] = p;
  }
}

void printCapture() {
  Serial.println();
  Serial.println(F("############################################################"));
  Serial.printf("CAPTURA #%lu | %s", (unsigned long)capCount, modFSK ? "2-FSK" : "OOK");
  if (modFSK) Serial.printf(" dev %.1f kHz", DEVS[devIdx]);
  Serial.printf(" | %.2f MHz | BW %.0f kHz | RSSI pic %d dBm | %u polsos%s\n",
                freqMHz, BWS[bwIdx], capPeak, capN, capOverflow ? " (BUFFER PLE)" : "");

  Serial.println(F("-- TRAMES (separades per silencis > 3 ms) --"));
  int frameNo = 0; uint16_t start = 0; uint16_t counts[40]; int nFrames = 0;
  for (uint16_t i = 0; i <= capN; i++) {
    bool end = (i == capN) || (abs(cap[i]) > GAP_US);
    if (end) {
      uint16_t len = i - start;
      if (len >= 8) {
        uint32_t tot = 0;
        for (uint16_t k = start; k < i; k++) tot += abs(cap[k]);
        Serial.printf("  Trama %d: %u polsos, %lu us\n", ++frameNo, len, (unsigned long)tot);
        if (nFrames < 40) counts[nFrames++] = len;
      }
      start = i + 1;
    }
  }
  if (frameNo == 0) Serial.println(F("  Cap trama clara (probablement soroll o paràmetres incorrectes)."));
  int bestRep = 0; uint16_t bestLen = 0;
  for (int a = 0; a < nFrames; a++) {
    int rep = 0;
    for (int b = 0; b < nFrames; b++) if (abs((int)counts[a] - (int)counts[b]) <= 1) rep++;
    if (rep > bestRep) { bestRep = rep; bestLen = counts[a]; }
  }
  if (bestRep >= 2)
    Serial.printf("  >>> %d trames amb ~%u polsos: REPETICIÓ DETECTADA (bona senyal!)\n", bestRep, bestLen);

  Serial.println(F("-- DURADES MÉS FREQÜENTS (us : vegades) --"));
  static uint16_t hist[HIST_MAX_US / BIN_US];
  memset(hist, 0, sizeof(hist));
  for (uint16_t i = 0; i < capN; i++) {
    int32_t a = abs(cap[i]);
    if (a < HIST_MAX_US) hist[a / BIN_US]++;
  }
  for (int k = 0; k < 6; k++) {
    int best = -1; uint16_t bv = 0;
    for (int b = 0; b < HIST_MAX_US / BIN_US; b++) if (hist[b] > bv) { bv = hist[b]; best = b; }
    if (best < 0 || bv < 3) break;
    Serial.printf("  ~%4d us : %u\n", best * BIN_US + BIN_US / 2, bv);
    hist[best] = 0;
  }

  Serial.println(F("-- POLSOS (+ alt / - baix, en us) --"));
  for (uint16_t i = 0; i < capN; i++) {
    Serial.printf("%+6ld ", (long)cap[i]);
    if (abs(cap[i]) > GAP_US) Serial.println(F("  <-- silenci"));
    else if ((i + 1) % 12 == 0) Serial.println();
  }
  Serial.println();
  Serial.println(F("############################################################"));
}

void doCapture(int rssiStart) {
  rawN = 0; overflow = false; lastEdgeUs = micros();
  attachInterrupt(digitalPinToInterrupt(PIN_GDO0), onEdge, CHANGE);
  int peak = rssiStart;
  uint32_t t0 = millis();
  while (millis() - t0 < CAPTURE_MS) {
    int r = readRssi();
    if (r > peak) peak = r;
    delayMicroseconds(500);
  }
  detachInterrupt(digitalPinToInterrupt(PIN_GDO0));

  capCount++;
  capPeak = peak;
  capOverflow = overflow;
  cleanCapture(rawN);
  printCapture();
  Serial.println(F("Deixa anar el botó. Llest per a la següent captura en 1,5 s..."));
  delay(COOLDOWN_MS);
}

void handleSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    switch (c) {
      case 'o': modFSK = false; applyConfig(); printState(); break;
      case 'f': modFSK = true;  applyConfig(); printState(); break;
      case 'd': devIdx = (devIdx + 1) % N_DEVS; applyConfig(); printState(); break;
      case 'w': bwIdx  = (bwIdx + 1) % N_BWS;   applyConfig(); printState(); break;
      case '+': freqMHz += 0.05; applyConfig(); printState(); break;
      case '-': freqMHz -= 0.05; applyConfig(); printState(); break;
      case 't': thrIdx = (thrIdx + 1) % N_THRS; printState(); break;
      case 'x': sweep(); break;
      case 'r': liveRssi(); break;
      case 'p': if (capN) printCapture(); else Serial.println(F("Encara no hi ha cap captura.")); break;
      case 's': printState(); break;
      case 'h': printHelp(); break;
      default: break;
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println(F("\n\n=== ESNIFADOR CC1101 (ASÍNCRON) — només escolta ==="));

  pinMode(PIN_GDO0, INPUT);
  ELECHOUSE_cc1101.setSpiPin(PIN_SCK, PIN_MISO, PIN_MOSI, PIN_CSN);
  ELECHOUSE_cc1101.setGDO0(PIN_GDO0);
  applyConfig();

  uint8_t part = ELECHOUSE_cc1101.SpiReadStatus(0x30);
  uint8_t ver  = ELECHOUSE_cc1101.SpiReadStatus(0x31);
  Serial.printf("CC1101: PARTNUM 0x%02X, VERSION 0x%02X -> %s\n", part, ver,
                (ver == 0x14 || ver == 0x04) ? "CONNEXIÓ OK" : "ERROR: revisa els cables!");

  printHelp();
  printState();
}

void loop() {
  handleSerial();
  int r = readRssi();
  if (r > THRS[thrIdx]) doCapture(r);
  delay(1);
}
