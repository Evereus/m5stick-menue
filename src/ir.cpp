// M5StickC Plus2 – Modul Infrarot-Fernbedienung für Fernseher (Teil von M5StickMenue)
//
// Bedienung:
//   Taste A (vorn, "M5")  kurz  : aktuellen Befehl senden
//   Taste A               lang  : "Alle aus" – Power-Code aller Marken nacheinander
//   Taste B (Seite)       kurz  : nächster Befehl (Power, Lauter, Leiser, ...)
//   Taste B               lang  : nächste Marke
//   Während "Alle aus" bricht Taste B ab.
//   Power-Taste (links)    kurz  : zurück zum Menü
//
// IR-Sender und rote LED liegen beide an GPIO 19 – die LED blinkt beim Senden mit.

#include <M5Unified.h>
#include <IRremoteESP8266.h>
#include <IRsend.h>
#include "module.h"

namespace {

static constexpr uint8_t IR_PIN = 19;
IRsend ir(IR_PIN);

enum Cmd { POWER, VOL_UP, VOL_DOWN, CH_UP, CH_DOWN, MUTE, CMD_COUNT };
static const char* CMD_NAMES[CMD_COUNT] = {"Ein/Aus", "Lauter", "Leiser",
                                           "Kanal +", "Kanal -", "Stumm"};

enum Proto { P_SAMSUNG, P_NEC, P_SONY, P_RC5, P_RC6, P_PANASONIC };

struct Brand {
  const char* name;
  Proto proto;
  uint32_t codes[CMD_COUNT];  // je Befehl ein Code (Bedeutung hängt vom Protokoll ab)
};

// Bekannte Standard-Codes. Bei Philips/Grundig/Vestel sind die RC5/RC6-Werte
// die Befehlsnummern (Adresse 0).
static const Brand BRANDS[] = {
  {"Samsung",   P_SAMSUNG,  {0xE0E040BF, 0xE0E0E01F, 0xE0E0D02F, 0xE0E048B7, 0xE0E008F7, 0xE0E0F00F}},
  {"LG",        P_NEC,      {0x20DF10EF, 0x20DF40BF, 0x20DFC03F, 0x20DF00FF, 0x20DF807F, 0x20DF906F}},
  {"Sony",      P_SONY,     {0xA90, 0x490, 0xC90, 0x090, 0x890, 0x290}},
  {"Philips RC6", P_RC6,    {0x0C, 0x10, 0x11, 0x4C, 0x4D, 0x0D}},
  {"Philips/Grundig RC5", P_RC5, {12, 16, 17, 32, 33, 13}},
  {"Panasonic", P_PANASONIC,{0x0100BCBD, 0x01000405, 0x01008485, 0x01002C2D, 0x0100ACAD, 0x01004C4D}},
  {"Toshiba",   P_NEC,      {0x02FD48B7, 0x02FD58A7, 0x02FD7887, 0x02FDD827, 0x02FDF807, 0x02FD08F7}},
};
static constexpr int BRAND_COUNT = sizeof(BRANDS) / sizeof(BRANDS[0]);

int brandIdx = 0;
int cmdIdx = POWER;
bool rcToggle = false;  // RC5/RC6 erwarten ein wechselndes Toggle-Bit pro Tastendruck

void sendCode(const Brand& b, int cmd) {
  uint32_t c = b.codes[cmd];
  switch (b.proto) {
    case P_SAMSUNG:   ir.sendSAMSUNG(c, 32); break;
    case P_NEC:       ir.sendNEC(c, 32); break;
    case P_SONY:      ir.sendSony(c, 12, 2); break;  // Sony will den Befehl mind. 3x
    case P_RC5: {
      uint64_t d = ir.encodeRC5(0, c);
      if (rcToggle) d = ir.toggleRC5(d);
      ir.sendRC5(d, kRC5Bits, 1);
      break;
    }
    case P_RC6: {
      uint64_t d = ir.encodeRC6(0, c, kRC6Mode0Bits);
      if (rcToggle) d = ir.toggleRC6(d, kRC6Mode0Bits);
      ir.sendRC6(d, kRC6Mode0Bits, 1);
      break;
    }
    case P_PANASONIC: ir.sendPanasonic(0x4004, c); break;
  }
  rcToggle = !rcToggle;
}

void drawScreen(const char* status = nullptr, uint16_t statusColor = TFT_GREEN) {
  auto& d = M5.Display;
  d.fillScreen(TFT_BLACK);
  d.setTextDatum(top_left);

  d.setTextColor(TFT_DARKGREY);
  d.setTextSize(1);
  d.setCursor(4, 4);
  d.printf("TV-Fernbed.  Akku %d%%  Power=Menue", M5.Power.getBatteryLevel());

  d.setTextColor(TFT_CYAN);
  d.setTextSize(2);
  d.setCursor(4, 24);
  d.print(BRANDS[brandIdx].name);

  d.setTextColor(TFT_WHITE);
  d.setTextSize(3);
  d.setCursor(4, 52);
  d.print(CMD_NAMES[cmdIdx]);

  d.setTextSize(1);
  d.setTextColor(TFT_DARKGREY);
  d.setCursor(4, 108);
  d.print("A: senden  A lang: alle aus");
  d.setCursor(4, 120);
  d.print("B: Befehl  B lang: Marke");

  if (status) {
    d.setTextSize(2);
    d.setTextColor(statusColor);
    d.setCursor(4, 84);
    d.print(status);
  }
}

void allOff() {
  for (int round = 0; round < 2; ++round) {  // zwei Durchgänge für mehr Trefferchance
    for (int i = 0; i < BRAND_COUNT; ++i) {
      M5.update();
      if (M5.BtnB.wasPressed()) { drawScreen("Abgebrochen", TFT_ORANGE); return; }
      M5.Display.fillRect(0, 84, 240, 20, TFT_BLACK);
      M5.Display.setTextSize(2);
      M5.Display.setTextColor(TFT_RED);
      M5.Display.setCursor(4, 84);
      M5.Display.printf("Aus: %s", BRANDS[i].name);
      sendCode(BRANDS[i], POWER);
      delay(250);
    }
  }
  drawScreen("Alle gesendet", TFT_RED);
}

}  // namespace

void irStart() {
  M5.Display.setRotation(1);  // quer, 240x135
  static bool irBereit = false;
  if (!irBereit) { ir.begin(); irBereit = true; }
  drawScreen();
}

bool irLoop() {
  if (zurueckGedrueckt()) return false;

  if (M5.BtnA.wasHold()) {
    allOff();
  } else if (M5.BtnA.wasClicked()) {
    sendCode(BRANDS[brandIdx], cmdIdx);
    drawScreen("Gesendet", TFT_GREEN);
  }

  if (M5.BtnB.wasHold()) {
    brandIdx = (brandIdx + 1) % BRAND_COUNT;
    drawScreen();
  } else if (M5.BtnB.wasClicked()) {
    cmdIdx = (cmdIdx + 1) % CMD_COUNT;
    drawScreen();
  }

  // Akkuanzeige gelegentlich auffrischen
  static uint32_t last = 0;
  if (millis() - last > 30000) { last = millis(); drawScreen(); }

  delay(10);
  return true;
}
