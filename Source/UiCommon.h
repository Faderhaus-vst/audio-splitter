#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "DesignSystem.h"
#include "Lang.h"   // L ("Deutsch", "English")
#include "ui/FhKit.h"
#include "ui/FhLookAndFeel.h"

/*
    Audio Splitter im Faderhaus-Look (Handoff „Faderhaus-Apps“ von Claude Design, §2 und §4): flach, Pillen ohne
    Rahmen, Karten als Flächen, Schalter statt LED-Tasten, Displays in beiden Modi dunkel.
    Grundlage sind die gemeinsamen Bausteine in Source/ui (FhKit, FhLookAndFeel, Tokens aus FaderhausTheme.h und
    FaderhausApps.h). Hier: Regler, Auswahlfeld mit Zusatz, Geräte-Schalter, Mini-Pegel, Fensterknöpfe.
*/

namespace AM = fh::apps::metrics;
namespace M = fh::faderhausMetrics;

// Eigenschaften, mit denen das LookAndFeel die App-Bausteine erkennt
namespace appProps
{
    inline const juce::Identifier capSlider   { "as-cap" };       // Regler (Spur 4, Griff 16)
    inline const juce::Identifier dimmed      { "as-dimmed" };    // Füllung grau (Gerät aus / wartet)
    inline const juce::Identifier zeroTick    { "as-zero-tick" }; // 0-dB-Strich
    inline const juce::Identifier comboApp    { "as-combo" };     // Auswahlfeld im App-Stil
    inline const juce::Identifier comboSplit  { "as-split" };     // Gerätename: "Name · Treiber"
    inline const juce::Identifier comboExtra  { "as-extra" };     // fester Zusatz statt Treiber ("nicht gefunden")
    inline const juce::Identifier comboError  { "as-error" };     // Ring 1,5 px statusErr
}

//==============================================================================
/** Faderhaus-LookAndFeel + Bausteine von Audio Splitter. */
class AppLookAndFeel : public fh::FhLookAndFeel
{
public:
    AppLookAndFeel();

    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override;

    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown, int, int, int, int, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
};

//==============================================================================
/** Regler (Handoff §2): Spur 4, Füllung primary, Griff 16; die Komponente ist 16 px breiter als die Spur. */
void makeCapSlider (juce::Slider&, bool zeroTick);
inline void setDimmed (juce::Slider& s, bool dim) { s.getProperties().set (appProps::dimmed, dim); s.repaint(); }

/** Auswahlfeld im App-Stil (gefüllt, Radius 9); split = Gerätename als "Name · Treiber". */
void makeAppCombo (juce::ComboBox&, bool split);

//==============================================================================
/** Runder Icon-Knopf ohne Fläche (hover fillSoft); "active" = Fläche fill (z. B. Versatz aufgeklappt). */
class AppIconButton : public juce::Button
{
public:
    AppIconButton (const juce::String& tooltip, const char* svgPath, float iconSize = 18.0f, bool fillWhenOn = true);

    void setIcon (const char* d)           { svg = d; repaint(); }
    void paintButton (juce::Graphics&, bool over, bool down) override;

private:
    const char* svg;
    float iconSize;
    bool fillWhenOn;
};

/** Schalter an/aus eines Geräts (34 × 20, Handoff §2). */
class DeviceSwitch : public juce::ToggleButton
{
public:
    DeviceSwitch();
};

/** Mini-Pegel (12 × 26, Display in beiden Modi dunkel): zwei Balken, leer, wenn das Gerät nicht spielt. */
class MiniMeter : public juce::Component
{
public:
    MiniMeter() { setInterceptsMouseClicks (false, false); }

    void setActive (bool);
    void setLevels (float left, float right, double dt);
    void paint (juce::Graphics&) override;

private:
    bool active = false;
    std::array<float, 2> level {};
};

/** Fensterknopf (Minimieren / Schließen), 40 × 32, oben rechts. */
class WindowButton : public juce::Button
{
public:
    explicit WindowButton (bool isClose);
    void paintButton (juce::Graphics&, bool over, bool down) override;

private:
    bool close;
};

//==============================================================================
// Symbole aus dem Entwurf (viewBox 20, Strich 1,5)
namespace appIcons
{
    inline constexpr const char* speaker    = "M3.5 8h3l4-3.5v11l-4-3.5h-3z M13.5 7.5a3.5 3.5 0 0 1 0 5 M15.5 5.5a6.3 6.3 0 0 1 0 9";
    inline constexpr const char* speakerOff = "M3.5 8h3l4-3.5v11l-4-3.5h-3z M13.5 7.5l4.5 5 M18 7.5l-4.5 5";
    inline constexpr const char* chevronDown = "M5 7.5l5 5 5-5";
    inline constexpr const char* chevronUp   = "M5 12.5l5-5 5 5";
    inline constexpr const char* info       = "M10 2.5a7.5 7.5 0 1 0 0 15 7.5 7.5 0 0 0 0-15z M10 9v5 M10 6.2v.1";
    inline constexpr const char* retry      = "M16 10a6 6 0 1 1-1.76-4.24 M16.2 3.2v3.2H13";
    inline constexpr const char* external   = "M11.5 3.5h5v5 M16.5 3.5L9.5 10.5 M14.5 11.5v4a1 1 0 0 1-1 1h-9a1 1 0 0 1-1-1v-9a1 1 0 0 1 1-1h4";
    inline constexpr const char* check      = "M4.5 10.5l3.5 3.5 7.5-8";
}

//==============================================================================
/** Segment (wie in der Faderhaus-App): Spur fill, gewählt segSelected, Text textTitle 500 / gewählt 600. Höhe 30 im Fuß. */
class Segment : public juce::Component
{
public:
    Segment();

    void setOptions (const juce::StringArray&);
    void setSelected (int index, juce::NotificationType = juce::dontSendNotification);
    int getSelected() const noexcept { return selected; }
    int idealWidth() const;

    std::function<void (int)> onChange;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override   { repaint(); }

private:
    juce::Rectangle<float> tabArea (int index) const;
    int tabAt (juce::Point<float>) const;
    float tabWidth (int index) const;

    juce::StringArray options;
    int selected = 0, hover = -1;
};
