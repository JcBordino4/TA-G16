// ==========================
//  TP1 – IoT (ESP32 – Wokwi)
// ==========================
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <DHTesp.h>
#include <math.h>   // powf() para curva perceptual del PWM

// ===== Selector de PWM =====
// 1 = usar analogWrite() (Wokwi / cores nuevos ESP32)
// 0 = usar LEDC nativo (por si el IDE del labo no tiene analogWrite)
#define USE_ANALOG_WRITE 1

#if USE_ANALOG_WRITE == 0
  #include "esp32-hal-ledc.h"  // LEDC nativo ESP32
#endif

// --------------------------
// PINOUT (ajustado al TP)
// --------------------------
#define PIN_DHT          33   // DHT22 DATA (cambiar a DHT11 en setup() si hace falta)
#define PIN_POTE         32   // Potenciómetro (ADC1)
#define PIN_BTN          19   // Botón modos (INPUT_PULLUP)
#define PIN_TOUCH_PLUS   13   // Touch +  (T4)  (o botón + a GND)
#define PIN_TOUCH_MINUS  4    // Touch -  (T0)  (o botón - a GND) ¡no mantener LOW al boot!
#define PIN_LED_EXT      23   // LED externo alarma
#define PIN_LED_INT       2   // LED integrado (PWM)

// I2C OLED
#define I2C_SDA          21
#define I2C_SCL          22

// --------------------------
// OLED (SSD1306 128x64)
// --------------------------
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// --------------------------
// DHT
// --------------------------
DHTesp dht;

// --------------------------
// Estados y configuración
// --------------------------
volatile uint8_t modo = 1;   // 1..4
float HmD = 40.0;            // Humedad mínima deseada
float TMD = 30.0;            // Temp. máxima deseada

// Antirrebote botón
unsigned long lastBtnMs = 0;
const unsigned long DEBOUNCE_MS = 200;

// Touch (umbrales)
uint16_t touchPlusThreshold  = 30;
uint16_t touchMinusThreshold = 30;
unsigned long lastTouchMs = 0;
const unsigned long TOUCH_REPEAT_MS = 200;

// DHT cada 1.5 s
unsigned long lastDhtMs = 0;
const unsigned long DHT_PERIOD_MS = 1500;
float tempC = NAN, humPct = NAN;

// --------------------------
// Helpers de UI
// --------------------------
void oledClear() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
}

void oledHeader(const char* title) {
  display.setCursor(0, 0);
  display.setTextSize(1);
  display.print(title);
  display.drawLine(0, 10, 127, 10, SSD1306_WHITE);
}

void oledFlush() { display.display(); }

// --------------------------
// Lecturas y lógica
// --------------------------
void leerDHTSiHaceFalta() {
  unsigned long now = millis();
  if (now - lastDhtMs >= DHT_PERIOD_MS) {
    TempAndHumidity th = dht.getTempAndHumidity();
    tempC = th.temperature;
    humPct = th.humidity;
    lastDhtMs = now;
  }
}

void actualizarAlarma() {
  bool critico = false;
  if (!isnan(tempC) && tempC > TMD) critico = true;
  if (!isnan(humPct) && humPct < HmD) critico = true;
  digitalWrite(PIN_LED_EXT, critico ? HIGH : LOW);
}

void dibujarModo1() {
  oledClear();
  oledHeader("Modo 1: Ambiente");
  display.setCursor(0, 18);
  display.setTextSize(2);
  display.print("T: ");
  if (isnan(tempC)) display.print("--"); else display.print((int)round(tempC));
  display.cp437(true); display.write((uint8_t)247); // °
  display.print("C\n");

  display.print("H: ");
  if (isnan(humPct)) display.print("--"); else display.print((int)round(humPct));
  display.print("%\n");

  display.setTextSize(1);
  display.print("HmD>="); display.print(HmD, 0); display.print("%  ");
  display.print("TMD<="); display.print(TMD, 0); display.print("C");
  oledFlush();
}

