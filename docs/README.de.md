# Audio Splitter

Spielt deinen PC-Sound **gleichzeitig auf mehreren Geräten** ab – z.B. Lautsprecher, Kopfhörer und
Bluetooth-Earbuds auf einmal. Läuft im Hintergrund (Symbol neben der Uhr) und startet auf Wunsch mit Windows.

## So funktioniert's

```
Programme ──► Windows-Standardausgabe = "Hi-Fi Cable Input"
                         │  (virtuelles Kabel)
                         ▼
              "Hi-Fi Cable Output" ──► Audio Splitter ──┬──► Kopfhörer
                                                        ├──► Lautsprecher
                                                        └──► Monitor ...
```

1. Ein zweites virtuelles Kabel installieren, z.B. das kostenlose
   [VB-Audio Hi-Fi Cable](https://vb-audio.com/Cable/) – dein normales VB-CABLE bleibt für Vocal Chain/Discord.
2. Windows-Sound: **Hi-Fi Cable Input** als Standard-Wiedergabegerät festlegen.
3. **Hi-Fi Cable Input** (Wiedergabe) und **Hi-Fi Cable Output** (Aufnahme) auf dieselbe Abtastrate stellen,
   am besten 48 kHz (Eigenschaften → Erweitert). Hi-Fi Cable rechnet nicht selbst um; der Audio Splitter weist
   darauf hin, wenn die beiden Raten nicht passen.
4. Im Audio Splitter **Hi-Fi Cable Output** als Quelle wählen (wird beim ersten Start vorgeschlagen) und unten
   die Geräte einschalten.

Pro Gerät gibt es Lautstärke, Stumm und **Versatz**: damit lässt sich ein Gerät gezielt verzögern, z.B. die
Lautsprecher an Bluetooth-Kopfhörer angleichen, die von sich aus 150–250 ms später spielen.

## Technik

- Jedes Gerät läuft mit eigenem Takt (WASAPI, gemeinsamer Modus – andere Programme können die Geräte weiter nutzen).
- Zwischen Quelle und jedem Ausgang sitzt ein Puffer mit **Taktausgleich**: Füllstand messen, Resampling-Verhältnis
  minimal nachregeln (PI-Regler, typisch < 50 ppm). Kein Auseinanderlaufen über Stunden, keine Knackser.
  Unterschiedliche Abtastraten (44,1/48/96 kHz) werden dabei mit umgerechnet.
- Zusätzliche Latenz: ca. 25 ms (Puffer) plus die Latenz des jeweiligen Geräts.
- Geräte, die verschwinden (Bluetooth aus, USB ab), werden automatisch wieder geöffnet, sobald sie zurück sind.
- Ausgabe auf das eigene Kabel der Quelle wird gesperrt (wäre eine Rückkopplung).

## Bedienung

- **X** schließt das Fenster, der Splitter läuft weiter (abschaltbar). Beenden: Rechtsklick aufs Symbol → Beenden.
- **Mit Windows starten**: Eintrag unter `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`, startet mit
  `--background` unsichtbar.
- `"Audio Splitter.exe" --quit` beendet eine laufende Instanz sauber.
- Einstellungen: `%APPDATA%\AudioSplitter\AudioSplitter.settings`, Log daneben.

## Installation und Updates

Über die **Faderhaus-App** (Release-Datei `AudioSplitter.exe` im öffentlichen Repo
[Faderhaus-vst/audio-splitter](https://github.com/Faderhaus-vst/audio-splitter)). Neue Version veröffentlichen:

```bash
.\release.ps1 1.0.1 "What is new" "Was ist neu"
```

Gebaut wird lokal: Release-Build, vorher der Taktausgleich-Test (3 simulierte Stunden je Szenario) und die übrigen Tests,
dann das Release mit `AudioSplitter.exe`.

## Sprache / Language

Englisch und Deutsch. Standard wie in der Faderhaus-App: **folgt Windows** (deutsches Windows → Deutsch, sonst Englisch).
Unten im Fenster (Auswahl „Sprache“) lässt sich fest **English** oder **Deutsch** wählen; der Wechsel gilt sofort, ohne Neustart.
Gespeichert wird die Wahl in der gemeinsamen Datei `%APPDATA%\Faderhaus\settings.json` (Schlüssel `appLanguage`) –
sie gilt damit auch für Vocal Chain. Eine Datei aus dem früheren Ordner wird beim ersten Start einmal übernommen.
Texte stehen im Quelltext als `L ("Deutsch", "English")` (`Source/Lang.h`). Prüfung „keine fehlende Übersetzung“:
`build\AudioSplitterI18nTest_artefacts\Release\AudioSplitterI18nTest.exe` (auch im Release-Workflow).
Für Bilder/Tests: `--syslang de|en` (tut so, als wäre Windows so eingestellt) und `--lang system|en|de` (nur dieser Start).

## Selbst bauen

```bash
git clone --recurse-submodules https://github.com/Faderhaus-vst/audio-splitter.git
```

```bash
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
```

```bash
cmake --build build --config Release
```

Tests:

- `DriftTest.exe [Stunden]` – simuliert Quelle und Ausgang mit verschiedenen Takten/Raten/Blockgrößen.
- `"Audio Splitter.exe" --selftest --out <ordner>` listet die Geräte; mit
  `--source "<Aufnahmegerät>" --outputs "<Gerät1>|<Gerät2>" --seconds 120` läuft es stumm mit echten Geräten und
  protokolliert Füllstand, Korrektur und Aussetzer.
- `AudioSplitterUiLogicTest.exe` – Gerätenamen kürzen, Sync-Abstand (gelb ab mehr als 10 ms), Zahlenformat.
- Zustände ohne echte Geräte: `"Audio Splitter.exe" --state running|error|nosource|starting|outofsync`
  (feste Demo-Geräte, nichts wird geöffnet oder gespeichert); mit `--theme light|dark --lang de|en --snapshot bild.png`
  entsteht ein Bild in 2-facher Größe.
  `--toggle N` drückt die Taste von Gerät N (Umzug zwischen den Bereichen), `--shot-delay ms` wählt den Zeitpunkt des Bildes.

Die Oberfläche folgt dem Design-Handoff „Faderhaus-Apps“ (flach, wie die Faderhaus-App): Tokens in
`Source/ui/FaderhausTheme.h` und `Source/ui/FaderhausApps.h`, Zeichen-Helfer und LookAndFeel in `Source/ui/FhKit.*` und
`Source/ui/FhLookAndFeel.*` (gleiche Dateien wie in Vocal Chain), App-Bausteine in `Source/UiCommon.*`.
Das Fenster ist 600 breit und in der Höhe ziehbar (ab 560); die Geräteliste scrollt.

## Lizenz-Hinweis

Gebaut mit dem JUCE-Framework (AGPLv3 oder kommerzielle JUCE-Lizenz). Audio Splitter selbst steht unter der AGPLv3 (siehe `LICENSE`).
