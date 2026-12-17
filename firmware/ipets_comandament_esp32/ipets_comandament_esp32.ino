/*
  ipets_comandament_esp32.ino — Comandament de butxaca per al collar Petrainer/iPets PET619A
  ----------------------------------------------------------------------------------------
  ESP32 + CC1101 + pantalla OLED 0,96" (SSD1306, I2C) + polsadors. SENSE potenciòmetre.
  Protocol validat al pla F (ID 0x6A80, gos 1).

  BOTONS (polsadors entre el pin i GND, sense resistències):
    GPIO13  SO          -> sona mentre el mantens premut (0,5–5 s). Mantenir 4 s = VINCULAR
    GPIO14  VIBRACIÓ    -> vibra mentre el mantens premut, a la potència guardada (màx. 5 s)
    GPIO27  DESCÀRREGA  -> mentre el mantens premut, a la potència guardada, MÀXIM 1 s
    GPIO26  LLUM        -> opcional (1 s)

  MENÚ DE POTÈNCIA: prem SO + VIBRACIÓ alhora durant 0,5 s (no emet res).

    Dins del menú: VIBRACIÓ = +5 %   DESCÀRREGA = -5 %   (mantenir premut = avança ràpid)
    Es tanca sol als 2 s sense tocar res, o en prémer SO.
    La potència es guarda a la memòria de l'ESP32.

  PANTALLA: mentre emet, l'acció (SO, VIBRACIO, DESCARREGA, LLUM) es mostra en gran.

  OLED: GND, VDD->3V3, SCK->GPIO22, SDA->GPIO21
  LECTURES DE TENSIÓ (opcionals, cadascuna = 2 resistències + 1 cable):
    Bateria: 100k (sortida interruptor) + 100k (a GND), punt mig -> GPIO35 ; HAS_BATTERY_SENSE = true
    USB:     200k (+5V del TP4056)      + 100k (a GND), punt mig -> GPIO39 (VN) ; HAS_USB_SENSE = true
    3V3:     100k (pin 3V3)             + 100k (a GND), punt mig -> GPIO36 (VP) ; HAS_3V3_SENSE = true
  En engegar i en despertar, la pantalla mostra 2 s el % de bateria i les tensions.
  SENSE WI-FI NI BLUETOOTH. CPU a 80 MHz per estalviar bateria.
  REPÒS: als SLEEP_MS sense tocar res, apaga pantalla i ràdio (light sleep). Qualsevol botó el desperta.

  ⚠ DESCÀRREGA: NOMÉS PER A PROVES DE L'ELECTRÒNICA, SENSE CAP GOS (Llei 7/2023).

  CC1101: 1 GND  2 VCC->3V3  3 GDO0->GPIO4  4 CSN->GPIO5  5 SCK->GPIO18  6 MOSI->GPIO23  7 MISO->GPIO19
  Llibreries: SmartRC-CC1101-Driver-Lib (ELECHOUSE), Adafruit SSD1306, Adafruit GFX.
*/

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Preferences.h>
#include <ELECHOUSE_CC1101_SRC_DRV.h>
#include "esp_sleep.h"
#include "driver/gpio.h"

// ================= Configuració =================
const int     OLED_H            = 64;
const uint8_t OLED_ADDR         = 0x3C;
const bool    HAS_BATTERY_SENSE = false;   // divisor 100k/100k -> GPIO35
const bool    HAS_USB_SENSE     = false;   // divisor 200k/100k -> GPIO39 (VN)
const bool    HAS_3V3_SENSE     = false;   // divisor 100k/100k -> GPIO36 (VP)
// Correcció fina: si el tester marca 4,00 V i la pantalla 3,92 V, posa CAL_BAT = 4.00/3.92
const float   CAL_BAT = 1.00, CAL_USB = 1.00, CAL_3V3 = 1.00;
const uint32_t SPLASH_MS = 2000;           // temps que es mostra la pantalla de bateria
const bool    SHOCK_ENABLED     = true;

const uint16_t TX_ID    = 0x6A80;
const uint8_t  CHANNEL  = 0x8;            // gos 1
const float    FREQ_MHZ = 433.92;

