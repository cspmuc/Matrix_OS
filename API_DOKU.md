# Matrix OS - System & API Dokumentation

Diese Dokumentation beschreibt die Funktionsweise, Konfiguration und Steuerung der Matrix OS Firmware.

## Inhaltsverzeichnis
1. RichText Engine & Icons
2. Dateisystem & Konfiguration
3. MQTT Schnittstelle
4. Web Interface
5. Ordnerstruktur

---

## 1. RichText Engine & Icons

Das Herzstück der Anzeige ist die RichText Engine. Sie ermöglicht es, formatierten Text, Farben und Icons aus verschiedenen Quellen (Lokal, Schriftart, Internet) zu mischen. Diese Tags funktionieren überall: im Lauftext (Ticker), in Overlays und auf Sensor-Seiten.

### Icon Syntax (Neues System)
Das System nutzt Präfixe, um genau zu steuern, woher ein Icon geladen wird.

| Tag | Typ | Beschreibung | Beispiel |
| :--- | :--- | :--- | :--- |
| `{ti:name}` | Text Icon | Vektor-Icon aus der installierten Schriftart (Monochrom, skalierbar). | `{ti:sun}`, `{ti:wifi}` |
| `{ic:name}` | Icon Sheet | Lädt ein Bitmap-Icon aus einem lokalen Sprite-Sheet (`.bmp` oder `.png`, z. B. `dotto1.bmp`), definiert in `catalog.json`. | `{ic:smile}`, `{ic:ghost}` |
| `{ln:ID}` | Lametric Number | Lädt ein statisches Icon anhand der ID direkt aus der LaMetric Cloud. Wird beim ersten Aufruf heruntergeladen und lokal gespeichert. | `{ln:2356}`, `{ln:627}` |
| `{la:ID}` | Lametric Animiert | Lädt ein animiertes Icon anhand der ID aus der LaMetric Cloud. Sichert das Sprite-Sheet (`.bmp`) und die Frame-Zeiten (`.dly`) lokal. | `{la:37364}` |
| `{lt:name}` | Lametric Tag | Nutzt einen Alias aus der `catalog.json`, der auf eine statische LaMetric ID verweist. | `{lt:wetter}`, `{lt:youtube}` |
| `{an:name}` | Animiertes Icon / Alias | Lädt eine lokale PNG-Animation aus dem `animations`-Block der `catalog.json` oder einen animierten Alias. | `{an:feuer}` |

* **Legacy Support:** Tags ohne Präfix (z. B. `{sun}`) werden standardmäßig als `{ti:sun}` (Text Icon) interpretiert.
* **Layout:** Nach jedem Icon (egal welcher Typ) wird automatisch 1 Pixel Abstand eingefügt.
* **Skalierung:** LaMetric Icons (original 8x8 Pixel) werden automatisch pixel-perfekt auf 16x16 hochskaliert, um zur Schrifthöhe zu passen.
* **Animationen:** Werden animierte Tags (`{la:...}` oder `{an:...}`) in Texten verwendet (z. B. in der `SensorApp` oder `TickerApp`), erkennt das System dies automatisch und schaltet auf ein gedrosseltes Animations-Rendering (20 FPS) um, statt statisch zu bleiben oder das System mit 100 FPS zu belasten.
* **Fehlerbehandlung:** Kann ein Online-Icon nicht geladen werden (z. B. ID falsch oder kein WLAN), wird es auf eine Blacklist gesetzt, um das System nicht durch wiederholte Ladeversuche zu verlangsamen.

### Textformatierung
| Tag | Funktion |
| :--- | :--- |
| `{b}` | Fett (Umschalter an/aus) |
| `{u}` | Unterstrichen (Umschalter an/aus) |

### Farben `{c:WERT}`
Setzt die Textfarbe für alle folgenden Zeichen.

Vordefinierte Namen:
* **Neon:** `pink`, `cyan`, `lime`, `purple`, `orange`, `magenta`
* **Pastell:** `rose`, `sky`, `mint`, `lavender`, `peach`, `lemon`
* **Basis:** `white`, `red`, `green`, `blue`
* **UI:** `highlight` (Orange), `warn` (Rot), `success` (Grün), `info` (Blau), `muted` (Dunkelgrau)
* **Metall:** `gold`, `silver`
* **Temperatur:** `warm`, `cold`

Benutzerdefiniert:
* `{c:#FF00FF}` (Hex-Code für exakte Farben)

---

## 2. Dateisystem & Konfiguration

