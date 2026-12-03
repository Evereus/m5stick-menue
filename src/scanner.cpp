// M5StickC Plus2 – Modul WLAN-Scanner (Teil von M5StickMenue)
//
// Drei Ansichten:
//   Liste   : alle Netze in Reichweite, stärkstes oben (alle ~6 s neu)
//   Kanäle  : Belegung der Kanäle 1–13 und Empfehlung (1, 6 oder 11)
//   Verfolgen: ein Netz live messen (ca. 4x pro Sekunde), mit Ton auf Wunsch
//
// Bedienung:
//   Liste    : B kurz = nächstes Netz, B lang = Kanalansicht, A = Netz verfolgen
//   Kanäle   : B oder A = zurück zur Liste
//   Verfolgen: B = Ton an/aus, A = zurück zur Liste
//   Überall  : Power-Taste kurz = zurück ins Menü
//
// Hinweis: Der ESP32 funkt nur im 2,4-GHz-Band, 5-GHz-Netze sind unsichtbar.
// Kein Ruhebildschirm (man läuft mit dem Stick herum, ohne zu drücken);
// stattdessen nach 5 min ohne Tastendruck zurück ins Menü, WLAN aus.

#include <M5Unified.h>
#include <WiFi.h>
#include "module.h"

namespace {

constexpr int MAX_NETZE = 40;
constexpr uint32_t SCAN_ABSTAND_MS = 6000;
constexpr uint32_t AUS_NACH_MS = 5UL * 60 * 1000;
constexpr int ZEILEN = 6, ZEILE_H = 18, LISTE_Y = 14;

struct Netz {
  char ssid[33];
  uint8_t bssid[6];
  int8_t rssi;
  uint8_t kanal;
  uint8_t verschl;  // wifi_auth_mode_t
};

Netz netze[MAX_NETZE];
int anzahl = 0;
int auswahl = 0, oben = 0;
uint8_t auswahlBssid[6] = {0};
bool hatAuswahl = false;

enum Ansicht { LISTE, KANAELE, VERFOLGEN };
Ansicht ansicht = LISTE;

bool scanLaeuft = false;
uint32_t letzterScan = 0, letzteTaste = 0;
bool neuZeichnen = true;

// Verfolgen
int8_t liveRssi = 0, liveMin = 0, liveMax = -127;
bool liveGefunden = false;
uint32_t liveZuletztGesehen = 0;
bool ton = false;

M5Canvas bild(&M5.Display);
bool bildOk = false;

LovyanGFX &zeichenflaeche() {
  if (bildOk) return bild;
  return M5.Display;
}

// ---------- Hilfen ----------
const char *verschlText(uint8_t v) {
  switch (v) {
    case WIFI_AUTH_OPEN:            return "offen";
    case WIFI_AUTH_WEP:             return "WEP (unsicher)";
    case WIFI_AUTH_WPA_PSK:         return "WPA (alt)";
    case WIFI_AUTH_WPA2_PSK:        return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK:    return "WPA/WPA2";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-Enterprise";
    case WIFI_AUTH_WPA3_PSK:        return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK:   return "WPA2/WPA3";
    default:                        return "?";
  }
}

uint16_t signalFarbe(int rssi) {
  if (rssi >= -60) return TFT_GREEN;
  if (rssi >= -70) return TFT_YELLOW;
  if (rssi >= -80) return 0xFC00;  // orange
  return TFT_RED;
}

int balkenAnzahl(int rssi) {
  if (rssi >= -55) return 4;
  if (rssi >= -67) return 3;
  if (rssi >= -78) return 2;
  return 1;
}

void signalSymbol(LovyanGFX &g, int x, int y, int rssi) {
  int n = balkenAnzahl(rssi);
  uint16_t f = signalFarbe(rssi);
  for (int i = 0; i < 4; i++) {
    int h = 3 + i * 3;
    g.fillRect(x + i * 4, y + 12 - h, 3, h, i < n ? f : 0x39E7);
  }
}

void kopf(LovyanGFX &g, const char *titel) {
  g.setFont(&fonts::Font0);
  g.setTextDatum(top_left);
  g.setTextColor(TFT_DARKGREY, TFT_BLACK);
  g.drawString(titel, 4, 3);
  int akku = M5.Power.getBatteryLevel();
  g.setTextDatum(top_right);
  if (akku >= 0) g.drawString("Akku " + String(akku) + "%", 236, 3);
  if (scanLaeuft) g.fillCircle(170, 6, 2, TFT_CYAN);  // Scan läuft
  g.setTextDatum(top_left);
}

void fuss(LovyanGFX &g, const char *text) {
  g.setFont(&fonts::Font0);
  g.setTextDatum(bottom_left);
  g.setTextColor(TFT_DARKGREY, TFT_BLACK);
  g.drawString(text, 4, 134);
  g.setTextDatum(top_left);
}

String gekuerzt(LovyanGFX &g, const char *s, int maxBreite) {
  String t = (s && *s) ? String(s) : String("(versteckt)");
  if (g.textWidth(t) <= maxBreite) return t;
  while (t.length() > 1 && g.textWidth(t + "..") > maxBreite) t.remove(t.length() - 1);
  return t + "..";
}

void anzeigen() {
  if (bildOk) bild.pushSprite(0, 0);
}

// ---------- Scan ----------
void scanStarten() {
  // aktiv, versteckte Netze mitzählen, 120 ms je Kanal -> ca. 1,6 s
  WiFi.scanNetworks(true, true, false, 120);
  scanLaeuft = true;
}

void auswahlMerken() {
  if (auswahl >= 0 && auswahl < anzahl) {
    memcpy(auswahlBssid, netze[auswahl].bssid, 6);
    hatAuswahl = true;
  }
}

void scanAuswerten(int n) {
  anzahl = 0;
  for (int i = 0; i < n && anzahl < MAX_NETZE; i++) {
    Netz &z = netze[anzahl++];
    strlcpy(z.ssid, WiFi.SSID(i).c_str(), sizeof(z.ssid));
    memcpy(z.bssid, WiFi.BSSID(i), 6);
    z.rssi = WiFi.RSSI(i);
    z.kanal = WiFi.channel(i);
    z.verschl = WiFi.encryptionType(i);
  }
  WiFi.scanDelete();
  // nach Signalstärke sortieren (wenige Einträge -> einfaches Einfügen)
  for (int i = 1; i < anzahl; i++) {
    Netz t = netze[i];
    int j = i - 1;
    while (j >= 0 && netze[j].rssi < t.rssi) { netze[j + 1] = netze[j]; j--; }
    netze[j + 1] = t;
  }
  // Auswahl auf dasselbe Netz halten
  auswahl = 0;
  if (hatAuswahl)
    for (int i = 0; i < anzahl; i++)
      if (memcmp(netze[i].bssid, auswahlBssid, 6) == 0) { auswahl = i; break; }
  if (auswahl < oben) oben = auswahl;
  if (auswahl >= oben + ZEILEN) oben = auswahl - ZEILEN + 1;
  if (oben > max(0, anzahl - ZEILEN)) oben = max(0, anzahl - ZEILEN);
}

// ---------- Ansicht: Liste ----------
void listeZeichnen() {
  auto &g = zeichenflaeche();
  g.startWrite();
  g.fillScreen(TFT_BLACK);
  char t[32];
  snprintf(t, sizeof(t), "WLAN-Scanner  %d Netze", anzahl);
  kopf(g, t);

  if (anzahl == 0) {
    g.setFont(&fonts::Font2);
    g.setTextDatum(middle_center);
    g.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    g.drawString(scanLaeuft || letzterScan == 0 ? "Suche Netze ..." : "Keine Netze gefunden", 120, 64);
    g.setTextDatum(top_left);
  }

  for (int z = 0; z < ZEILEN && oben + z < anzahl; z++) {
    int i = oben + z;
    const Netz &n = netze[i];
    int y = LISTE_Y + z * ZEILE_H;
    bool aktiv = i == auswahl;
    uint16_t hg = aktiv ? 0x2104 : TFT_BLACK;
    if (aktiv) g.fillRoundRect(0, y, 240, ZEILE_H - 1, 3, hg);
    signalSymbol(g, 4, y + 2, n.rssi);

    g.setFont(&fonts::Font2);
    // offene Netze orange, sonst normal
    uint16_t f = n.verschl == WIFI_AUTH_OPEN ? 0xFC00 : (aktiv ? TFT_WHITE : TFT_LIGHTGREY);
    if (!n.ssid[0]) f = TFT_DARKGREY;
    g.setTextColor(f, hg);
    g.drawString(gekuerzt(g, n.ssid, 140), 24, y + 1);

    g.setFont(&fonts::Font0);
    g.setTextColor(aktiv ? TFT_CYAN : TFT_DARKGREY, hg);
    g.setTextDatum(top_right);
    g.drawString("K" + String(n.kanal), 194, y + 5);
    g.setTextColor(signalFarbe(n.rssi), hg);
    g.drawString(String(n.rssi), 236, y + 5);
    g.setTextDatum(top_left);
  }
  // Rollbalken
  if (anzahl > ZEILEN) {
    int h = ZEILEN * ZEILE_H;
    int bh = max(8, h * ZEILEN / anzahl);
    int by = LISTE_Y + (h - bh) * oben / (anzahl - ZEILEN);
    g.fillRect(238, by, 2, bh, TFT_DARKGREY);
  }
  fuss(g, "B:weiter  B lang:Kanaele  A:verfolgen");
  g.endWrite();
  anzeigen();
}

// ---------- Ansicht: Kanäle ----------
int empfehlung() {
  // Störung je Kandidat: Netze im Abstand < 5 Kanäle zählen, stärkere mehr
  const int kandidaten[3] = {1, 6, 11};
  int best = 1;
  long bestWert = LONG_MAX;
  for (int k : kandidaten) {
    long wert = 0;
    for (int i = 0; i < anzahl; i++) {
      int abst = abs(netze[i].kanal - k);
      if (abst >= 5) continue;
      int staerke = max(1, netze[i].rssi + 100);   // -100 dBm -> 1, -40 dBm -> 60
      wert += (long)staerke * (5 - abst);           // gleicher Kanal zählt am meisten
    }
    if (wert < bestWert) { bestWert = wert; best = k; }
  }
  return best;
}

void kanaeleZeichnen() {
  auto &g = zeichenflaeche();
  g.startWrite();
  g.fillScreen(TFT_BLACK);
  kopf(g, "Kanalbelegung 2,4 GHz");

  int zahl[14] = {0};
  int staerkste[14];
  for (int k = 0; k < 14; k++) staerkste[k] = -127;
  for (int i = 0; i < anzahl; i++) {
    int k = netze[i].kanal;
    if (k < 1 || k > 13) continue;
    zahl[k]++;
    staerkste[k] = max(staerkste[k], (int)netze[i].rssi);
  }
  int emp = anzahl ? empfehlung() : 0;

  // Balken: Höhe = stärkstes Signal, Zahl darüber = Anzahl Netze
  const int x0 = 6, breite = 17, unten = 112, hoehe = 74;
  for (int k = 1; k <= 13; k++) {
    int x = x0 + (k - 1) * breite;
    if (zahl[k]) {
      int h = constrain(map(staerkste[k], -95, -35, 4, hoehe), 4, hoehe);
      g.fillRect(x + 2, unten - h, breite - 4, h, signalFarbe(staerkste[k]));
      g.setFont(&fonts::Font0);
      g.setTextDatum(bottom_center);
      g.setTextColor(TFT_WHITE, TFT_BLACK);
      g.drawString(String(zahl[k]), x + breite / 2, unten - h - 2);
    }
    g.setFont(&fonts::Font0);
    g.setTextDatum(top_center);
    g.setTextColor(k == emp ? TFT_GREEN : TFT_DARKGREY, TFT_BLACK);
    g.drawString(String(k), x + breite / 2, unten + 3);
  }
  g.drawFastHLine(x0, unten + 1, 13 * breite, TFT_DARKGREY);
  if (emp) {
    int x = x0 + (emp - 1) * breite;
    g.drawRect(x, unten + 1, breite, 11, TFT_GREEN);
  }

  g.setTextDatum(top_left);
  g.setFont(&fonts::Font0);
  g.setTextColor(TFT_GREEN, TFT_BLACK);
  if (emp) g.drawString("Empfehlung: Kanal " + String(emp), 4, 15);
  fuss(g, "Zahl=Netze Hoehe=Signal  A/B:zurueck");
  g.endWrite();
  anzeigen();
}

// ---------- Ansicht: Verfolgen ----------
void verfolgenStarten() {
  if (auswahl < 0 || auswahl >= anzahl) return;
  auswahlMerken();
  ansicht = VERFOLGEN;
  liveRssi = netze[auswahl].rssi;
  liveMin = liveMax = liveRssi;
  liveGefunden = true;
  liveZuletztGesehen = millis();
}

void verfolgenScan() {
  const Netz &n = netze[auswahl];
  // nur dieser Kanal und diese BSSID -> ca. 0,15 s je Messung
  WiFi.scanNetworks(true, true, false, 120, n.kanal, nullptr, n.bssid);
  scanLaeuft = true;
}

void verfolgenAuswerten(int ergebnisse) {
  const Netz &n = netze[auswahl];
  bool gefunden = false;
  for (int i = 0; i < ergebnisse; i++) {
    if (memcmp(WiFi.BSSID(i), n.bssid, 6) == 0) {
      liveRssi = WiFi.RSSI(i);
      gefunden = true;
      break;
    }
  }
  WiFi.scanDelete();
  if (gefunden) {
    liveZuletztGesehen = millis();
    liveMin = min(liveMin, liveRssi);
    liveMax = max(liveMax, liveRssi);
    if (ton) M5.Speaker.tone(map(constrain(liveRssi, -95, -35), -95, -35, 300, 3000), 25);
  }
  liveGefunden = gefunden || millis() - liveZuletztGesehen < 3000;
}

void verfolgenZeichnen() {
  auto &g = zeichenflaeche();
  const Netz &n = netze[auswahl];
  g.startWrite();
  g.fillScreen(TFT_BLACK);
  kopf(g, ton ? "Verfolgen  Ton an" : "Verfolgen");

  g.setFont(&fonts::Font2);
  g.setTextDatum(top_left);
  g.setTextColor(TFT_WHITE, TFT_BLACK);
  g.drawString(gekuerzt(g, n.ssid, 232), 4, 13);

  char z[48];
  g.setFont(&fonts::Font0);
  g.setTextColor(TFT_DARKGREY, TFT_BLACK);
  snprintf(z, sizeof(z), "%02X:%02X:%02X:%02X:%02X:%02X  K%d",
           n.bssid[0], n.bssid[1], n.bssid[2], n.bssid[3], n.bssid[4], n.bssid[5], n.kanal);
  g.drawString(z, 4, 31);
  g.setTextColor(n.verschl == WIFI_AUTH_OPEN || n.verschl == WIFI_AUTH_WEP ? 0xFC00 : TFT_DARKGREY, TFT_BLACK);
  g.drawString(verschlText(n.verschl), 4, 41);

  // große Zahl
  uint16_t f = liveGefunden ? signalFarbe(liveRssi) : TFT_DARKGREY;
  g.setFont(&fonts::Font7);
  g.setTextDatum(middle_left);
  g.setTextColor(f, TFT_BLACK);
  g.drawString(String(liveRssi), 4, 78);
  int zahlBreite = g.textWidth(String(liveRssi));
  g.setFont(&fonts::Font2);
  g.drawString("dBm", 4 + zahlBreite + 6, 90);
  g.setFont(&fonts::Font0);
  g.setTextColor(TFT_DARKGREY, TFT_BLACK);
  g.setTextDatum(top_right);
  g.drawString("max " + String(liveMax), 236, 56);
  g.drawString("min " + String(liveMin), 236, 68);
  if (!liveGefunden) { g.setTextColor(TFT_RED, TFT_BLACK); g.drawString("weg", 236, 84); }

  // Balken über die ganze Breite
  int w = liveGefunden ? constrain(map(liveRssi, -95, -35, 0, 232), 0, 232) : 0;
  g.drawRect(3, 106, 234, 10, TFT_DARKGREY);
  g.fillRect(4, 107, w, 8, f);

  fuss(g, ton ? "B:Ton aus  A:Liste  Power:Menue" : "B:Ton an  A:Liste  Power:Menue");
  g.endWrite();
  anzeigen();
}

// ---------- Aufräumen ----------
void beenden() {
  WiFi.scanDelete();
  WiFi.mode(WIFI_OFF);
  M5.Speaker.stop();
  M5.Speaker.end();
  if (bildOk) { bild.deleteSprite(); bildOk = false; }
}

}  // namespace

