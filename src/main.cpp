// M5StickC Plus2 – Startmenü
//
// Enthält drei Programme:
//   - TV-Fernbedienung (Infrarot)
//   - WLAN-Scanner (Netze, Kanalbelegung, Signal verfolgen)
//   - Wartungs-WLAN (WLAN über das Terminal, siehe terminal/)
//
// Bedienung im Menü:
//   Taste B (Seite)   : nächster Eintrag
//   Taste A (vorn)    : Eintrag starten
// In jedem Programm:
//   Power-Taste (links) kurz : zurück ins Menü (ca. 6 s halten = ausschalten)
//
// Am Terminal muss nichts gewählt werden: Meldet sich dort das
// Brückenprogramm über USB, wechselt der Stick von selbst in die Wartung.
//
// Logo: beim Start ca. 2,5 s (Taste überspringt) und als Ruhebildschirm
// nach 60 s ohne Tastendruck im Menü und in der Fernbedienung (abgedunkelt).
// Scanner und Wartung haben keinen Ruhebildschirm.
// Beliebige Taste weckt auf; dieser Tastendruck löst sonst nichts aus.

#include <Arduino.h>
#include <M5Unified.h>
#include "module.h"
#include "logo.h"

static const uint32_t BAUD = 2000000;  // Wartungs-Protokoll über USB
static const int PWR_PIN = 35;         // Power-Taste des Plus2 (gedrückt = LOW)
static const uint32_t RUHE_NACH_MS = 60000;
static const uint8_t HELL = 90, HELL_RUHE = 20;

enum Modus { MENUE, FERNBEDIENUNG, SCANNER, WARTUNG };
static Modus modus = MENUE;

struct Eintrag { const char *titel; const char *zeile; uint16_t farbe; Modus ziel; };
static const Eintrag EINTRAEGE[] = {
  {"TV-Fernbedienung", "Infrarot: Samsung, LG, Sony ...", TFT_CYAN,  FERNBEDIENUNG},
  {"WLAN-Scanner",     "Netze, Kanaele, Signal suchen",   TFT_YELLOW, SCANNER},
  {"Wartungs-WLAN",    "WLAN am Terminal freigeben",      0x07E0,    WARTUNG},
};
static constexpr int ANZAHL = sizeof(EINTRAEGE) / sizeof(EINTRAEGE[0]);
static int auswahl = 0;

// ---------- Power-Taste ----------
bool zurueckGedrueckt() {
  // eigene Auswertung von GPIO 35 (entprellt, löst beim Loslassen aus)
  static bool war = false;
  static uint32_t seit = 0;
  bool jetzt = digitalRead(PWR_PIN) == LOW;
  bool ausgeloest = false;
  if (jetzt && !war) seit = millis();
  if (!jetzt && war) {
    uint32_t dauer = millis() - seit;
    ausgeloest = dauer > 30 && dauer < 2000;
  }
  war = jetzt;
  return ausgeloest || M5.BtnPWR.wasClicked();
}

// ---------- Logo ----------
static void logoZeichnen(bool mitText) {
  auto &d = M5.Display;
  d.setRotation(1);  // quer, 240x135
  d.startWrite();
  d.fillScreen(TFT_BLACK);
  int x = mitText ? 0 : (d.width() - LOGO_B) / 2;
  d.pushImage(x, 0, LOGO_B, LOGO_H, (const m5gfx::rgb565_t *)LOGO);
  if (mitText) {
    d.setTextDatum(middle_center);
    d.setFont(&fonts::Font4);
    d.setTextColor(0x5D7F, TFT_BLACK);   // hellblau
    d.drawString("Evereus", 135 + 52, 58);
    d.setFont(&fonts::Font0);
    d.setTextColor(0xFC00, TFT_BLACK);   // orange
    d.drawString("M5 Stick", 135 + 52, 84);
  }
  d.endWrite();
}

// ---------- Ruhebildschirm ----------
static bool ruhe = false;
static uint32_t letzteAktivitaet = 0;

static bool tasteGedrueckt() {
  return M5.BtnA.wasPressed() || M5.BtnB.wasPressed() || digitalRead(PWR_PIN) == LOW;
}

