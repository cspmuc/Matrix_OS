Architektur & Entwickler-Richtlinien
Diese Datei gibt den Kontext für den KI Prompt und sind immer strikt zu befolgen.

Hardware:
Wir entwickeln Software für einen ESP Controller mit der Arduino IDE.
Es ist ein MatrixPortal S3 mit einem ESP32-S3. Flash Size 8MB. PSRAM 2MB.
Partition Scheme "TinyUF2 8MB (2MB APP, 3,7MB FATFS)" (genutzt mit LittleFS)
Board "Adafruit MatrixPortal ESP32-S3"
Wir verwenden OTA Updates.
Angeschlossen sind zwei 64x64 HUB75 LED Matrix Displays, durchgeschleift, querformat 128x64.
Wir nutzen zur Ansteuerung die Lib `ESP32-HUB75-MatrixPanel-I2S-DMA.h` mit `mxconfig.double_buff = false` (DMA-Ausgabe aus dem SRAM). Das eigentliche Rendering erfolgt in einem eigenen Backbuffer `PSRAMCanvas16` im PSRAM (`DisplayManager.h`) und wird bei `display.show()` per `dma->drawRGBBitmap()` übertragen.

Das System nennen wir MatrixOS. Es ist ein schickes Infodisplay. Die Daten werden hauptsächlich über HomeAssistant per MQTT zugespielt.

Wegen der begrenzten Embedded-Ressourcen muss Speicher gespart werden und auch die verfügbare CPU-Leistung ist begrenzt.
Alles, was nicht zwingend im knappen internen SRAM (Heap) liegen muss, soll im PSRAM liegen, wenn die Performance es zulässt (z. B. `PSRAMCanvas16`, `SpiRamJsonDocument`, Icon-/Animations-Pixelpuffer, QR-Matrix sowie schwere Decoder wie `PNGdec` und `AnimatedGIF` per Placement-New). Libs, die kurzfristig SRAM benötigen (wie SSL/WLAN) oder deren Speicher wir nicht beeinflussen können, sollen lauffähig bleiben und keinen OOM erzeugen.
* **String-Verkettung & SSO-Grenze:** Vermeide dynamische `String`-Verkettungen (`String a = b + c;`) in Render-Loops und Callbacks. Auf ESP32 landen `String`-Objekte ab 15 Zeichen direkt auf dem internen SRAM-Heap und fragmentieren diesen. Nutze `const String&`, `const char*`/`strcmp`, Stack-Puffer (`snprintf`) oder vorformatierte, mit `reserve()` angelegte Member-Strings.
* **JSON-Puffer:** Dimensioniere `SpiRamJsonDocument`-Puffer für Dateien (z. B. `catalog.json`, `config.json`) dynamisch anhand der Dateigröße im PSRAM und prüfe jede `heap_caps_malloc()`-Allokation auf `nullptr`.
* **Flash für Konstanten:** Statische Daten (z. B. HTML-Seiten, Tabellen) sollten mit `PROGMEM` / `F()` im Flash liegen, wenn möglich.
* **Bedarfsorientiertes Rendering:** Das Display darf nur dann neu gezeichnet werden, wenn es auch notwendig ist. Die Notwendigkeit für eine Aktualisierung kann sich dynamisch ändern (z. B. animiertes Icon, Echtzeitdaten per MQTT, aktiver Spielzustand). Apps und Overlays müssen immer wissen, wann ein Refresh notwendig ist. Vermeide unnötige 100-FPS-Dauerschleifen (insbesondere im Standby, bei statischen Apps oder langsamen Animationen).

Das System soll nicht blockierend sein. Auf Multithreading auf unserer User-Code-Basis verzichten wir, weil das aus Erfahrung noch mehr Probleme macht. Tasks mit längerer Rechenzeit dürfen Hintergrundtasks wie das System, WLAN, Netzwerk etc. nicht in Schwierigkeiten bringen.

Bestandteile wie Webserver (`WebManager.h`), MQTT und OTA (`NetworkManager.h`) laufen im Hintergrund und sind erreichbar.
* **OTA & mDNS:** `ArduinoOTA.begin()` startet den mDNS-Responder bereits intern (`setMdnsEnabled(true)`). Rufe kein zusätzliches `MDNS.begin()` auf, sondern ergänze nur `MDNS.addService("http", "tcp", 80)`. Bei WLAN-Verlust müssen `ArduinoOTA.end()` und `MDNS.end()` sauber ausgeführt werden, damit der OTA-Port nach einem Reconnect wieder sichtbar wird.

Wir nutzen **LittleFS** zur Speicherung der Konfigurationen (`/config.json`, `/catalog.json`) und Daten wie Icons (`/icons`, `/iconsan`).

* **RichText Engine:** DAS GESAMTE Text-Rendering sollte die `RichText` Engine verwenden.
  * Programmiere Layout-Koordinaten niemals hart (hardcoded), wenn `richText.drawCentered` oder `richText.getTextWidth` diese dynamisch berechnen können.
* **Nicht-blockierendes `draw()`:** Apps werden extrem schnell aufgerufen (bis zu 100fps über `frameDelay = 10 ms` in `Matrix_OS.ino`). Die `draw()`-Funktion DARF KEIN `delay()` enthalten.
* **State Machines (Zustandsmaschinen) & Early Exits:**
  * Nutze die `needsRedraw`-Logik. Wenn sich optisch nichts verändert hat, gib sofort `return false;` zurück, um CPU-Zyklen und PSRAM-Buslast zu sparen.
  * Verwende `millis()` überlaufsicher per Differenz (`if (now - stateTimer >= 1000UL)`) für Timer und Animationen.
