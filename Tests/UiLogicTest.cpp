// Logik der Oberfläche ohne GUI (Source/DeviceText.h):
//   1. Gerätenamen kürzen wie in HANDOFF.md Abschnitt 4
//   2. Sync-Abstand und Skala der Sync-Leiste (gelb ab mehr als 10 ms)
//   3. Werte als Text (Komma im Deutschen, echtes Minus)
// Exit-Code 0 = grün.

#include "../Source/DeviceText.h"
#include <iostream>

using namespace juce;

namespace
{
    int errors = 0;

    void check (bool ok, const String& what)
    {
        std::cout << (ok ? "[ OK ] " : "FEHLER ") << what.toStdString() << "\n";
        if (! ok)
            ++errors;
    }

    void name (const String& full, const String& expectedName, const String& expectedDriver)
    {
        const auto l = splitter::splitDeviceName (full);
        check (l.name == expectedName && l.driver == expectedDriver,
               "\"" + full + "\" -> \"" + l.name + "\" / \"" + l.driver + "\"");
    }
}

int main()
{
    // 1. Namen
    name ("VA2407 Series (NVIDIA High Definition Audio) (2)", "VA2407 Series (2)", "NVIDIA High Definition Audio");
    name ("VA2407 Series (NVIDIA High Definition Audio)", "VA2407 Series", "NVIDIA High Definition Audio");
    name ("Realtek Digital Output (Realtek(R) Audio)", "Realtek Digital Output", "Realtek(R) Audio");
    name ("Line (AG06/AG03)", "Line", "AG06/AG03");
    name ("Hi-Fi Cable Output (VB-Audio Hi-Fi Cable)", "Hi-Fi Cable Output", "VB-Audio Hi-Fi Cable");
    name ("Kopfhörer", "Kopfhörer", "");
    name ("Speakers (2)", "Speakers (2)", "");
    name ("(2)", "(2)", "");
    name ("  Lautsprecher (USB Audio)  ", "Lautsprecher", "USB Audio");
    name ("Speakers (2- USB Audio Device) (12)", "Speakers (12)", "2- USB Audio Device");

    // 2. Sync
    {
        const auto s = splitter::summariseSync ({ 37.0, 40.0, 40.0, 41.0 });
        check (s.count == 4 && s.spreadMs == 4 && s.inSync, "4 Geräte, 37-41 ms -> 4 ms Abstand, synchron");
        const auto r = splitter::syncScale (s);
        check (r.getStart() == 28.0 && r.getEnd() == 52.0, "Skala bleibt 28-52 ms");
    }
    {
        const auto s = splitter::summariseSync ({ 30.0, 44.0 });
        check (s.spreadMs == 14 && ! s.inSync, "14 ms Abstand -> nicht synchron");
        const auto r = splitter::syncScale (splitter::summariseSync ({ 32.0, 40.0, 46.0 }));
        check (r.getStart() == 28.0 && r.getEnd() == 52.0, "32-46 ms -> Skala bleibt 28-52 ms");
    }
    {
        check (splitter::summariseSync ({ 30.0, 40.0 }).inSync, "genau 10 ms -> noch synchron");
        check (! splitter::summariseSync ({ 30.0, 40.6 }).inSync, "10,6 ms (gerundet 11) -> nicht synchron");
    }
    {
        const auto s = splitter::summariseSync ({ 0.0, 38.0 });
        check (s.count == 1 && s.spreadMs == 0, "Gerät ohne Messwert zählt nicht");
        const auto r = splitter::syncScale (splitter::summariseSync ({ 18.0, 120.0 }));
        check (r.getStart() == 15.0 && r.getEnd() == 125.0, "Skala wächst in 5-ms-Schritten (15-125)");
    }
    check (splitter::summariseSync ({}).count == 0, "keine Geräte -> leer");

    // 3. Werte als Text
    lang::setMode (lang::Mode::german);
    check (splitter::formatRate (44100.0) == "44,1 kHz", "44100 -> 44,1 kHz");
    check (splitter::formatRate (48000.0) == "48 kHz", "48000 -> 48 kHz");
    check (splitter::formatDb (-4.5) == String::fromUTF8 ("\xe2\x88\x92") + "4,5 dB", "-4,5 dB mit echtem Minus");
    check (splitter::formatDb (0.0) == "0,0 dB", "0,0 dB");
    check (splitter::formatDb (-0.04) == "0,0 dB", "-0,04 -> 0,0 dB (kein Minus vor Null)");
    lang::setMode (lang::Mode::english);
    check (splitter::formatRate (44100.0) == "44.1 kHz", "englisch: 44.1 kHz");
    check (splitter::formatDb (-4.5) == String::fromUTF8 ("\xe2\x88\x92") + "4.5 dB", "englisch: -4.5 dB");
    check (splitter::formatMs (12.4) == "12 ms", "12,4 -> 12 ms");

    std::cout << (errors == 0 ? "\nAlles gruen.\n" : "\nFehler: " + std::to_string (errors) + "\n");
    return errors == 0 ? 0 : 1;
}
