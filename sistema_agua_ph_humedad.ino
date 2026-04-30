// ============================================================
//  Sistema de Monitoreo de Agua + Humedad del Suelo + pH
//
//  - Tanque:   sensor ultrasonido → nivel en %
//  - Suelo:    sensor humedad en A0 → activa bomba si < 50%
//  - pH:       sensor en A1 → SOLO se mide al presionar botón Pin 8
//              Muestra resultado 5 seg en OLED, luego regresa
//  - Comandos Serial: 'apagar' / 'encender'
// ============================================================

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ---------- OLED ----------
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// ---------- Pines ----------
#define TRIG          9
#define ECHO          10
#define LED_VERDE     4
#define LED_AMARILLO  5
#define LED_ROJO      6
#define BUZZER        7
#define BOMBA         3
#define BOTON_PH      8    // Botón para medir pH — conectar entre Pin 8 y GND
#define HUMEDAD_PIN   A0   // Sensor humedad del suelo
#define PH_PIN        A1   // Sensor pH

// ---------- Calibración humedad ----------
const int airValue   = 665;   // Raw en aire (seco)
const int waterValue = 230;   // Raw en agua (húmedo)

// ---------- Distancias del tanque (cm) ----------
#define DIST_LLENO   4.22
#define DIST_VACIO   15.71

// ---------- Calibración pH ----------
float calibration_value = 31.8; //29.34

// ---------- Estado global ----------
bool sistemaApagado = false;

// Bandera que activa la lectura de pH al presionar el botón
volatile bool leerPH       = false;
volatile unsigned long ultimoBoton = 0;
#define DEBOUNCE_MS 250

// ============================================================
//  INTERRUPCIÓN — no disponible en Pin 8 en Uno/R4
//  Se usa polling en el loop (Pin 8 no es INT pin)
// ============================================================

// ============================================================
//  SETUP
// ============================================================
void setup() {
  Serial.begin(9600);

  pinMode(TRIG,         OUTPUT);
  pinMode(ECHO,         INPUT);
  pinMode(LED_VERDE,    OUTPUT);
  pinMode(LED_AMARILLO, OUTPUT);
  pinMode(LED_ROJO,     OUTPUT);
  pinMode(BUZZER,       OUTPUT);
  pinMode(BOMBA,        OUTPUT);
  pinMode(BOTON_PH,     INPUT_PULLUP); // Botón entre Pin 8 y GND, sin resistencia externa

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("ERROR: OLED no encontrado en 0x3C");
    while (1);
  }
  display.clearDisplay();
  display.display();

  Serial.println("Sistema iniciado.");
  Serial.println("Presiona el boton (Pin 8) para medir pH.");
  Serial.println("Escribe 'apagar' o 'encender'.");
}

// ============================================================
//  FUNCIONES DE PANTALLA
// ============================================================

// Pantalla principal: tanque + humedad
void mostrarNivel(int nivelAgua, int humedad) {
  display.clearDisplay();
  display.setTextColor(WHITE);

  display.setTextSize(2);
  display.setCursor(0, 0);
  display.print("Tanque:");
  display.print(nivelAgua);
  display.print("%");

  display.setTextSize(2);
  display.setCursor(0, 35);
  display.print("Suelo:");
  display.print(humedad);
  display.print("%");

  display.display();
}

// Pantalla mientras toma muestras de pH
void mostrarMidiendoPH() {
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setTextSize(1);
  display.setCursor(20, 25);
  display.print("Midiendo pH...");
  display.display();
}

// Pantalla con resultado de pH
void mostrarValorPH(float ph) {
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setTextSize(3);
  display.setCursor(10, 8);
  display.print(ph, 2);
  display.setTextSize(1);
  display.setCursor(40, 52);
  display.print("pH");
  display.display();
}

// Pantalla sistema apagado
void mostrarApagado() {
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setTextSize(2);
  display.setCursor(10, 20);
  display.print("SISTEMA");
  display.setCursor(10, 45);
  display.print("APAGADO");
  display.display();
}

// ============================================================
//  UTILIDADES
// ============================================================
void apagarLEDs() {
  digitalWrite(LED_VERDE,    LOW);
  digitalWrite(LED_AMARILLO, LOW);
  digitalWrite(LED_ROJO,     LOW);
}

void apagarTodo() {
  apagarLEDs();
  noTone(BUZZER);
  analogWrite(BOMBA, 0);
}

float medirDistancia() {
  digitalWrite(TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG, LOW);
  long duracion = pulseIn(ECHO, HIGH, 30000UL); // timeout 30 ms
  if (duracion == 0) return DIST_VACIO;
  return duracion * 0.034 / 2.0;
}