Die Konfiguration des Systems erfolgt über JSON-Dateien im Flash-Speicher (LittleFS). Die JSON-Puffer werden beim Einlesen dynamisch im PSRAM dimensioniert.

### System-Konfiguration (`config.json`)
Steuert Netzwerk, MQTT, Zeit, Systemeinstellungen und den Auto-Modus. Fehlende Felder fallen automatisch auf sichere Standardwerte aus dem `ConfigManager` zurück.

```json
{
  "network": {
    "hostname": "MatrixOS",
    "wifi_ssid": "DEIN_WLAN",
    "wifi_pass": "DEIN_PASSWORT",
    "use_static_ip": false,
    "static_ip": "192.168.178.222",
    "static_subnet": "255.255.255.0",
    "static_gateway": "192.168.178.1",
    "static_dns": "192.168.178.1"
  },
  "mqtt": {
    "server": "192.168.178.222",
    "port": 1883,
    "user": "",
    "pass": ""
  },
  "time": {
    "ntp_server": "pool.ntp.org",
    "timezone": "CET-1CEST,M3.5.0/02:00:00,M10.5.0/03:00:00"
  },
  "system": {
    "ota_password": "otaflash",
    "startup_brightness": 150,
    "show_debug_overlay": false
  },
  "auto": {
    "enabled": true,
    "wordclock_duration_sec": 20,
    "apps": ["wordclock", "sensors", "weather", "plasma"]
  }
}
```

### Icon Katalog (`catalog.json`)
Die Datei `/catalog.json` steuert die Zuordnung von Namen zu lokalen Sprite-Sheets (`.bmp` oder `.png`), lokalen PNG-Animationen und LaMetric-Aliases. Sie wird bei einem Cache-Miss dynamisch aus dem Flash geparst – Änderungen über den Web-Editor greifen daher sofort.

```json
{
  "sheets": {
    "dotto": {
      "file": "/dotto1.bmp",
      "cols": 16,
      "rows": 64
    }
  },
  "icons": {
    "sun":  { "sheet": "dotto", "index": 0 },
    "rain": { "sheet": "dotto", "index": 15 }
  },
  "animations": {
    "feuer": {
      "file": "/fire_strip.png",
      "frame_width": 16,
      "delay": 100,
      "rotated": false
    }
  },
  "aliases": {
    "wetter": 2356,
    "crypto": 4567,
    "alarm": 1234
  }
}
```

---

## 3. MQTT Schnittstelle

Das Gerät verbindet sich mit dem konfigurierten MQTT Broker und abonniert `matrix/cmd/#` sowie `matrix/data/#`.

### Apps steuern
* **Topic:** `matrix/cmd/app`
* **Payload:** `{"app": "APPNAME"}`
* **Verfügbare Apps:**
  * `wordclock` (Wortuhr mit 5-Minuten-Matrix-Rain-Übergang)
  * `weather` (5-seitiges Wetter-Dashboard: Aktuelles Wetter & lokale Sensoren, stündliche Vorhersage mit Regen-Toggle, 3-Tages-Temperatur, 3-Tages-Regen und 3-Tages-Wind)
  * `sensors` (Dynamisches Daten-Dashboard mit Prioritäten-System)
  * `ticker` (Lauftext Demo)
  * `plasma` (Grafik Demo)
  * `testpattern` (Statischer Pixel- & Farbtest)
  * `pong` (Interaktives 2-Spieler-Pong mit QR-Code-Beitritt und Smartphone-Controller unter `/pong`)
  * `off` (Display aus, System läuft weiter)
  * `auto` (Startet die automatische App-Rotation)

### Helligkeit
* **Topic:** `matrix/cmd/brightness`
* **Payload:** `{"val": 150}` (`0`–`255`)

### Power (Schnellschalter)
* **Topic:** `matrix/cmd/power`
* **Payload:** `ON` oder `OFF` (reiner Text, kein JSON nötig)
* *Hinweis:* Das System merkt sich beim Ausschalten die letzte Helligkeit und stellt diese beim nächsten `ON` wieder her. Ist keine bekannt, wird `startup_brightness` aus der `config.json` genutzt. Bei Helligkeit `0` pausiert das Rendering komplett.