const uint32_t MIN_MS       = 500;
const uint32_t MAX_MS       = 5000;
const uint32_t SHOCK_MAX_MS = 1000;
const uint32_t LIGHT_MS     = 1000;
const uint32_t PAIR_MS      = 4000;
const uint32_t SLEEP_MS     = 60000;

const uint32_t COMBO_WINDOW_MS = 150;     // temps per prémer el segon botó de la combinació
const uint32_t MENU_HOLD_MS    = 500;     // SO + VIBRACIÓ durant 0,5 s -> menú
const uint32_t MENU_TIMEOUT_MS = 2000;    // surt del menú després de 2 s sense tocar res
const uint32_t REPEAT_FIRST_MS = 300;     // mantenir premut: temps abans que comenci a avançar sol
const uint32_t REPEAT_MS       = 70;      // mantenir premut: velocitat d'avanç
const int      POWER_STEP      = 5;


// ================= Pins =================
const int PIN_SCK=18, PIN_MISO=19, PIN_MOSI=23, PIN_CSN=5, PIN_GDO0=4;
const int PIN_SDA=21, PIN_SCL=22;
const int BTN_BEEP=13, BTN_VIB=14, BTN_SHOCK=27, BTN_LIGHT=26;
const int PIN_BAT=35, PIN_USB=39, PIN_3V3=36;
const int BUTTONS[] = { BTN_BEEP, BTN_VIB, BTN_SHOCK, BTN_LIGHT };
const int NBUTTONS  = 4;

// ================= Estat =================
enum Cmd : uint8_t { CMD_SHOCK = 0x1, CMD_VIB = 0x2, CMD_BEEP = 0x4, CMD_LIGHT = 0x8 };
int      power    = 30;      // 1..100 %
int      batPct   = -1;
float    vBat = -1, vUsb = -1, v3v3 = -1;   // -1 = no es mesura
bool     displayOk = false;
uint32_t lastActivity = 0;
String   statusMsg = "Llest";
uint32_t statusUntil = 0;

Adafruit_SSD1306 display(128, OLED_H, &Wire, -1);
Preferences prefs;

inline bool pressed(int pin){ return digitalRead(pin) == LOW; }

// ================= Protocol =================
uint8_t rev8(uint8_t x){ uint8_t r=0; for(int i=0;i<8;i++){ r=(r<<1)|(x&1); x>>=1; } return r; }
inline void gap(int us)   { digitalWrite(PIN_GDO0, LOW);  delayMicroseconds(us); }
inline void pulse(int us) { digitalWrite(PIN_GDO0, HIGH); delayMicroseconds(us); }
inline void sendBit(int b){ gap(b ? 1600 : 800); pulse(200); }

void sendFrame(const uint8_t f[5]){
  gap(8000); pulse(800);
  sendBit(0);
  for (int by=0; by<5; by++) for (int b=7; b>=0; b--) sendBit((f[by]>>b) & 1);
  digitalWrite(PIN_GDO0, LOW);
}

const char* cmdName(Cmd c){
  switch (c){ case CMD_SHOCK: return "descarrega"; case CMD_VIB: return "vibracio";
              case CMD_BEEP: return "so"; default: return "llum"; }
}

void buildFrame(uint8_t f[5], Cmd c, uint8_t level){
  if (level > 100) level = 100;
  f[0] = (uint8_t)((CHANNEL << 4) | c);
  f[1] = TX_ID >> 8;
  f[2] = TX_ID & 0xFF;
  f[3] = (c == CMD_VIB || c == CMD_SHOCK) ? level : 0;
  f[4] = (uint8_t)~rev8(f[0]);
  Serial.printf("TX %s | %u %% | %02X %02X %02X %02X %02X\n",
                cmdName(c), f[3], f[0],f[1],f[2],f[3],f[4]);
}

void radioTx(){
  ELECHOUSE_cc1101.Init(); ELECHOUSE_cc1101.setGDO0(PIN_GDO0);
  ELECHOUSE_cc1101.setCCMode(0); ELECHOUSE_cc1101.setModulation(2);
  ELECHOUSE_cc1101.setMHZ(FREQ_MHZ); ELECHOUSE_cc1101.setPA(12);
  ELECHOUSE_cc1101.SetTx();
  pinMode(PIN_GDO0, OUTPUT); digitalWrite(PIN_GDO0, LOW);
}
void radioIdle(){ digitalWrite(PIN_GDO0, LOW); ELECHOUSE_cc1101.setSidle(); }

