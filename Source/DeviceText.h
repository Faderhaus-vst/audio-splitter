#pragma once

#include <juce_core/juce_core.h>
#include "Lang.h"
#include <vector>

/**
    Reine Text- und Rechenhelfer der Oberfläche (ohne GUI, deshalb im Test prüfbar: Tests/UiLogicTest.cpp).

    - splitDeviceName: Windows-Gerätenamen kürzen (HANDOFF.md Abschnitt 4).
    - summariseSync / syncScale: Abstand der Latenzen aller spielenden Geräte für Sync-Leiste und Gesamtstatus.
    - formatRate / formatDb / formatMs: Werte als Text, mit Komma im Deutschen und echtem Minus.
*/
namespace splitter
{
    //==============================================================================
    struct DeviceLabel
    {
        juce::String name;     // Zeile 1, z. B. "VA2407 Series (2)"
        juce::String driver;   // Anfang von Zeile 2, z. B. "NVIDIA High Definition Audio" (leer ohne Klammer)
    };

    /** "VA2407 Series (NVIDIA High Definition Audio) (2)" -> { "VA2407 Series (2)", "NVIDIA High Definition Audio" }.
        1. Eine Zahl in Klammern am Ende bleibt am Namen.
        2. Der Text vor der ersten Klammer ist der Name.
        3. Der Inhalt der ersten Klammer (auch mit Klammern darin, "Realtek(R) Audio") ist der Treiber.
        4. Ohne Klammer bleibt der Name ganz. */
    inline DeviceLabel splitDeviceName (const juce::String& fullName)
    {
        auto s = fullName.trim();
        juce::String suffix;

        // 1. "(2)" am Ende abtrennen - aber nur, wenn davor noch etwas anderes steht
        if (s.endsWithChar (')'))
        {
            const int open = s.lastIndexOfChar ('(');
            const auto inner = s.substring (open + 1, s.length() - 1);

            if (open > 0 && inner.isNotEmpty() && inner.containsOnly ("0123456789"))
            {
                suffix = " (" + inner + ")";
                s = s.substring (0, open).trimEnd();
            }
        }

        const int first = s.indexOfChar ('(');

        if (first < 0)
            return { s + suffix, {} };       // 4. ohne Klammer: ganzer Name

        if (first == 0)
            return { fullName.trim(), {} };  // beginnt mit Klammer: nichts kürzen

        // passende schließende Klammer (Klammern im Treibernamen mitzählen)
        int depth = 0, close = -1;
        for (int i = first; i < s.length(); ++i)
        {
            if (s[i] == '(')
                ++depth;
            else if (s[i] == ')' && --depth == 0)
            {
                close = i;
                break;
            }
        }

        const auto name = s.substring (0, first).trimEnd();
        const auto driver = (close > first ? s.substring (first + 1, close) : s.substring (first + 1)).trim();
        return { name + suffix, driver };
    }

    //==============================================================================
    /** Ab diesem Abstand (ms, gerundet) gelten die Geräte als nicht synchron: Band und Marker gelb. */
    constexpr int syncLimitMs = 10;

    struct SyncSummary
    {
        int count = 0;              // spielende Geräte mit Messwert
        double minMs = 0.0, maxMs = 0.0;
        int spreadMs = 0;           // max - min, gerundet
        bool inSync = true;
    };

    inline SyncSummary summariseSync (const std::vector<double>& latenciesMs)
    {
        SyncSummary s;

        for (auto ms : latenciesMs)
        {
            if (! (ms > 0.0))
                continue;

            s.minMs = s.count == 0 ? ms : juce::jmin (s.minMs, ms);
            s.maxMs = s.count == 0 ? ms : juce::jmax (s.maxMs, ms);
            ++s.count;
        }

        s.spreadMs = juce::roundToInt (s.maxMs - s.minMs);
        s.inSync = s.spreadMs <= syncLimitMs;
        return s;
    }

    /** Skala der Sync-Leiste: 25 bis 55 ms, wächst in 5-ms-Schritten, wenn Werte außerhalb liegen. */
    inline juce::Range<double> syncScale (const SyncSummary& s)
    {
        double lo = 28.0, hi = 52.0;   // Handoff: Zeitleiste 28–52 ms

        // wächst nur, wenn ein Gerät (fast) am Rand liegt, in 5-ms-Schritten
        if (s.count > 0 && s.minMs < lo + 1.0)
            lo = std::floor ((s.minMs - 3.0) / 5.0) * 5.0;
        if (s.count > 0 && s.maxMs > hi - 1.0)
            hi = std::ceil ((s.maxMs + 3.0) / 5.0) * 5.0;

        return { juce::jmax (0.0, lo), hi };
    }

    //==============================================================================
    /** Dezimalzahl mit Komma (Deutsch) bzw. Punkt (Englisch). */
    inline juce::String decimal (double value, int places)
    {
        auto s = juce::String (value, places);
        return lang::isGerman() ? s.replaceCharacter ('.', ',') : s;
    }

    /** 48000 -> "48 kHz", 44100 -> "44,1 kHz" */
    inline juce::String formatRate (double rate)
    {
        if (rate <= 0.0)
            return {};

        const double k = rate / 1000.0;
        return (std::abs (k - std::round (k)) < 0.001 ? juce::String (juce::roundToInt (k)) : decimal (k, 1)) + " kHz";
    }

    /** -4.5 -> "−4,5 dB" (echtes Minus U+2212) */
    inline juce::String formatDb (double db)
    {
        const double r = std::round (db * 10.0) / 10.0;
        const auto text = decimal (std::abs (r), 1);
        return (r < 0.0 ? juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92")) : juce::String()) + text + " dB";
    }

    inline juce::String formatMs (double ms)   { return juce::String (juce::roundToInt (ms)) + " ms"; }

    /** Trenner in Zeile 2 und im Status: " · " */
    inline juce::String sep()                   { return juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")); }
}
