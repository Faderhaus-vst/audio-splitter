#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include "SplitterEngine.h"
#include "UiCommon.h"
#include "DeviceText.h"
#include <optional>

/**
    Fenster von Audio Splitter (600 × 720, Höhe ziehbar ab 560; Handoff „Faderhaus-Apps“ §4), von oben nach unten:
    Kopf mit Gesamtstatus · Quelle (Auswahl, Info, Status) · Ausgänge in der Karte (Zeitleiste oder Hinweis,
    Geräte-Zeilen, scrollt) · Fuß (Schalter Autostart und Hintergrund; Darstellung, Sprache, Version).
    Keine Windows-Titelleiste: Minimieren und Schließen zeichnet das Fenster selbst.
*/
class MainComponent : public juce::Component,
                      private juce::ChangeListener,
                      private juce::Timer
{
public:
    MainComponent (SplitterEngine&, juce::PropertiesFile&);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    /** Einstellungen in die Datei schreiben (im Demo-Modus nicht). */
    void saveSettings();

    /** Gespeicherte Quelle und Ausgänge in die Engine laden (vor dem Erzeugen des Fensters). */
    static void loadSettings (SplitterEngine&, juce::PropertiesFile&);

    /** Schalter "Mit Windows starten" an den echten Zustand angleichen. */
    void refreshAutostart();

    /** Nur für Bilder: Versatz einer Zeile aufklappen (Index ab 0). */
    void expandDelayForSnapshot (int rowIndex);
    /** Nur für Bilder/Tests: Taste einer Zeile drücken wie mit der Maus (Index ab 0). */
    void toggleRowForSnapshot (int rowIndex);

    /** Alle Texte in der aktuellen Sprache neu setzen (ohne Neustart). */
    void applyTexts();

    std::function<void()> onLanguageChanged;
    std::function<void (bool)> onAutostartChanged;
    std::function<bool()> isAutostartEnabled;
    std::function<void()> onMinimise, onClose;

private:
    class OutputRow;
    class RowList;
    class SyncBar;
    class SourceHint;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    void refreshSources();
    void refreshOutputs();
    void updateStatus();
    void updateHint();
    void layoutList (bool animate = false);
    void assignRows();
    void moveRow (const juce::String& deviceName);
    void showInfo();
    void paintOverChildren (juce::Graphics&) override;

    juce::Rectangle<int> panelBounds() const;
    void applyLanguage (lang::Mode);

    SplitterEngine& engine;
    juce::PropertiesFile& props;
    juce::TooltipWindow tooltipWindow { this, 600 };

    WindowButton minimiseButton { false }, closeButton { true };

    juce::ComboBox sourceBox;
    AppIconButton infoButton;
    juce::String hintText, hintUrl;   // Rat zur Quelle (im Info-Fenster)

    std::unique_ptr<SyncBar> syncBar;
    std::unique_ptr<SourceHint> sourceHint;
    // Geräteliste: eingeschaltete fest oben, darunter "Aus · N Geräte" und die ausgeschalteten (scrollt)
    juce::OwnedArray<OutputRow> rows;            // alle Zeilen, nach Nummer
    std::unique_ptr<RowList> onList, offList;
    juce::Viewport onViewport, offViewport;
    juce::Rectangle<int> offHeaderArea, syncHintArea, footerRow2;
    juce::String syncHint[3];   // Warnung "nicht synchron": Text vor, fett, nach dem Wort "Versatz"
    juce::StringArray expandedRows;

    // Umzug einer Zeile in den anderen Bereich: Bild der Zeile gleitet zur neuen Stelle
    struct Glide { juce::Image image; juce::Rectangle<float> from, to; double start = 0.0; juce::String name; };
    std::optional<Glide> glide;
    std::unique_ptr<juce::VBlankAttachment> glideFrames;

    juce::ToggleButton autostartToggle, backgroundToggle;
    Segment themeSegment;
    juce::ComboBox languageBox;

    // Statustexte (gezeichnet); spin = Spinner statt Punkt ("startet")
    struct StatusLine { juce::Colour dot; bool hasDot = false; juce::String text; bool spin = false; };
    StatusLine headLine, headSub, sourceStatus, panelStatus;

    juce::StringArray lastSourceNames, lastOutputNames;
    double lastTick = 0.0;
    int slowCounter = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