void transmit(Cmd c, uint8_t level, uint32_t ms){
  if (ms > MAX_MS) ms = MAX_MS;
  uint8_t f[5]; buildFrame(f, c, level);
  radioTx();
  uint32_t t0 = millis();
  while (millis() - t0 < ms) sendFrame(f);
  radioIdle();
}

uint32_t transmitHold(Cmd c, uint8_t level, int pin, uint32_t minMs, uint32_t maxMs){
  uint8_t f[5]; buildFrame(f, c, level);
  radioTx();
  uint32_t t0 = millis();
  while (millis() - t0 < maxMs && (millis() - t0 < minMs || pressed(pin))) sendFrame(f);
  radioIdle();
  uint32_t dt = millis() - t0;
  while (pressed(pin)) delay(10);
  return dt;
}

// ================= Bateria i tensions =================
float readVolts(int pin, float factor, float cal){
  long mv = 0;
  for (int i=0; i<16; i++) mv += analogReadMilliVolts(pin);
  return (mv / 16.0) * factor / 1000.0 * cal;
}

int batteryPercent(float v){
  if (v < 2.5) return -1;                  // sense bateria (o divisor no connectat)
  const float V[] = {3.30,3.45,3.68,3.74,3.77,3.79,3.82,3.87,3.92,3.98,4.06,4.20};
  const int   P[] = {   0,   5,  10,  20,  30,  40,  50,  60,  70,  80,  90, 100};
  if (v <= V[0])  return 0;
  if (v >= V[11]) return 100;
  for (int i=1; i<12; i++) if (v < V[i]) return P[i-1] + (int)((v - V[i-1]) / (V[i] - V[i-1]) * (P[i] - P[i-1]));
  return 100;
}

bool usbConnected(){ return vUsb > 4.0; }

void updatePower(){
  vBat = HAS_BATTERY_SENSE ? readVolts(PIN_BAT, 2.0, CAL_BAT) : -1;
  vUsb = HAS_USB_SENSE     ? readVolts(PIN_USB, 3.0, CAL_USB) : -1;
  v3v3 = HAS_3V3_SENSE     ? readVolts(PIN_3V3, 2.0, CAL_3V3) : -1;
  batPct = HAS_BATTERY_SENSE ? batteryPercent(vBat) : -1;
  Serial.printf("Bateria %.2f V (%d %%) | USB %.2f V | 3V3 %.2f V\n", vBat, batPct, vUsb, v3v3);
}

// ================= Pantalla =================
void setStatus(const String& s, uint32_t ms = 0){ statusMsg = s; statusUntil = ms ? millis() + ms : 0; }

void drawBattery(int x, int y){
  if (usbConnected()){ display.setTextSize(1); display.setCursor(x-24, y+1); display.print("CHG"); }
  if (batPct < 0){ display.setTextSize(1); display.setCursor(x+4, y+1); display.print("USB"); return; }
  display.drawRect(x, y, 22, 10, SSD1306_WHITE);
  display.fillRect(x+22, y+3, 2, 4, SSD1306_WHITE);
  display.fillRect(x+2, y+2, (18 * batPct) / 100, 6, SSD1306_WHITE);
}

void drawScreen(){
  if (!displayOk) return;
  if (statusUntil && millis() > statusUntil){ statusMsg = "Llest"; statusUntil = 0; }
  String shown = statusMsg;
  if (statusMsg == "Llest" && batPct >= 0 && batPct <= 10) shown = "CARREGA LA BATERIA";

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1); display.setCursor(0, 1); display.print("iPets");
  drawBattery(102, 0);
  display.drawFastHLine(0, 12, 128, SSD1306_WHITE);
  display.setTextSize(1); display.setCursor(0, 22); display.print("Potencia");
  display.setTextSize(2); display.setCursor(68, 18); display.printf("%3d%%", power);
  display.drawRect(0, 38, 128, 8, SSD1306_WHITE);
  display.fillRect(1, 39, (126 * power) / 100, 6, SSD1306_WHITE);
  display.setTextSize(1); display.setCursor(0, 54); display.print(shown);
  display.display();
}

