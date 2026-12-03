// Gemeinsame Schnittstelle der Programme im Startmenü
#pragma once

// Power-Taste (links am Stick) kurz gedrückt -> zurück ins Menü
bool zurueckGedrueckt();

// Infrarot-TV-Fernbedienung (ir.cpp)
void irStart();
bool irLoop();               // false = zurück ins Menü

// Wartungs-WLAN (wartung.cpp)
void wartungStart();
bool wartungLoop();          // false = zurück ins Menü
bool wartungImHintergrund(); // im Menü: true, sobald das Terminal-Programm sich meldet

// WLAN-Scanner (scanner.cpp)
void scannerStart();
bool scannerLoop();          // false = zurück ins Menü