void dibujarModo2() {
  // Lee ADC (0..4095) y mapea a PWM con curva perceptual para notar mejor el brillo
  int   adc  = analogRead(PIN_POTE);                 // 0..4095
  float x    = constrain(adc / 4095.0f, 0.0f, 1.0f);
  int   duty8 = (int)roundf(255.0f * powf(x, 2.2f)); // 0..255 perceptual

#if USE_ANALOG_WRITE
  analogWrite(PIN_LED_INT, duty8);
#else
  // LEDC: 10 bits a 1 kHz
  int duty10 = map(duty8, 0, 255, 0, 1023);
  ledcWrite(0, duty10);
#endif

  oledClear();
  oledHeader("Modo 2: LED PWM");
  display.setCursor(0, 18);
  display.setTextSize(2);
  display.print("ADC:"); display.print(adc);
#if USE_ANALOG_WRITE
  display.print("\nPWM:"); display.print(duty8);
#else
  display.print("\nPWM:"); display.print(duty10);
#endif
  oledFlush();
}

void dibujarModo3() {
  unsigned long now = millis();
  if (now - lastTouchMs >= TOUCH_REPEAT_MS) {
    uint16_t vPlus  = touchRead(PIN_TOUCH_PLUS);
    uint16_t vMinus = touchRead(PIN_TOUCH_MINUS);
    bool add   = (vPlus  < touchPlusThreshold);
    bool minus = (vMinus < touchMinusThreshold);
    if (add)   { HmD = min(100.0f, HmD + 1.0f); lastTouchMs = now; }
    if (minus) { HmD = max(0.0f,   HmD - 1.0f); lastTouchMs = now; }
  }

  oledClear();
  oledHeader("Modo 3: Humedad min");
  display.setCursor(0, 18);
  display.setTextSize(2);
  display.print("HmD: ");
  display.print((int)round(HmD));
  display.print("%\n");
  display.setTextSize(1);
  display.print("Touch + (G13) / Touch - (G4)");
  oledFlush();
}

void dibujarModo4() {
  unsigned long now = millis();
  if (now - lastTouchMs >= TOUCH_REPEAT_MS) {
    uint16_t vPlus  = touchRead(PIN_TOUCH_PLUS);
    uint16_t vMinus = touchRead(PIN_TOUCH_MINUS);
    bool add   = (vPlus  < touchPlusThreshold);
    bool minus = (vMinus < touchMinusThreshold);
    if (add)   { TMD = min(80.0f, TMD + 1.0f); lastTouchMs = now; }
    if (minus) { TMD = max(0.0f,  TMD - 1.0f); lastTouchMs = now; }
  }

  oledClear();
  oledHeader("Modo 4: Temp max");
  display.setCursor(0, 18);
  display.setTextSize(2);
  display.print("TMD: ");
  display.print((int)round(TMD));
  display.cp437(true); display.write((uint8_t)247); display.print("C\n");
  display.setTextSize(1);
  display.print("Touch + (G13) / Touch - (G4)");
  oledFlush();
}

void cambiarModoSiBtn() {
  int val = digitalRead(PIN_BTN);       // activo en LOW
  unsigned long now = millis();
  if (val == LOW && (now - lastBtnMs) > DEBOUNCE_MS) {
    lastBtnMs = now;
    modo++;
    if (modo > 4) modo = 1;
  }
}

void setup() {
  Serial.begin(115200);

  // I2C + Display
  Wire.begin(I2C_SDA, I2C_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    while (true) { Serial.println("[ERR] OLED no encontrado"); delay(1000); }
  }
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("TP1 – IoT – ESP32");
  display.display();

  // DHT22 (si el módulo del labo es DHT11, cambiar aquí):
  dht.setup(PIN_DHT, DHTesp::DHT22);
  // dht.setup(PIN_DHT, DHTesp::DHT11);

  // GPIO
  pinMode(PIN_BTN, INPUT_PULLUP);
  pinMode(PIN_LED_EXT, OUTPUT);
  pinMode(PIN_LED_INT, OUTPUT);

  // ADC 12-bit + atenuación 11 dB (0..3.3V) para el pote (mejora rango real)
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_POTE, ADC_11db);

#if USE_ANALOG_WRITE == 0
  // PWM LED integrado por LEDC (canal 0, 1 kHz, 10 bits)
  ledcSetup(0, 1000, 10);
  ledcAttachPin(PIN_LED_INT, 0);
#endif
}

void loop() {
  cambiarModoSiBtn();
  leerDHTSiHaceFalta();
  actualizarAlarma();

  switch (modo) {
    case 1: dibujarModo1(); break;
    case 2: dibujarModo2(); break;
    case 3: dibujarModo3(); break;
    case 4: dibujarModo4(); break;
  }
  delay(50);
}