void drawMenu(uint32_t remainingMs){
  if (!displayOk) return;
  display.clearDisplay();
  display.fillRect(0, 0, 128, 12, SSD1306_WHITE);           // capçalera en negatiu
  display.setTextColor(SSD1306_BLACK); display.setTextSize(1);
  display.setCursor(4, 2); display.print("AJUST POTENCIA");
  display.setCursor(110, 2); display.print((remainingMs + 999) / 1000);
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(3); display.setCursor(28, 16); display.printf("%3d%%", power);
  display.drawRect(0, 42, 128, 8, SSD1306_WHITE);
  display.fillRect(1, 43, (126 * power) / 100, 6, SSD1306_WHITE);
  display.setTextSize(1); display.setCursor(0, 55); display.print("VIB +   DESC -");
  display.display();
}

// Pantalla gran mentre s'emet una acció.
//   title: text principal, centrat i tan gran com hi càpiga
//   pct:   potència a mostrar en gran (-1 = no en mostra)
//   hint:  text petit a baix (pot ser buit)
//   invert: fons blanc (per a la descàrrega)
void drawAction(const char* title, int pct, const char* hint, bool invert){
  if (!displayOk) return;
  uint16_t fg = invert ? SSD1306_BLACK : SSD1306_WHITE;
  display.clearDisplay();
  if (invert) display.fillRect(0, 0, 128, OLED_H, SSD1306_WHITE);
  display.setTextColor(fg);

  int len = strlen(title);
  int size = 4;
  while (size > 1 && len * 6 * size > 128) size--;           // la mida més gran que hi càpiga
  int x = (128 - len * 6 * size) / 2;

  if (pct < 0){
    int y = (hint[0] ? 40 : 64) / 2 - 4 * size;               // centrat verticalment
    if (y < 0) y = 0;
    display.setTextSize(size); display.setCursor(x, y); display.print(title);
  } else {
    display.setTextSize(size); display.setCursor(x, 2); display.print(title);
    char buf[8]; snprintf(buf, sizeof(buf), "%d%%", pct);
    int ps = 3, pw = strlen(buf) * 6 * ps;
    display.setTextSize(ps); display.setCursor((128 - pw) / 2, 4 + 8 * size + 6); display.print(buf);
  }
  if (hint[0]){
    display.setTextSize(1);
    display.setCursor((128 - (int)strlen(hint) * 6) / 2, 56); display.print(hint);
  }
  display.display();
  display.setTextColor(SSD1306_WHITE);
}

// Pantalla de bateria i tensions (en engegar i en despertar)
void showPowerSplash(){
  if (!displayOk) return;
  if (!HAS_BATTERY_SENSE && !HAS_USB_SENSE && !HAS_3V3_SENSE) return;
  updatePower();
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1); display.setCursor(0, 0); display.print("BATERIA");

  if (batPct >= 0){
    display.setTextSize(3); display.setCursor(0, 12); display.printf("%d%%", batPct);
    display.setTextSize(1); display.setCursor(84, 22); display.printf("%.2f V", vBat);
    if (batPct <= 10){ display.setCursor(84, 32); display.print("CARREGA!"); }
  } else if (HAS_BATTERY_SENSE){
    display.setTextSize(2); display.setCursor(0, 14); display.print("---");
  }
  if (HAS_3V3_SENSE){
    display.setTextSize(1); display.setCursor(0, 42);
    display.printf("ESP 3V3: %.2f V%s", v3v3, v3v3 < 3.0 ? " BAIX" : "");
  }
  if (HAS_USB_SENSE){
    display.setTextSize(1); display.setCursor(0, 54);
    if (usbConnected()) display.printf("USB: %.2f V carrega", vUsb);
    else                display.print("USB: no connectat");
  }
  display.display();
  delay(SPLASH_MS);
}

// ================= Menú de potència =================
void changePower(int dir){
  if (dir > 0) power = (power < POWER_STEP) ? POWER_STEP : min(100, power + POWER_STEP);
  else         power = (power <= POWER_STEP) ? 1 : power - POWER_STEP;
}