// ---------- Menü ----------
static void menueZeichnen() {
  auto &d = M5.Display;
  d.setRotation(1);  // quer, 240x135
  d.startWrite();
  d.fillScreen(TFT_BLACK);
  d.setTextDatum(top_left);
  d.setFont(&fonts::Font0);
  d.setTextColor(TFT_DARKGREY, TFT_BLACK);
  int akku = M5.Power.getBatteryLevel();
  d.drawString("MENUE", 6, 4);
  if (akku >= 0) {
    d.setTextDatum(top_right);
    d.drawString("Akku " + String(akku) + " %", 234, 4);
    d.setTextDatum(top_left);
  }

  for (int i = 0; i < ANZAHL; i++) {
    int y = 16 + i * 35;
    bool aktiv = i == auswahl;
    uint16_t f = EINTRAEGE[i].farbe;
    if (aktiv) {
      d.fillRoundRect(2, y, 236, 33, 6, 0x2104);
      d.fillRoundRect(2, y, 5, 33, 2, f);
    }
    d.setFont(&fonts::Font2);
    d.setTextColor(aktiv ? f : TFT_LIGHTGREY, aktiv ? 0x2104 : TFT_BLACK);
    d.drawString(EINTRAEGE[i].titel, 14, y + 2);
    d.setFont(&fonts::Font0);
    d.setTextColor(aktiv ? TFT_WHITE : TFT_DARKGREY, aktiv ? 0x2104 : TFT_BLACK);
    d.drawString(EINTRAEGE[i].zeile, 14, y + 22);
  }

  d.setTextColor(TFT_DARKGREY, TFT_BLACK);
  d.drawString("B: weiter   A: starten", 6, 124);
  d.endWrite();
}

static void starte(Modus m) {
  modus = m;
  ruhe = false;
  letzteAktivitaet = millis();
  M5.Display.setBrightness(HELL);
  M5.Display.setFont(&fonts::Font0);
  M5.Display.setTextSize(1);
  if (m == FERNBEDIENUNG) irStart();
  else if (m == SCANNER) scannerStart();
  else if (m == WARTUNG) wartungStart();
  else menueZeichnen();
}

// ---------- Arduino ----------
void setup() {
  Serial.setRxBufferSize(16384);
  Serial.setTxBufferSize(4096);
  Serial.begin(BAUD);

  auto cfg = M5.config();
  cfg.serial_baudrate = 0;  // M5Unified soll die Schnittstelle nicht anfassen
  M5.begin(cfg);            // setzt beim Plus2 auch HOLD (GPIO 4), damit er an bleibt
  M5.Display.setBrightness(HELL);
  pinMode(PWR_PIN, INPUT);

  // Startbild: Logo, bis 2,5 s um sind oder eine Taste gedrückt wird.
  // Meldet sich währenddessen das Terminal, geht es sofort in die Wartung.
  logoZeichnen(true);
  uint32_t start = millis();
  while (millis() - start < 2500) {
    M5.update();
    if (wartungImHintergrund()) { starte(WARTUNG); return; }
    if (M5.BtnA.wasPressed() || M5.BtnB.wasPressed()) break;
    delay(10);
  }
  M5.update();  // Tastendruck vom Überspringen verwerfen
  starte(MENUE);
}

void loop() {
  M5.update();

  // Ruhebildschirm (nicht in der Wartung: dort muss der QR-Code sichtbar bleiben;
  // nicht im Scanner: dort läuft man mit dem Stick herum, ohne zu drücken)
  if (modus == MENUE || modus == FERNBEDIENUNG) {
    if (ruhe) {
      if (modus == MENUE && wartungImHintergrund()) { starte(WARTUNG); return; }
      if (tasteGedrueckt()) {
        while (digitalRead(PWR_PIN) == LOW) delay(10);  // Power-Taste: nur aufwecken
        M5.update();
        starte(modus);  // Bild des Programms neu zeichnen
        return;
      }
      delay(20);
      return;
    }
    if (M5.BtnA.isPressed() || M5.BtnB.isPressed() || digitalRead(PWR_PIN) == LOW)
      letzteAktivitaet = millis();
    if (millis() - letzteAktivitaet > RUHE_NACH_MS) {
      ruhe = true;
      logoZeichnen(false);
      M5.Display.setBrightness(HELL_RUHE);
      return;
    }
  }

  switch (modus) {
    case MENUE: {
      // Terminal-Programm meldet sich -> direkt in die Wartung
      if (wartungImHintergrund()) { starte(WARTUNG); break; }
      zurueckGedrueckt();  // Tastenzustand mitführen
      if (M5.BtnB.wasClicked()) { auswahl = (auswahl + 1) % ANZAHL; menueZeichnen(); }
      if (M5.BtnA.wasClicked()) { starte(EINTRAEGE[auswahl].ziel); break; }
      static uint32_t letzte = 0;  // Akkuanzeige auffrischen
      if (millis() - letzte > 30000) { letzte = millis(); menueZeichnen(); }
      delay(5);
      break;
    }
    case FERNBEDIENUNG:
      if (!irLoop()) starte(MENUE);
      break;
    case SCANNER:
      if (!scannerLoop()) starte(MENUE);
      break;
    case WARTUNG:
      if (!wartungLoop()) starte(MENUE);
      break;
  }
}
