#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include "DriftBuffer.h"
#include "Diagnostics.h"

/**
    Nimmt eine Quelle auf (z.B. "Hi-Fi Cable Output", das virtuelle Kabel, auf das Windows ausgibt) und spielt
    sie gleichzeitig auf beliebig vielen Ausgabegeräten ab.

    Jedes Gerät läuft mit eigenem Takt (WASAPI, gemeinsamer Modus - andere Programme können die Geräte weiter
    nutzen). Zwischen Quelle und jedem Ausgang sitzt ein DriftBuffer, der Takt und Abtastrate angleicht.
    Geräte, die verschwinden (Bluetooth aus, USB abgezogen), werden automatisch wieder geöffnet, sobald sie
    zurück sind.

    Alle öffentlichen Funktionen nur vom Message-Thread aufrufen.
*/
class SplitterEngine : public juce::ChangeBroadcaster,
                       private juce::AudioIODeviceType::Listener,
                       private juce::AudioIODeviceCallback,
                       private juce::Timer
{
public:
    struct OutputSettings
    {
        juce::String name;
        bool enabled = false;
        float gainDb = 0.0f;
        bool muted = false;
        double delayMs = 0.0;
    };

    enum class State { off, missing, starting, running, failed };

    struct OutputStatus
    {
        State state = State::off;
        juce::String error;
        double sampleRate = 0.0;
        int blockSize = 0;
        double latencyMs = 0.0, targetMs = 0.0, ppm = 0.0;   // latencyMs = Füllstand des Puffers (inkl. Versatz)
        double deviceLatencyMs = 0.0;                          // was Windows/der Treiber nach dem Puffer noch braucht
        int underruns = 0, overruns = 0;

        /** Wie spät das Gerät den Ton der Quelle hörbar macht: Puffer + Versatz + Gerät (für die Sync-Leiste). */
        double totalLatencyMs() const { return latencyMs + deviceLatencyMs; }
    };

    /** Szenen für Bilder und Tests ohne echte Geräte (--state ...): die Engine öffnet dann nichts. */
    enum class DemoScene { none, running, deviceError, noSource, starting, outOfSync };

    SplitterEngine();
    ~SplitterEngine() override;

    /** Alle Geräte schließen (vor dem Beenden). */
    void shutdown();

    //==============================================================================
    juce::StringArray getSourceNames() const;   // Aufnahmegeräte
    juce::StringArray getOutputNames() const;   // Wiedergabegeräte

    void setSource (const juce::String& name);
    juce::String getSource() const              { return sourceName; }
    State getSourceState() const                { return sourceState; }
    juce::String getSourceError() const         { return sourceError; }
    double getSourceRate() const                { return sourceRate; }

    /** Pegel der Quelle seit dem letzten Aufruf (linear). */
    float getAndResetSourcePeak (int channel);

    //==============================================================================
    /** Einstellungen aller bekannten Ausgänge (auch gerade nicht angeschlossener). */
    std::vector<OutputSettings> getOutputSettings() const;
    void setOutputSettings (const std::vector<OutputSettings>&);

    void setOutputEnabled (const juce::String& name, bool);
    void setOutputGainDb (const juce::String& name, float);
    void setOutputMuted (const juce::String& name, bool);
    void setOutputDelayMs (const juce::String& name, double);

    OutputStatus getOutputStatus (const juce::String& name) const;
    float getAndResetOutputPeak (const juce::String& name);
    /** Pegel links/rechts seit dem letzten Aufruf (linear). */
    std::pair<float, float> getAndResetOutputPeaks (const juce::String& name);

    /** Gerät mit Fehler sofort neu öffnen ("Erneut versuchen"), statt auf den nächsten Versuch zu warten. */
    void retryOutput (const juce::String& name);
    /** Quelle neu öffnen ("Erneut versuchen" bei gestörter Quelle). */
    void retrySource();

    /** Das Wiedergabegerät, das zur gewählten Quelle gehört (z.B. "Hi-Fi Cable Input" zu
        "Hi-Fi Cable Output"). Darauf auszugeben würde eine Rückkopplung ergeben. */
    bool isSourceLoopback (const juce::String& outputName) const;

    /** Vorschlag für die Quelle beim ersten Start: ein virtuelles Kabel, aber nicht das normale VB-CABLE
        (das nutzt Vocal Chain für Discord). */
    static juce::String suggestSource (const juce::StringArray& sourceNames);

    static bool looksLikeVirtualCable (const juce::String& name);

    //==============================================================================
    /** Nur für den Selbsttest: alle Ausgänge stumm halten, egal was eingestellt ist. */
    void setForceSilentForTest (bool b) { forceSilent.store (b); }

    /** Nur für Bilder/Tests: feste Geräte und Zustände statt echter Geräte (schließt alles Echte). */
    void startDemo (DemoScene);
    bool isDemo() const { return demo != nullptr; }

    /** Fehlersuche: Quelle und alle laufenden Ausgänge für 'seconds' aufzeichnen. */
    void startDiagnostics (double seconds);
    bool isDiagnosticsDone() const;
    /** Auswertung (Aussetzer/Knackser je Signal) und WAV-Dateien in dir. */
    juce::String finishDiagnostics (const juce::File& dir);

private:
    class Output;

    void audioDeviceListChanged() override;
    void timerCallback() override;

    void audioDeviceIOCallbackWithContext (const float* const* input, int numIn, float* const* output, int numOut,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceError (const juce::String& message) override;

    void openSource();
    void closeSource();
    void maintainDevices();
    Output* find (const juce::String& name) const;
    Output& findOrCreate (const juce::String& name);

    std::unique_ptr<juce::AudioIODeviceType> deviceType;

    juce::String sourceName;
    std::unique_ptr<juce::AudioIODevice> sourceDevice;
    State sourceState = State::off;
    juce::String sourceError;
    double sourceRate = 0.0;
    std::atomic<bool> sourceFailed { false };
    std::array<std::atomic<float>, 2> sourcePeak {};
    TapRecorder sourceTap;

    // Ausgänge: die Liste ändert sich nur unter outputLock; der Audio-Thread der Quelle liest sie unter derselben Sperre
    std::vector<std::unique_ptr<Output>> outputs;
    juce::CriticalSection outputLock;

    std::atomic<bool> forceSilent { false };

    struct Demo;
    std::unique_ptr<Demo> demo;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SplitterEngine)
};