// S'obre amb SO + VIBRACIÓ. Es tanca sol als 2 s sense tocar res, o en prémer SO.
// Dins del menú cap botó emet.
void powerMenu(){
  Serial.println("Menu de potencia");
  drawMenu(MENU_TIMEOUT_MS);
  while (pressed(BTN_BEEP) || pressed(BTN_VIB)) delay(10);   // espera que deixis anar la combinació
  delay(30);
  int start = power;
  uint32_t last = millis();

  while (millis() - last < MENU_TIMEOUT_MS){
    drawMenu(MENU_TIMEOUT_MS - (millis() - last));

    if (pressed(BTN_BEEP)){                         // SO = sortir abans d'hora
      while (pressed(BTN_BEEP)) delay(10);
      break;
    }
    int pin = pressed(BTN_VIB) ? BTN_VIB : (pressed(BTN_SHOCK) ? BTN_SHOCK : -1);
    if (pin >= 0){
      int dir = (pin == BTN_VIB) ? +1 : -1;
      changePower(dir); drawMenu(MENU_TIMEOUT_MS);
      uint32_t t = millis(); bool first = true;
      while (pressed(pin)){                         // mantenir premut = repetició ràpida
        if (millis() - t > (first ? REPEAT_FIRST_MS : REPEAT_MS)){
          changePower(dir); drawMenu(MENU_TIMEOUT_MS); t = millis(); first = false;
        }
        delay(5);
      }
      delay(20);
      last = millis();
    }
    delay(10);
  }

  if (power != start) prefs.putUChar("power", (uint8_t)power);
  Serial.printf("Potencia: %d %%\n", power);
  setStatus("Potencia desada", 1200);
  lastActivity = millis();
}

// Es crida quan s'acaba de prémer SO o VIBRACIÓ.
// Retorna true si era la combinació (ja gestionada), false si és una pulsació normal.
bool comboCheck(){
  uint32_t t0 = millis();
  while (millis() - t0 < COMBO_WINDOW_MS){
    if (pressed(BTN_BEEP) && pressed(BTN_VIB)) break;
    if (!pressed(BTN_BEEP) && !pressed(BTN_VIB)) return false;
    delay(5);
  }
  if (!(pressed(BTN_BEEP) && pressed(BTN_VIB))) return false;

  t0 = millis();
  while (pressed(BTN_BEEP) && pressed(BTN_VIB)){
    if (millis() - t0 >= MENU_HOLD_MS){ powerMenu(); return true; }
    delay(10);
  }
  // els ha deixat anar abans de temps: no fa res
  while (pressed(BTN_BEEP) || pressed(BTN_VIB)) delay(10);
  setStatus("Llest");
  return true;
}

// ================= Repòs =================
bool anyPressed(){ for (int i=0;i<NBUTTONS;i++) if (pressed(BUTTONS[i])) return true; return false; }
void waitRelease(){ while (anyPressed()) delay(10); delay(30); }

void goToSleep(){
  Serial.println("Repos. Prem qualsevol boto per despertar.");
  if (displayOk) display.ssd1306_command(SSD1306_DISPLAYOFF);
  digitalWrite(PIN_GDO0, LOW);
  ELECHOUSE_cc1101.goSleep();
  for (int i=0;i<NBUTTONS;i++) gpio_wakeup_enable((gpio_num_t)BUTTONS[i], GPIO_INTR_LOW_LEVEL);
  esp_sleep_enable_gpio_wakeup();
  Serial.flush();
  esp_light_sleep_start();
  for (int i=0;i<NBUTTONS;i++) gpio_wakeup_disable((gpio_num_t)BUTTONS[i]);
  if (displayOk) display.ssd1306_command(SSD1306_DISPLAYON);
  Serial.println("Despert.");
  showPowerSplash();
  updatePower();
  setStatus("Llest"); drawScreen();
  waitRelease();
  lastActivity = millis();
}

// ================= Botons =================
bool lastBeep=HIGH, lastVib=HIGH, lastShock=HIGH, lastLight=HIGH;