* **Z-Index:** Achte auf die richtige Zeichenreihenfolge. Zeichne zuerst Hintergründe, dann den Mittelgrund (Gitter/Netze), dann dynamische Vordergrundobjekte (Bälle/Spieler) und als Letztes Overlays (RichText).

## 4. Anweisungen für den KI-Assistenten
Wenn du (die KI) Code für dieses Projekt änderst oder generierst, MUSST du dich strikt an folgende Regeln halten:
1. **Kein Raten:** Basiere alle Änderungen AUSSCHLIESSLICH auf den letzten bereitgestellten Code-Dateien. Es kann auch sein, dass ich selbst Änderungen im Code durchführe die du noch nicht kennst und das muss zwingend beachtet werden. Erfinde keine externen Abhängigkeiten und gehe nicht von Standard-Arduino-Gewohnheiten aus, wenn diese die obige Speicherarchitektur verletzen.
2. **Komplette Dateien:** Wenn du Code-Korrekturen lieferst, gib die GESAMTE Datei komplett und bereit zum Copy & Paste zurück. Verwende keine Platzhalter wie `// ... restlicher Code`.
3. **Erst erklären:** Erkläre immer zuerst den spezifischen technischen Grund für eine Änderung (mit Bezug auf den ESP32-Speicher, die State Machine oder die UI-Logik), bevor du den Code ausgibst.
4. **Schritt für Schritt:** Refaktoriere nicht das gesamte Projekt auf einmal. Konzentriere dich nur auf die spezifische Datei oder App, die der Benutzer angefragt hat. Entferne nicht einfach etwas, was mit der aktuellen Änderung nicht zusammenhängt.

Das System besteht aus mehreren Apps. Daten sollen im Hintergrund empfangen werden, damit sie bei Anzeige der App aktuell sind.

## 5. Leitfaden: Eine neue App erstellen (Checkliste)

Wenn eine neue App zum Matrix OS hinzugefügt wird, müssen folgende Architektur-Schritte strikt eingehalten werden:

### 5.1. Die App-Klasse erstellen (`NeueApp.h`)
Erstelle eine neue Header-Datei, die von der Basisklasse `App` erbt. Sie muss mindestens diese vier Methoden überschreiben:
* `onActive()`: Wird exakt einmal aufgerufen, wenn die App in den Vordergrund wechselt. Hier werden Variablen zurückgesetzt, Timer gestartet oder Animationen neu gemischt.
* `isReadyToSwitch(float durationMultiplier)`: Für den Auto-Modus. Gibt `true` zurück, wenn die App fertig ist (z. B. nach Ablauf einer konfigurierten Zeit oder eines Seitenzyklus). Gibt dauerhaft `false` zurück, wenn die App im Auto-Modus nicht automatisch weggewechselt werden darf (z. B. Spiele wie `PongApp`).
* `draw(DisplayManager& display, bool force)`: Die eigentliche Zeichen-Logik. Wird in der Hauptschleife ständig aufgerufen und gibt `true` zurück, wenn tatsächlich neu gezeichnet wurde (sonst `false`).
* `getPriority()`: Gibt die Systempriorität der App zurück. **Niedrigere Zahlen bedeuten höhere Priorität**: `1` = Hoch/Alarm (verkürzt andere Apps im Auto-Modus auf 40 %), `2` = Mittel (60 %), `3` = Normal/Standard (100 %). Apps wie `PongApp` geben `10` zurück, damit sie den Prioritäts-Scanner im Auto-Modus nicht beeinflussen.

### 5.2. MQTT-Integration (Steuerung & Status-Rückmeldung)
* **Daten & Befehle empfangen:** Alle MQTT-Nachrichten unter `matrix/cmd/#` und `matrix/data/#` laufen zentral in `NetworkManager.h` (`handleMqttMessage`) auf. Topic-Vergleiche erfolgen per `strcmp` ohne temporäre `String`-Allokationen. Wenn die neue App Daten benötigt, stelle eine öffentliche Update-Methode bereit (z. B. `void updateData(JsonDocument* doc)`) und rufe sie in `NetworkManager.h` auf.
* **Status melden:** `NetworkManager::publishState()` meldet automatisch den aktuellen Zustand zurück an:
  * `matrix/status` (`ON` / `OFF`)
  * `matrix/status/brightness` (`0..255`)
  * `matrix/status/app` (z. B. `wordclock`, `sensors`, `weather`, `pong`, `auto`, `off`)
  Neue Apps müssen in `publishState()` und im `matrix/cmd/app`-Handler in `NetworkManager.h` eingetragen werden.

### 5.3. App im System registrieren (`Matrix_OS.ino` & `config.h`)
Die Klasse muss dem Hauptsystem an exakt fünf Stellen bekannt gemacht werden:
1. **Include:** `#include "NeueApp.h"` im Kopfbereich von `Matrix_OS.ino` hinzufügen.
2. **Globale Instanz:** Ein globales App-Objekt anlegen (z. B. `NeueApp appNeue;`).
3. **AppMode Enum (`config.h`):** Einen neuen Identifikator für die App vergeben (z. B. `NEUEAPP`).
4. **Hilfsfunktionen (`Matrix_OS.ino`):** Die App in die Lambda-Funktionen `getAppModeByName` und `getAppInstance` eintragen (sowie in `NetworkManager.h` für MQTT-Umschaltung & Status-Publish).
5. **Render-Loop (`Matrix_OS.ino`):** Im `draw`-Block der Hauptschleife (`switch(displayedApp)`) den Aufruf hinzufügen: `case NEUEAPP: screenUpdated = appNeue.draw(display, forceRedraw); break;`.

Die Logik, wie Apps sich untereinander verhalten, ganz einfach an der `WordClockApp.h`, `SensorApp.h` und `WeatherApp.h` abschauen.