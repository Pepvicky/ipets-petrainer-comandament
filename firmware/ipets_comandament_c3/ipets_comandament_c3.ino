/*
  ipets_comandament_c3.ino — Comandament de butxaca iPets PET619A sobre ESP32-C3 SuperMini
  -------------------------------------------------------------------------------------------
  ESP32-C3 SuperMini + CC1101 + OLED 0,96" (SSD1306, I2C) + 5 polsadors + bateria 18650.
  Protocol validat al pla F (ID 0x6A80, gos 1). Sense Wi-Fi ni Bluetooth.

  BOTONS (polsadors entre el pin i GND, sense resistències):
    GPIO1   SO          -> sona mentre el mantens premut (0,5–5 s). Mantenir 4 s = VINCULAR
    GPIO2   VIBRACIÓ    -> vibra mentre el mantens premut, a la potència guardada (màx. 5 s)
    GPIO3   DESCÀRREGA  -> mentre el mantens premut, a la potència guardada, MÀXIM 1 s
    GPIO10  PUJAR       -> +5 % (mantenir premut = avança ràpid). No emet res.
    GPIO20  BAIXAR      -> -5 % (mantenir premut = avança ràpid). No emet res.
  La potència es guarda a la memòria 2 s després de l'últim canvi.

  CC1101: GND, VCC->3V3, SCK->GPIO4, MISO->GPIO5, MOSI->GPIO6, CSN->GPIO7, GDO0->GPIO21
  OLED:   GND, VDD->3V3, SDA->GPIO8, SCK->GPIO9
  BATERIA: 100k (pin 5V de la placa) + 100k (a GND), punt mig -> GPIO0 ; HAS_BATTERY_SENSE = true

  ALIMENTACIÓ: bateria -> TP4056 (B+/B-) -> OUT+ -> interruptor -> pin 5V de la SuperMini.
               OUT- -> GND. El regulador de la placa (marcat 73L33) en fa els 3,3 V.
  ⚠ Interruptor APAGAT sempre que connectis l'USB de la SuperMini.
  ⚠ No mantinguis cap botó premut en engegar (GPIO2 i GPIO9 decideixen com arrenca el xip).

  ⚠ DESCÀRREGA: NOMÉS PER A PROVES DE L'ELECTRÒNICA, SENSE CAP GOS (Llei 7/2023).

  Arduino IDE: placa "ESP32C3 Dev Module", "USB CDC On Boot: Enabled".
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
const bool    HAS_BATTERY_SENSE = true;    // divisor 100k/100k a GPIO0 (posa false si el treus)
const float   CAL_BAT           = 1.00;    // correcció fina: tester / pantalla
const uint32_t SPLASH_MS        = 4000;    // pantalla de bateria en engegar/despertar (qualsevol botó la salta)
const bool    SHOCK_ENABLED     = true;

const uint16_t TX_ID    = 0x6A80;
const uint8_t  CHANNEL  = 0x8;             // gos 1
const float    FREQ_MHZ = 433.92;

const uint32_t MIN_MS       = 500;
const uint32_t MAX_MS       = 5000;
const uint32_t SHOCK_MAX_MS = 1000;
const uint32_t PAIR_MS      = 4000;
const uint32_t SLEEP_MS     = 60000;

const int      POWER_STEP      = 5;
const uint32_t REPEAT_FIRST_MS = 300;
const uint32_t REPEAT_MS       = 70;
const uint32_t ADJUST_SHOW_MS  = 2000;     // temps que es veu la pantalla d'ajust i després es desa

// ================= Pins (ESP32-C3 SuperMini) =================
const int PIN_SCK=4, PIN_MISO=5, PIN_MOSI=6, PIN_CSN=7, PIN_GDO0=21;
const int PIN_SDA=8, PIN_SCL=9;
const int BTN_BEEP=1, BTN_VIB=2, BTN_SHOCK=3, BTN_UP=10, BTN_DOWN=20;
const int PIN_BAT=0;
const int BUTTONS[] = { BTN_BEEP, BTN_VIB, BTN_SHOCK, BTN_UP, BTN_DOWN };
const int NBUTTONS  = 5;

// ================= Estat =================
enum Cmd : uint8_t { CMD_SHOCK = 0x1, CMD_VIB = 0x2, CMD_BEEP = 0x4, CMD_LIGHT = 0x8 };
int      power    = 30;
int      batPct   = -1;
float    vBat     = -1;
bool     displayOk = false;
uint32_t lastActivity = 0;
String   statusMsg = "Llest";
uint32_t statusUntil = 0;
bool     powerDirty = false;      // hi ha un canvi de potència pendent de desar
uint32_t lastAdjust = 0;

Adafruit_SSD1306 display(128, OLED_H, &Wire, -1);
Preferences prefs;

inline bool pressed(int pin){ return digitalRead(pin) == LOW; }
bool anyPressed();
void waitRelease();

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

// ================= Bateria =================
int batteryPercent(float v){
  if (v < 2.5) return -1;
  const float V[] = {3.30,3.45,3.68,3.74,3.77,3.79,3.82,3.87,3.92,3.98,4.06,4.20};
  const int   P[] = {   0,   5,  10,  20,  30,  40,  50,  60,  70,  80,  90, 100};
  if (v <= V[0])  return 0;
  if (v >= V[11]) return 100;
  for (int i=1; i<12; i++) if (v < V[i]) return P[i-1] + (int)((v - V[i-1]) / (V[i] - V[i-1]) * (P[i] - P[i-1]));
  return 100;
}

void updatePower(){
  if (!HAS_BATTERY_SENSE){ vBat = -1; batPct = -1; return; }
  long mv = 0;
  for (int i=0; i<16; i++) mv += analogReadMilliVolts(PIN_BAT);
  vBat = (mv / 16.0) * 2.0 / 1000.0 * CAL_BAT;
  batPct = batteryPercent(vBat);
  Serial.printf("Bateria %.2f V (%d %%)\n", vBat, batPct);
}

// ================= Pantalla =================
void setStatus(const String& s, uint32_t ms = 0){ statusMsg = s; statusUntil = ms ? millis() + ms : 0; }

void drawBattery(int x, int y){
  if (batPct < 0){ display.setTextSize(1); display.setCursor(x+4, y+1); display.print("---"); return; }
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
  display.setTextSize(1); display.setCursor(0, 1);
  if (!HAS_BATTERY_SENSE)  display.print("iPets");
  else if (batPct >= 0)    display.printf("Bat %d%%  %.2fV", batPct, vBat);
  else                     display.printf("Bat ?  %.2fV", vBat);   // lectura fora de rang: ajuda a diagnosticar
  drawBattery(102, 0);
  display.drawFastHLine(0, 12, 128, SSD1306_WHITE);
  display.setTextSize(1); display.setCursor(0, 22); display.print("Potencia");
  display.setTextSize(2); display.setCursor(68, 18); display.printf("%3d%%", power);
  display.drawRect(0, 38, 128, 8, SSD1306_WHITE);
  display.fillRect(1, 39, (126 * power) / 100, 6, SSD1306_WHITE);
  display.setTextSize(1); display.setCursor(0, 54); display.print(shown);
  display.display();
}

// Pantalla gran: títol centrat (tan gran com hi càpiga), % opcional, text petit opcional
void drawAction(const char* title, int pct, const char* hint, bool invert){
  if (!displayOk) return;
  uint16_t fg = invert ? SSD1306_BLACK : SSD1306_WHITE;
  display.clearDisplay();
  if (invert) display.fillRect(0, 0, 128, OLED_H, SSD1306_WHITE);
  display.setTextColor(fg);

  int len = strlen(title);
  int size = 4;
  while (size > 1 && len * 6 * size > 128) size--;
  int x = (128 - len * 6 * size) / 2;

  if (pct < 0){
    int y = (hint[0] ? 40 : 64) / 2 - 4 * size;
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

void drawAdjust(){
  if (!displayOk) return;
  display.clearDisplay();
  display.fillRect(0, 0, 128, 12, SSD1306_WHITE);
  display.setTextColor(SSD1306_BLACK); display.setTextSize(1);
  display.setCursor(4, 2); display.print("POTENCIA");
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(3); display.setCursor(28, 18); display.printf("%3d%%", power);
  display.drawRect(0, 46, 128, 10, SSD1306_WHITE);
  display.fillRect(2, 48, (124 * power) / 100, 6, SSD1306_WHITE);
  display.display();
}

void showPowerSplash(){
  if (!displayOk || !HAS_BATTERY_SENSE) return;
  updatePower();
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1); display.setCursor(0, 0); display.print("BATERIA");
  if (batPct >= 0){
    display.setTextSize(3); display.setCursor(0, 14); display.printf("%d%%", batPct);
    display.setTextSize(1); display.setCursor(84, 22); display.printf("%.2f V", vBat);
    if (batPct <= 10){ display.setCursor(0, 50); display.print("CARREGA LA BATERIA"); }
  } else {
    display.setTextSize(2); display.setCursor(0, 16); display.print("---");
    display.setTextSize(1); display.setCursor(0, 40); display.printf("Lectura: %.2f V", vBat);
    display.setCursor(0, 52); display.print("Revisa el divisor");
  }
  display.display();
  uint32_t t0 = millis();
  while (millis() - t0 < SPLASH_MS){        // es pot saltar prement qualsevol botó
    if (anyPressed()){ waitRelease(); break; }
    delay(20);
  }
}

// ================= Potència =================
void changePower(int dir){
  if (dir > 0) power = (power < POWER_STEP) ? POWER_STEP : min(100, power + POWER_STEP);
  else         power = (power <= POWER_STEP) ? 1 : power - POWER_STEP;
  powerDirty = true; lastAdjust = millis();
}

// PUJAR o BAIXAR: canvia la potència; mantenir premut = repetició ràpida. No emet res.
void adjustPower(int pin, int dir){
  changePower(dir); drawAdjust();
  uint32_t t = millis(); bool first = true;
  while (pressed(pin)){
    if (millis() - t > (first ? REPEAT_FIRST_MS : REPEAT_MS)){
      changePower(dir); drawAdjust(); t = millis(); first = false;
    }
    delay(5);
  }
  lastAdjust = millis();
}

void savePowerIfNeeded(){
  if (powerDirty && millis() - lastAdjust > ADJUST_SHOW_MS){
    prefs.putUChar("power", (uint8_t)power);
    powerDirty = false;
    Serial.printf("Potencia desada: %d %%\n", power);
    setStatus("Potencia desada", 1000);
  }
}

// ================= Repòs =================
bool anyPressed(){ for (int i=0;i<NBUTTONS;i++) if (pressed(BUTTONS[i])) return true; return false; }
void waitRelease(){ while (anyPressed()) delay(10); delay(30); }

void goToSleep(){
  if (powerDirty){ prefs.putUChar("power", (uint8_t)power); powerDirty = false; }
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
  waitRelease();                      // la pulsació que desperta no emet
  lastActivity = millis();
}

// ================= Botons =================
bool lastBeep=HIGH, lastVib=HIGH, lastShock=HIGH, lastUp=HIGH, lastDown=HIGH;

void handleButtons(){
  bool b = digitalRead(BTN_BEEP), v = digitalRead(BTN_VIB), z = digitalRead(BTN_SHOCK);
  bool u = digitalRead(BTN_UP),   d = digitalRead(BTN_DOWN);
  bool beepEdge  = (lastBeep  == HIGH && b == LOW);
  bool vibEdge   = (lastVib   == HIGH && v == LOW);
  bool shockEdge = (lastShock == HIGH && z == LOW);
  bool upEdge    = (lastUp    == HIGH && u == LOW);
  bool downEdge  = (lastDown  == HIGH && d == LOW);

  if (beepEdge || vibEdge || shockEdge || upEdge || downEdge) lastActivity = millis();

  if (upEdge)        adjustPower(BTN_UP,   +1);
  else if (downEdge) adjustPower(BTN_DOWN, -1);
  else if (beepEdge){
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

  lastBeep = digitalRead(BTN_BEEP); lastVib = digitalRead(BTN_VIB); lastShock = digitalRead(BTN_SHOCK);
  lastUp = digitalRead(BTN_UP);     lastDown = digitalRead(BTN_DOWN);
}

// ================= Setup / loop =================
void setup(){
  setCpuFrequencyMhz(80);
  Serial.begin(115200); delay(300);
  Serial.println("\n=== Comandament iPets C3 (ESP32-C3 + CC1101 + OLED) ===");

  for (int i=0;i<NBUTTONS;i++) pinMode(BUTTONS[i], INPUT_PULLUP);
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_BAT, ADC_11db);

  prefs.begin("ipets", false);
  power = constrain((int)prefs.getUChar("power", 30), 1, 100);

  Wire.begin(PIN_SDA, PIN_SCL);
  displayOk = display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR);
  Serial.println(displayOk ? "Pantalla OK" : "ERROR: pantalla no trobada (revisa SDA=8, SCK=9)");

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
  savePowerIfNeeded();

  static uint32_t tBat = 0, tDraw = 0;
  if (millis() - tBat > 10000){ tBat = millis(); updatePower(); }
  // mentre es veu la pantalla d'ajust, no la tapem amb la principal
  if (millis() - tDraw > 150){
    tDraw = millis();
    if (powerDirty) drawAdjust(); else drawScreen();
  }

  if (millis() - lastActivity > SLEEP_MS) goToSleep();
  delay(5);
}