void handleButtons(){
  bool b = digitalRead(BTN_BEEP), v = digitalRead(BTN_VIB), z = digitalRead(BTN_SHOCK);
  bool l = digitalRead(BTN_LIGHT);
  bool beepEdge  = (lastBeep  == HIGH && b == LOW);
  bool vibEdge   = (lastVib   == HIGH && v == LOW);
  bool shockEdge = (lastShock == HIGH && z == LOW);
  bool lightEdge = (lastLight == HIGH && l == LOW);

  if (beepEdge || vibEdge || shockEdge || lightEdge) lastActivity = millis();

  if ((beepEdge || vibEdge) && comboCheck()){
    lastBeep = lastVib = lastShock = lastLight = HIGH;
    return;
  }

  if (beepEdge){
    drawAction("SO", -1, "4 s = vincular", false);
    uint32_t dt = transmitHold(CMD_BEEP, 0, BTN_BEEP, MIN_MS, MAX_MS);
    if (dt >= PAIR_MS) setStatus("Vinculacio enviada", 3000); else setStatus("Llest");
  }
  else if (vibEdge){
    drawAction("VIBRACIO", power, "", false);
    transmitHold(CMD_VIB, power, BTN_VIB, MIN_MS, MAX_MS);
    setStatus("Llest");
  }
  else if (shockEdge && SHOCK_ENABLED){
    drawAction("DESCARREGA", power, "", true);
    transmitHold(CMD_SHOCK, power, BTN_SHOCK, 0, SHOCK_MAX_MS);
    setStatus("Descarrega enviada", 1500);
  }
  else if (lightEdge){
    drawAction("LLUM", -1, "", false);
    transmit(CMD_LIGHT, 0, LIGHT_MS);
    while (pressed(BTN_LIGHT)) delay(10);
    setStatus("Llest");
  }

  lastBeep = digitalRead(BTN_BEEP); lastVib = digitalRead(BTN_VIB);
  lastShock = digitalRead(BTN_SHOCK); lastLight = digitalRead(BTN_LIGHT);
}

// ================= Setup / loop =================
void setup(){
  setCpuFrequencyMhz(80);                 // menys consum; prou ràpid per emetre
  Serial.begin(115200); delay(300);
  Serial.println("\n=== Comandament iPets ESP32 (ESP32 + CC1101 + OLED) ===");

  for (int i=0;i<NBUTTONS;i++) pinMode(BUTTONS[i], INPUT_PULLUP);
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_BAT, ADC_11db);
  analogSetPinAttenuation(PIN_USB, ADC_11db);
  analogSetPinAttenuation(PIN_3V3, ADC_11db);

  prefs.begin("ipets", false);
  power = constrain((int)prefs.getUChar("power", 30), 1, 100);

  Wire.begin(PIN_SDA, PIN_SCL);
  displayOk = display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR);
  Serial.println(displayOk ? "Pantalla OK" : "ERROR: pantalla no trobada (revisa cables o OLED_ADDR)");

  ELECHOUSE_cc1101.setSpiPin(PIN_SCK, PIN_MISO, PIN_MOSI, PIN_CSN);
  ELECHOUSE_cc1101.setGDO0(PIN_GDO0); ELECHOUSE_cc1101.Init();
  uint8_t ver = ELECHOUSE_cc1101.SpiReadStatus(0x31);
  bool ccOk = (ver==0x14 || ver==0x04);
  Serial.printf("CC1101 VERSION 0x%02X -> %s\n", ver, ccOk ? "OK" : "ERROR: revisa els cables!");
  radioIdle();

  if (displayOk){
    display.clearDisplay(); display.setTextColor(SSD1306_WHITE);
    display.setTextSize(2); display.setCursor(0, 0); display.print("iPets");
    display.setTextSize(1);
    display.setCursor(0, 24); display.print(ccOk ? "Radio OK" : "RADIO ERROR!");
    display.setCursor(0, 40); display.print("Nomes proves,");
    display.setCursor(0, 50); display.print("mai amb el gos");
    display.display(); delay(2000);
  }
  showPowerSplash();

  updatePower();
  drawScreen();
  lastActivity = millis();
}

void loop(){
  handleButtons();

  static uint32_t tBat = 0, tDraw = 0;
  if (millis() - tBat > 10000){ tBat = millis(); updatePower(); }
  if (millis() - tDraw > 150){ tDraw = millis(); drawScreen(); }

  if (millis() - lastActivity > SLEEP_MS) goToSleep();
  delay(5);
}