int leerHumedad() {
  int rawValue = analogRead(HUMEDAD_PIN);
  int humedad  = map(rawValue, airValue, waterValue, 0, 100);
  return constrain(humedad, 0, 100);
}

// ============================================================
//  LECTURA COMPLETA DE pH (~3 seg, solo al presionar botón)
// ============================================================
float medirPH() {
  int buffer_arr[10], temp;
  unsigned long avgval = 0;

  mostrarMidiendoPH();

  // 10 muestras con 300 ms entre cada una
  for (int i = 0; i < 10; i++) {
    buffer_arr[i] = analogRead(PH_PIN);
    delay(300);
  }

  // Ordenar burbuja (menor a mayor)
  for (int i = 0; i < 9; i++) {
    for (int j = i + 1; j < 10; j++) {
      if (buffer_arr[i] > buffer_arr[j]) {
        temp          = buffer_arr[i];
        buffer_arr[i] = buffer_arr[j];
        buffer_arr[j] = temp;
      }
    }
  }

  // Promedio de las 6 muestras centrales
  for (int i = 2; i < 8; i++) avgval += buffer_arr[i];

  float volt   = (float)avgval * 5.0 / 1024.0 / 6.0;
  float ph_act = -5.70 * volt + calibration_value;

  return ph_act;
}

// ============================================================
//  COMANDOS SERIAL
// ============================================================
void revisarSerial() {
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    if (cmd == "apagar") {
      sistemaApagado = true;
      apagarTodo();
      mostrarApagado();
      Serial.println(">>> Sistema APAGADO. Escribe 'encender' para reactivar.");
    } else if (cmd == "encender") {
      sistemaApagado = false;
      Serial.println(">>> Sistema ENCENDIDO.");
    }
  }
}

// ============================================================
//  LOOP PRINCIPAL
// ============================================================
void loop() {
  revisarSerial();

  if (sistemaApagado) {
    delay(200);
    return;
  }

  // --------------------------------------------------------
  //  Polling del botón Pin 8 (debounce manual)
  // --------------------------------------------------------
  if (digitalRead(BOTON_PH) == LOW) {
    unsigned long ahora = millis();
    if (ahora - ultimoBoton > DEBOUNCE_MS) {
      ultimoBoton = ahora;

      float ph = medirPH();             // ~3 seg muestreando

      Serial.print("pH Val: ");
      Serial.println(ph, 2);

      mostrarValorPH(ph);
      delay(5000);                      // Mostrar 5 seg, luego regresa al nivel
    }
  }

  // --------------------------------------------------------
  //  Leer sensores
  // --------------------------------------------------------
  float distancia = medirDistancia();
  int nivelAgua = map(
    (int)(distancia * 100),
    (int)(DIST_VACIO * 100),
    (int)(DIST_LLENO * 100),
    0, 100
  );
  nivelAgua = constrain(nivelAgua, 0, 100);

  int humedad = leerHumedad();

  // --------------------------------------------------------
  //  Mostrar en pantalla y serial
  // --------------------------------------------------------
  mostrarNivel(nivelAgua, humedad);
  Serial.print("Tanque: ");
  Serial.print(nivelAgua);
  Serial.print("% | Suelo: ");
  Serial.print(humedad);
  Serial.println("%");

  // --------------------------------------------------------
  //  Bomba: enciende si suelo < 50% y tanque > 10%
  // --------------------------------------------------------
  if (humedad < 50 && nivelAgua > 10) {
    analogWrite(BOMBA, 255);
    delay(2000);
    analogWrite(BOMBA, 0);
    delay(2000);
  }

  // --------------------------------------------------------
  //  LEDs y buzzer según nivel del tanque
  // --------------------------------------------------------
  apagarLEDs();

  if (nivelAgua >= 50) {
    // 50–100%: LED verde, sin buzzer
    digitalWrite(LED_VERDE, HIGH);

  } else if (nivelAgua >= 25) {
    // 25–49%: LED amarillo + buzzer 5 seg
    digitalWrite(LED_AMARILLO, HIGH);
    tone(BUZZER, 1000);
    delay(5000);
    noTone(BUZZER);

  } else if (nivelAgua >= 10) {
    // 10–24%: LED rojo + buzzer 5seg, pausa 2seg, buzzer 5seg
    digitalWrite(LED_ROJO, HIGH);
    tone(BUZZER, 2000);
    delay(5000);
    noTone(BUZZER);
    delay(2000);
    tone(BUZZER, 2000);
    delay(5000);
    noTone(BUZZER);

  } else {
    // 0–9%: LED rojo fijo, sin buzzer
    digitalWrite(LED_ROJO, HIGH);
  }

  delay(500);
}
