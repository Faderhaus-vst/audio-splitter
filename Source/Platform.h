#pragma once

#include <juce_core/juce_core.h>

/** Kleine Windows-Helfer, getrennt vom Rest, damit <windows.h> nur hier eingebunden wird. */
namespace Platform
{
    /** Name des Windows-Standard-Wiedergabegeräts (wie in den Soundeinstellungen), leer bei Fehler. */
    juce::String getDefaultOutputName();

    /** Abtastrate, mit der Windows das Gerät im gemeinsamen Modus betreibt (Eigenschaften > Erweitert).
        0, wenn das Gerät nicht gefunden wurde. */
    double getDeviceMixRate (const juce::String& friendlyName, bool isOutput);

    /** Öffnet die klassische Windows-Soundsteuerung (Standardgerät, Abtastrate einstellen). */
    void openSoundControlPanel();

    /** Fenster ohne Titelleiste mit der Maus verschieben (aus mouseDown aufrufen). */
    void startWindowDrag (void* nativeWindowHandle);

    /** Ecken des Fensters rund (Windows 11), wie bei Fenstern mit Titelleiste. */
    void setRoundedCorners (void* nativeWindowHandle);
}