### Overlay Nachricht (Popup)
Zeigt eine Nachricht über der aktuellen App an.
* **Topic:** `matrix/cmd/overlay`
* **Payload:**
```json
{
  "msg": "Hallo {la:37364}",
  "duration": 5,
  "color": "gold",
  "speed": 30,
  "urgent": false
}
```
* *Hinweis:* Reguläre Overlays (`"urgent": false`) werden während eines laufenden `pong`-Spiels unterdrückt. `"urgent": true` leert die Warteschlange und zeigt die Nachricht sofort an.

### Animationen (Vollbild-Effekte)
Zeigt eine Vollbild-Animation über dem abgedunkelten aktuellen Bild an (wird im `pong`-Modus unterdrückt).
* **Topic:** `matrix/cmd/animation`
* **Payload:**
```json
{
  "anim": "ghost_eyes",
  "duration": 3
}
```

### System-Diagnose Overlay (SysInfo)
Blendet temporär das Gesundheits-Overlay am oberen Bildschirmrand ein (Free Heap `H:`, Min Free Heap `M:`, Free PSRAM `P:`, Chip-Temperatur `T:`, WLAN-RSSI `W:` und Uptime).
* **Topic:** `matrix/cmd/sysinfo`
* **Payload (JSON):**
```json
{
  "duration": 300
}
```
* **Payload (Text-Fallback):** Jeder beliebige Nicht-JSON-Text aktiviert das Overlay für 300 Sekunden (5 Minuten).
* **Vorzeitig ausblenden:** `{"duration": 0}` beendet den Timer sofort (sofern `show_debug_overlay` in der `config.json` auf `false` steht).

### Sensor Dashboard & Prioritäten-System
Sendet Daten an die `SensorApp`. Das Display rotiert im Auto-Modus dynamisch durch alle empfangenen Seiten und passt die Anzeigedauer anderer Apps an.
* **Topic:** `matrix/cmd/sensor_page`
* **Payload:**
```json
{
  "id": "raum1",
  "title": "WOHNZIMMER",
  "ttl": 60,
  "priority": 2,
  "items": [
    { "icon": "ti:sun", "text": "22°C", "color": "white" },
    { "icon": "la:37364", "text": "45%", "color": "blue" }
  ]
}
```
* **Layouts:** Das System wählt das Layout automatisch anhand der Anzahl der Items (1 = Einzelansicht, 2 = Liste, 3–4 = 2x2-Grid).
* **Das Prioritäten-System** (niedrigere Zahl = höhere Priorität):
  * **Prio 3 (Normal):** Standard-Priorität für reguläre Apps (wie `weather` oder `wordclock`). Die Sensor-Seite wird regulär (8 Sek.) angezeigt. Laufende passive Apps nutzen ihren normalen Zeit-Multiplikator (`1.0` / 100 %). Punkt-Indikator: Weiß / Dunkelgrau.
  * **Prio 2 (Wichtig):** Die Sensor-Seite wird 50 % länger angezeigt (12 Sek.). Laufende passive Apps im Auto-Modus reduzieren ihre Anzeigedauer auf 60 % (Multiplikator `0.6`). Punkt-Indikator: Gelb.
  * **Prio 1 (Alarm):** Die Sensor-Seite wird 100 % länger angezeigt (16 Sek.). Laufende passive Apps reduzieren ihre Anzeigedauer auf 40 % (Multiplikator `0.4`). Punkt-Indikator: Rot.