void scannerStart() {
  auto &d = M5.Display;
  d.setRotation(1);
  bild.setColorDepth(16);
  bildOk = bild.createSprite(240, 135) != nullptr;  // flimmerfrei, sonst direkt
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  M5.Speaker.begin();
  M5.Speaker.setVolume(80);
  ansicht = LISTE;
  anzahl = 0;
  oben = 0;
  auswahl = 0;
  hatAuswahl = false;
  letzterScan = 0;
  letzteTaste = millis();
  scanStarten();
  neuZeichnen = true;
}

bool scannerLoop() {
  if (zurueckGedrueckt()) { beenden(); return false; }

  if (M5.BtnA.isPressed() || M5.BtnB.isPressed()) letzteTaste = millis();
  if (millis() - letzteTaste > AUS_NACH_MS) { beenden(); return false; }

  // ---- Scan-Ergebnisse ----
  if (scanLaeuft) {
    int n = WiFi.scanComplete();
    if (n >= 0 || n == WIFI_SCAN_FAILED) {
      scanLaeuft = false;
      if (ansicht == VERFOLGEN) {
        verfolgenAuswerten(n < 0 ? 0 : n);
      } else {
        if (n >= 0) scanAuswerten(n); else WiFi.scanDelete();
        letzterScan = millis();
      }
      neuZeichnen = true;
    }
  } else if (ansicht == VERFOLGEN) {
    static uint32_t letzteMessung = 0;
    if (millis() - letzteMessung > 250) { letzteMessung = millis(); verfolgenScan(); }
  } else if (millis() - letzterScan > SCAN_ABSTAND_MS) {
    scanStarten();
    neuZeichnen = true;  // Punkt "Scan läuft"
  }

  // ---- Tasten ----
  switch (ansicht) {
    case LISTE:
      if (M5.BtnB.wasClicked() && anzahl) {
        auswahl = (auswahl + 1) % anzahl;
        if (auswahl == 0) oben = 0;
        if (auswahl >= oben + ZEILEN) oben = auswahl - ZEILEN + 1;
        auswahlMerken();
        neuZeichnen = true;
      }
      if (M5.BtnB.wasHold()) { ansicht = KANAELE; neuZeichnen = true; }
      if (M5.BtnA.wasClicked() && anzahl) {
        if (scanLaeuft) {  // laufenden Suchlauf erst abschließen (max. ca. 2 s)
          int n;
          while ((n = WiFi.scanComplete()) == WIFI_SCAN_RUNNING) delay(10);
          scanLaeuft = false;
          if (n >= 0) scanAuswerten(n); else WiFi.scanDelete();
          letzterScan = millis();
        }
        if (anzahl) verfolgenStarten();
        neuZeichnen = true;
      }
      break;
    case KANAELE:
      if (M5.BtnA.wasClicked() || M5.BtnB.wasClicked()) { ansicht = LISTE; neuZeichnen = true; }
      break;
    case VERFOLGEN:
      if (M5.BtnB.wasClicked()) { ton = !ton; neuZeichnen = true; }
      if (M5.BtnA.wasClicked()) {
        ansicht = LISTE;
        if (scanLaeuft) { while (WiFi.scanComplete() == WIFI_SCAN_RUNNING) delay(10); WiFi.scanDelete(); scanLaeuft = false; }
        letzterScan = 0;  // gleich neu scannen
        neuZeichnen = true;
      }
      break;
  }

  // Akku alle 30 s auffrischen
  static uint32_t letzteAnzeige = 0;
  if (millis() - letzteAnzeige > 30000) neuZeichnen = true;

  if (neuZeichnen) {
    neuZeichnen = false;
    letzteAnzeige = millis();
    if (ansicht == LISTE) listeZeichnen();
    else if (ansicht == KANAELE) kanaeleZeichnen();
    else verfolgenZeichnen();
  }
  delay(5);
  return true;
}