### Wetterdaten
Speist die `WeatherApp` mit aktuellem Wetter, lokalen Sensoren, stündlicher Vorhersage und 3-Tages-Vorhersage.
* **Topic:** `matrix/data/weather`
* **Payload:**
```json
{
  "validity": 3600,
  "current": {
    "cond": "partlycloudy",
    "temp": 14.5,
    "precip": 0.0,
    "wind": 12.0,
    "wind_dir": 240,
    "wind_gust": 22.0
  },
  "local": {
    "ltemp": 13.8,
    "humidity": 62.0,
    "pm25": 4.2,
    "voc": 95
  },
  "hourly": [
    { "time_str": "14:00", "cond": "rainy", "temp": 15.0, "precip_prob": 60, "precip": 0.8 },
    { "time_str": "16:00", "cond": "cloudy", "temp": 14.0, "precip_prob": 20, "precip": 0.0 },
    { "time_str": "20:00", "cond": "clear-night", "temp": 10.0, "precip_prob": 0, "precip": 0.0 }
  ],
  "forecasts": [
    { "day": "Mo", "cond": "sunny", "tmin": 8.0, "tmax": 18.0, "precip": 0.0, "precip_prob": 5, "wind": 10.0, "wind_dir": 180, "wind_gust": 18.0 },
    { "day": "Di", "cond": "snowy-rainy", "tmin": 1.0, "tmax": 6.0, "precip": 3.4, "precip_prob": 80, "wind": 18.0, "wind_dir": 290, "wind_gust": 35.0 },
    { "day": "Mi", "cond": "hail", "tmin": 2.0, "tmax": 9.0, "precip": 5.1, "precip_prob": 90, "wind": 25.0, "wind_dir": 270, "wind_gust": 48.0 }
  ]
}
```
* **Gültigkeit (`validity`):** Gültigkeitsdauer der Daten in Sekunden (Standard: `3600`). Nach Ablauf zeigt die App `No Weather!`.
* **Unterstützte Wetterzustände (`cond`):**
  * `sunny`, `clear-day`, `clear-night`
  * `cloudy`, `partlycloudy`, `partlycloudy-night`, `fog`
  * `rainy`, `pouring`, `snowy`, `snowy-rainy`, `hail`
  * `lightning`, `lightning-rainy` (auch `lightning-rain`)
  * `windy` (reine Windlinien), `windy-variant` (helle Wolke mit Windlinien)
  * `exceptional` (Warn-Icon; unbekannte Werte zeigen einen roten Diagnose-Rahmen)

### Status (Rückkanal)
Das System sendet Statusänderungen (retained) an:
* `matrix/status` -> `ON` / `OFF`
* `matrix/status/app` -> Aktueller App-Name (z. B. `auto`, `wordclock`, `pong`)
* `matrix/status/brightness` -> Aktueller Helligkeitswert (`0`–`255`)

---

## 4. Web Interface

Erreichbar unter `http://[IP-ADRESSE]/` oder `http://[HOSTNAME].local/` (mDNS-HTTP-Service wird gemeinsam mit OTA registriert).

* **Dateimanager (`/`):**
  * Anzeige aller Dateien und Ordner inkl. LittleFS-Belegung.
  * Navigation in Unterordner (z. B. `/icons/`).
  * Hochladen von Dateien (z. B. neue `catalog.json` oder `.bmp`/`.png`-Sheets) inkl. Fortschrittsanzeige auf der LED-Matrix.
  * Auto-Cleanup: Fehlgeschlagene oder abgebrochene Uploads werden automatisch wieder gelöscht, um keine korrupten Dateien zu hinterlassen.
  * Löschen von Dateien, Formatieren des LittleFS sowie direkter ESP32-Reboot.
* **Web-Editor (`/editor?file=/PFAD`):**
  * Direktes Bearbeiten und Speichern von Text- und JSON-Dateien (`config.json`, `catalog.json`) im Browser.
  * Sicheres Chunk-Streaming mit HTML-Escaping (schützt `<textarea>` vor Sonderzeichen und verhindert zusätzliche Leerzeilen).
  * Direkter Reboot-Button nach dem Speichern.
* **Pong-Controller (`/pong`):**
  * Mobiloptimierte Touch-Steuerung im Querformat; die QR-Code-URL in der `PongApp` verweist dynamisch auf `http://[hostname].local/pong`.
  * **Einzelspieler-Modus:** Beitritt als `P1 (CYAN)` oder `P2 (MAGENTA)` auf getrennten Smartphones.
  * **Multitouch Split-Screen:** Beide Spieler steuern gleichzeitig auf einem Gerät.
  * Enthält Buttons für `START`, `END GAME` (Punktestand zurücksetzen), `FULL SCR` sowie Touch-Absicherung (`touchcancel` / `blur`), damit Schläger beim Abrutschen nicht hängenbleiben.

---

## 5. Ordnerstruktur

Das Dateisystem (LittleFS) ist wie folgt aufgebaut:

* `/` (Root)
  * `config.json` (System-Einstellungen)
  * `catalog.json` (Zentrale Datenbank für Icon-Mapping, lokale Animationen und Aliases)
  * `dotto1.bmp` / `*.png` (Lokale Icon- und Animations-Sprite-Sheets)
* `/icons/`
  * Automatisch heruntergeladene statische LaMetric Icons.
  * Benennung: `[ID].bmp` (z. B. `2356.bmp`), Format: 32-Bit BMP inkl. Alpha-Kanal.
* `/iconsan/`
  * Heruntergeladene animierte LaMetric Icons.
  * Enthält jeweils eine `.bmp` (Sprite-Sheet) und eine korrespondierende `.dly` (Frame-Timing) Datei.