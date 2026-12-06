#include "MainComponent.h"
#include "Platform.h"

using namespace juce;
using fh::T;
using fh::sans;
namespace paint = fh::paint;

//==============================================================================
// Maße aus dem Handoff (Faderhaus-Apps, png/audio-splitter, html/audio-splitter.html), Fenster 600 × 720
namespace
{
    constexpr int cardX = 12, cardW = AM::asW - 2 * cardX, cardTop = 141;   // Karte "Ausgänge", Radius 14
    constexpr int rowInset = 16;                              // Zeilen-Inhalt in der Karte (x 28 … 572)
    constexpr int contentX = cardX + rowInset, contentW = cardW - 2 * rowInset;
    constexpr int syncY = 184, syncX = 24, syncW = AM::asW - 2 * syncX;   // Zeitleiste bzw. Hinweis
    constexpr int listGap = 4;                                // Zeitleiste -> erste Zeile
    constexpr int rowH = AM::deviceRowH, delayRowH = 69, sepH = 1;
    constexpr int offHeaderH = 24;                            // "Aus · N Geräte" + Linie

    const String downloadUrl = "https://vb-audio.com/Cable/";

    /** Text mit Statuspunkt (oder Spinner) davor. right = rechtsbündig an area.getRight(). */
    void drawDotText (Graphics& g, const String& text, Rectangle<float> area, const FontOptions& f, Colour ink,
                      bool hasDot, Colour dot, float gap, bool right, bool spin = false)
    {
        if (text.isEmpty())
            return;

        const float mark = spin ? 13.0f : 7.0f;
        const bool marked = hasDot || spin;
        const float w = jmin (fh::textWidth (f, text) + 1.0f, area.getWidth() - (marked ? mark + gap : 0.0f));
        const float x = right ? area.getRight() - w : area.getX() + (marked ? mark + gap : 0.0f);

        if (spin)
            paint::spinner (g, { x - gap - mark * 0.5f, area.getCentreY() }, mark, T().textLabel);
        else if (hasDot)
            paint::statusDot (g, { x - gap - mark * 0.5f, area.getCentreY() }, dot);

        g.setFont (Font (f));
        g.setColour (ink);
        g.drawText (text, Rectangle<float> (x, area.getY(), w, area.getHeight()), Justification::centredLeft, true);
    }

    void makeButton (TextButton& b, bool primary, const char* icon)
    {
        b.getProperties().set (ds::variantProperty, primary ? "primary" : "secondary");
        fh::makeSmall (b);
        if (icon != nullptr)
            fh::setSvgIcon (b, icon);
        b.setMouseCursor (MouseCursor::PointingHandCursor);
    }
}

//==============================================================================
/** Zeitleiste (Handoff §4): Display 54, 28–52 ms, Skala unten, Marken 18 je spielendem Gerät, Band vom frühesten
    zum spätesten Gerät. Geräte näher als eine Markenbreite werden zu einer Marke zusammengefasst ("2 3 4"). */
class MainComponent::SyncBar : public Component,
                               public SettableTooltipClient
{
public:
    struct Marker { int number; double ms; };

    SyncBar() { setInterceptsMouseClicks (true, false); }

    void setMarkers (std::vector<Marker> m, const splitter::SyncSummary& s, const String& message)
    {
        markers = std::move (m);
        summary = s;
        centreText = message;
        String tip;
        for (auto& mk : markers)
            tip << (tip.isEmpty() ? "" : "\n") << mk.number << ": " << splitter::formatMs (mk.ms);
        setTooltip (tip);
        repaint();
    }

    void paint (Graphics& g) override
    {
        const auto& t = T();
        const auto r = getLocalBounds().toFloat();
        paint::display (g, r, 10.0f);

        const auto range = splitter::syncScale (summary);
        // Achse mit Rand (links 77, rechts 44 wie im Entwurf), damit "ms" und die Marken Platz haben
        const auto axis = r.withTrimmedLeft (77.0f).withTrimmedRight (44.0f);
        const auto xOf = [axis, range] (double ms)
        {
            return axis.getX() + (float) ((ms - range.getStart()) / range.getLength()) * axis.getWidth();
        };

        // Skala: Zahlen 12 (placeholderOnWell), Striche 1 × 5 darunter, "ms" rechts
        g.setFont (Font (sans (12.0f, ds::Weight::regular, true)));
        for (double ms = std::ceil (range.getStart() / 5.0) * 5.0; ms <= range.getEnd(); ms += 5.0)
        {
            const float x = std::round (xOf (ms));
            g.setColour (t.placeholderOnWell.withAlpha (0.6f));
            g.fillRect (x, r.getY() + 45.0f, 1.0f, 5.0f);
            g.setColour (t.placeholderOnWell);
            g.drawText (String (roundToInt (ms)), Rectangle<float> (x - 15.0f, r.getY() + 28.0f, 30.0f, 16.0f), Justification::centred);
        }
        g.drawText ("ms", Rectangle<float> (r.getRight() - 10.0f - 30.0f, r.getY() + 28.0f, 30.0f, 16.0f), Justification::centredRight);

        if (centreText.isNotEmpty())
        {
            g.setFont (Font (sans (13.0f)));
            g.setColour (t.placeholderOnWell);
            g.drawText (centreText, r.withHeight (32.0f), Justification::centred, true);
            return;
        }

        if (markers.empty())
            return;

        const auto colour = summary.inSync ? t.statusOk : t.statusUpd;
        const float d = (float) AM::markerD, cy = r.getY() + 16.0f;

        // Gruppen: Geräte näher als eine Markenbreite teilen sich eine Marke (je weiteres Gerät +9 breiter)
        auto sorted = markers;
        std::sort (sorted.begin(), sorted.end(), [] (const Marker& a, const Marker& b) { return a.ms < b.ms; });
        struct Group { std::vector<int> numbers; float x0 = 0, x1 = 0; };
        std::vector<Group> groups;

        const auto groupRect = [&] (const Group& gr)
        {
            const float w = d + (float) AM::markerStep * (float) (gr.numbers.size() - 1) * 2.0f;
            return Rectangle<float> (w, d).withCentre ({ (gr.x0 + gr.x1) * 0.5f, cy });
        };

        for (auto& m : sorted)
        {
            const float x = xOf (m.ms);
            if (! groups.empty() && x - groupRect (groups.back()).getRight() < d * 0.5f)
            {
                groups.back().numbers.push_back (m.number);
                groups.back().x1 = x;
            }
            else
                groups.push_back ({ { m.number }, x, x });
        }

        // Band vom frühesten bis zum spätesten Gerät, Statusfarbe 20 %
        const auto first = groupRect (groups.front()), last = groupRect (groups.back());
        g.setColour (colour.withAlpha (0.20f));
        g.fillRoundedRectangle (Rectangle<float> (first.getX(), first.getY(), last.getRight() - first.getX(), d), d * 0.5f);

        for (auto& gr : groups)
        {
            const auto c = groupRect (gr);
            g.setColour (colour);
            g.fillRoundedRectangle (c, d * 0.5f);
            String label;
            for (auto n : gr.numbers)
                label << (label.isEmpty() ? "" : " ") << n;
            g.setColour (fh::apps::markerInk);
            g.setFont (Font (sans (12.0f, ds::Weight::bold, true)));
            g.drawText (label, c, Justification::centred);
        }
    }

private:
    std::vector<Marker> markers;
    splitter::SyncSummary summary;
    String centreText;
};

//==============================================================================
/** Hinweis über der Liste (Handoff §2/§4): Fehler errBg (kein Ton) bzw. Warnung warnBg (nicht synchron),
    Punkt links, fetter Satz + Text, Knöpfe zur Lösung. */
class MainComponent::SourceHint : public Component
{
public:
    SourceHint()
    {
        addChildComponent (primary);
        addChildComponent (secondary);
        makeButton (primary, true, appIcons::external);
        makeButton (secondary, false, appIcons::speaker);
        primary.onClick = [this] { if (onPrimary) onPrimary(); };
        secondary.onClick = [] { Platform::openSoundControlPanel(); };
    }

    void setContent (paint::Tone t, const String& boldText, const String& bodyText, const String& primaryText, const char* primaryIcon,
                     std::function<void()> action)
    {
        tone = t;
        bold = boldText;
        body = bodyText;
        primary.setButtonText (primaryText);
        primary.setVisible (primaryText.isNotEmpty());
        secondary.setVisible (primaryText.isNotEmpty());
        if (primaryIcon != nullptr)
            fh::setSvgIcon (primary, primaryIcon);
        secondary.setButtonText (L ("Windows-Sound öffnen", "Open Windows Sound"));
        onPrimary = std::move (action);
        resized();
        repaint();
    }

    int getHeightForWidth (int width) const
    {
        return 14 + roundToInt (fh::boldLeadHeight (bold, body, textSize, textWidth ((float) width)))
             + (primary.isVisible() ? 12 + M::ctlSmallH : 0) + 14;
    }

    void paint (Graphics& g) override
    {
        const auto& t = T();
        const auto r = getLocalBounds().toFloat();
        g.setColour (paint::hintBackground (tone));
        g.fillRoundedRectangle (r, 10.0f);
        paint::statusDot (g, { 15.5f, 14.0f + 11.0f }, paint::toneColour (tone));
        fh::drawBoldLead (g, bold, body, textSize, t.textTitle, t.textBody, { 28.0f, 14.0f, textWidth ((float) getWidth()), 200.0f });
    }

    void resized() override
    {
        const int y = 14 + roundToInt (fh::boldLeadHeight (bold, body, textSize, textWidth ((float) getWidth()))) + 12;
        primary.setBounds (28, y, fh::idealButtonWidth (primary), M::ctlSmallH);
        secondary.setBounds (primary.getRight() + 6, y, fh::idealButtonWidth (secondary), M::ctlSmallH);
    }

private:
    static constexpr float textSize = 13.0f;
    static float textWidth (float w) { return w - 28.0f - 12.0f; }

    paint::Tone tone = paint::Tone::error;
    String bold, body;
    TextButton primary, secondary;
    std::function<void()> onPrimary;
};

//==============================================================================
/** Eine Zeile pro Ausgabegerät (Handoff §4 "Geräte-Zeile", 52 hoch):
    Schalter · Mini-Pegel · Nummer + Name / Treiber · Rate · Latenz · Stumm · Lautstärke + dB · Aufklappen (Versatz). */
class MainComponent::OutputRow : public Component,
                                 public SettableTooltipClient
{
public:
    enum class Mode { off, playing, starting, waiting, missing, error, loop };

    OutputRow (SplitterEngine& e, const String& deviceName, int position, bool expandedAtStart, std::function<void()> changed)
        : engine (e), name (deviceName), number (position), label (splitter::splitDeviceName (deviceName)),
          onChanged (std::move (changed)), expanded (expandedAtStart)
    {
        setPaintingIsUnclipped (true);

        addAndMakeVisible (key);
        key.setTitle (L ("Auf diesem Gerät spielen", "Play on this device"));
        key.setTooltip (L ("Auf diesem Gerät spielen", "Play on this device"));
        key.onClick = [this]
        {
            if (mode == Mode::loop)
                return;
            engine.setOutputEnabled (name, key.getToggleState());
            update();
            onChanged();
            if (onSwitched)
                onSwitched();
        };

        addAndMakeVisible (meter);

        addAndMakeVisible (mute);
        mute.setClickingTogglesState (true);
        mute.onClick = [this]
        {
            engine.setOutputMuted (name, mute.getToggleState());
            updateMuteIcon();
            onChanged();
        };

        addAndMakeVisible (volume);
        makeCapSlider (volume, true);
        volume.setNormalisableRange ({ -60.0, 6.0, 0.5, 3.447 });   // 0 dB bei 72 % wie im Entwurf
        volume.setDoubleClickReturnValue (true, 0.0);
        volume.onValueChange = [this] { engine.setOutputGainDb (name, (float) volume.getValue()); repaint(); };
        volume.onDragEnd = [this] { onChanged(); };

        addAndMakeVisible (chevron);
        chevron.onClick = [this]
        {
            expanded = ! expanded;
            chevron.setToggleState (expanded, dontSendNotification);
            chevron.setIcon (expanded ? appIcons::chevronUp : appIcons::chevronDown);
            update();
            onChanged();
        };

        addChildComponent (delay);
        makeCapSlider (delay, false);
        delay.setNormalisableRange ({ 0.0, 500.0, 1.0, 0.3228 });   // 12 ms bei 30 % wie im Entwurf
        delay.setDoubleClickReturnValue (true, 0.0);
        delay.onValueChange = [this] { engine.setOutputDelayMs (name, delay.getValue()); repaint(); };
        delay.onDragEnd = [this] { onChanged(); };

        addChildComponent (retry);
        makeButton (retry, false, appIcons::retry);
        retry.onClick = [this] { engine.retryOutput (name); update(); onChanged(); };

        // gespeicherte Einstellungen übernehmen
        for (auto& s : engine.getOutputSettings())
            if (s.name == name)
            {
                key.setToggleState (s.enabled, dontSendNotification);
                mute.setToggleState (s.muted, dontSendNotification);
                volume.setValue (s.gainDb, dontSendNotification);
                delay.setValue (s.delayMs, dontSendNotification);
            }

        chevron.setToggleState (expanded, dontSendNotification);
        chevron.setIcon (expanded ? appIcons::chevronUp : appIcons::chevronDown);
        applyTexts();
        update();
    }

    void applyTexts()
    {
        mute.setTooltip (L ("Stumm", "Mute"));
        chevron.setTooltip (L ("Versatz einstellen", "Adjust delay"));
        volume.setTooltip (L ("Lautstärke dieses Geräts (Doppelklick = 0 dB)", "Volume of this device (double-click = 0 dB)"));
        delay.setTooltip (L ("Spielt dieses Gerät später ab, z. B. damit Lautsprecher zu Bluetooth-Kopfhörern passen "
                             "(Doppelklick = 0).",
                             "Plays this device later, e.g. so speakers match Bluetooth headphones (double-click = 0)."));
        retry.setButtonText (L ("Erneut versuchen", "Try again"));
        updateMuteIcon();
    }

    /** Taste umgeschaltet: die Zeile wandert gleich in den anderen Bereich. */
    std::function<void()> onSwitched;

    /** Gehört in den oberen Bereich (eingeschaltet, auch mit Fehler oder wartend). */
    bool isSwitchedOn() const             { return key.getToggleState() && mode != Mode::loop; }

    const String& getDeviceName() const   { return name; }
    bool isExpanded() const               { return expanded; }
    Mode getMode() const                  { return mode; }
    double getLatencyMs() const           { return status.totalLatencyMs(); }
    int getNumber() const                 { return number; }
    int getPreferredHeight() const        { return rowH + (expanded ? delayRowH : 0); }

    void clickKeyForTest()                { key.triggerClick(); }

    void setExpanded (bool e)
    {
        if (expanded != e)
            chevron.triggerClick();
    }

    /** Zustand aus der Engine (zweimal pro Sekunde und bei Änderungen). */
    void update()
    {
        status = engine.getOutputStatus (name);
        const auto sourceState = engine.getSourceState();
        const bool enabled = key.getToggleState();

        if (engine.isSourceLoopback (name))                      mode = Mode::loop;
        else if (! enabled)                                       mode = Mode::off;
        else if (status.state == SplitterEngine::State::failed)  mode = Mode::error;
        else if (sourceState == SplitterEngine::State::starting) mode = Mode::starting;
        else if (sourceState != SplitterEngine::State::running)  mode = Mode::waiting;
        else if (status.state == SplitterEngine::State::missing) mode = Mode::missing;
        else if (status.state == SplitterEngine::State::starting) mode = Mode::starting;
        else if (status.state == SplitterEngine::State::running) mode = Mode::playing;
        else                                                      mode = Mode::off;

        if (mode == Mode::loop && key.getToggleState())
            key.setToggleState (false, dontSendNotification);

        meter.setActive (mode == Mode::playing);

        const bool controls = mode != Mode::error && mode != Mode::loop;
        mute.setVisible (controls);
        volume.setVisible (controls);
        retry.setVisible (mode == Mode::error);
        delay.setVisible (expanded);

        const float dim = (mode == Mode::off || mode == Mode::loop || mode == Mode::waiting) ? 0.5f : 1.0f;
        mute.setAlpha (mode == Mode::off ? 0.5f : 1.0f);
        chevron.setAlpha (mode == Mode::off || mode == Mode::loop ? 0.5f : 1.0f);
        setDimmed (volume, mode == Mode::off || mode == Mode::waiting);   // aus bzw. ohne Quelle grau wie im Entwurf

        // Tooltip: voller Windows-Name, darunter Messwerte oder der Fehler
        String tip = name;
        if (mode == Mode::playing)
            tip << "\n" << L ("Puffer {0} ms, Gerät {1} ms, Taktausgleich {2} ppm, Block {3}, Aussetzer {4}",
                              "Buffer {0} ms, device {1} ms, clock drift correction {2} ppm, block {3}, dropouts {4}")
                             .replace ("{0}", splitter::decimal (status.latencyMs, 1))
                             .replace ("{1}", splitter::decimal (status.deviceLatencyMs, 1))
                             .replace ("{2}", (status.ppm >= 0 ? "+" : "") + splitter::decimal (status.ppm, 1))
                             .replace ("{3}", String (status.blockSize))
                             .replace ("{4}", String (status.underruns));
        else if (mode == Mode::error && status.error.isNotEmpty())
            tip << "\n" << status.error;
        setTooltip (tip);
        retry.setTooltip (status.error);

        textAlpha = dim;
        resized();
        repaint();
    }

    void updateMeter (double dt)
    {
        if (mode == Mode::playing)
        {
            const auto [l, r] = engine.getAndResetOutputPeaks (name);
            meter.setLevels (l, r, dt);
        }
    }

    void paint (Graphics& g) override
    {
        const auto& t = T();
        const float x0 = (float) (rowInset + 66);   // Text ab x 94 im Fenster

        // Zeile 1: Nummer (textLabel) + Name (600 textTitle), 13,5; mit "…" gekürzt
        {
            const auto line = Rectangle<float> (x0, 7.0f, nameRight() - x0, 20.0f);
            const auto fNo = sans (AM::rowTitle, ds::Weight::medium), fName = sans (AM::rowTitle, ds::Weight::semiBold);
            const float nw = fh::textWidth (fNo, String (number));
            g.setFont (Font (fNo));
            g.setColour (t.textLabel.withMultipliedAlpha (textAlpha));
            g.drawText (String (number), line.withWidth (nw + 1.0f), Justification::centredLeft, false);
            g.setFont (Font (fName));
            g.setColour (t.textTitle.withMultipliedAlpha (textAlpha));
            g.drawText (label.name, line.withTrimmedLeft (nw + 7.0f), Justification::centredLeft, true);
        }

        // Zeile 2: Treiber · Rate · Latenz, oder Punkt/Spinner + Meldung
        {
            auto line = Rectangle<float> (x0, 27.0f, nameRight() - x0, 17.0f);
            g.setFont (Font (sans (AM::small)));

            if (mode == Mode::error || mode == Mode::loop || mode == Mode::missing)
            {
                const auto dot = mode == Mode::error ? t.statusErr : t.statusUpd;
                const float a = mode == Mode::loop ? 0.5f : 1.0f;
                paint::statusDot (g, { line.getX() + 3.5f, line.getCentreY() }, dot.withMultipliedAlpha (a));
                g.setColour (mode == Mode::error ? t.dangerInk : mode == Mode::loop ? t.textLabel.withMultipliedAlpha (0.6f) : t.textBody);
                g.setFont (Font (sans (AM::small, mode == Mode::error ? ds::Weight::semiBold : ds::Weight::regular)));
                g.drawText (subText(), line.withTrimmedLeft (13.0f), Justification::centredLeft, true);
            }
            else if (mode == Mode::starting)
            {
                paint::spinner (g, { line.getX() + 5.0f, line.getCentreY() }, 11.0f, t.textLabel);
                g.setColour (t.textLabel);
                g.drawText (subText(), line.withTrimmedLeft (16.0f), Justification::centredLeft, true);
            }
            else
            {
                g.setColour (t.textLabel.withMultipliedAlpha (textAlpha));
                g.drawText (subText(), line, Justification::centredLeft, true);
            }
        }

        // Wert neben dem Regler: 13,5 SemiBold, rechtsbündig (Spalte 52)
        if (volume.isVisible())
        {
            g.setFont (Font (sans (AM::rowTitle, ds::Weight::semiBold, true)));
            g.setColour (t.textTitle.withMultipliedAlpha (mode == Mode::off ? 0.5f : 1.0f));
            g.drawText (splitter::formatDb (volume.getValue()), Rectangle<float> ((float) (valueRight() - AM::dbColW - 10), 16.0f, (float) AM::dbColW + 10.0f, 20.0f),
                        Justification::centredRight);
        }

        if (mode == Mode::loop)
        {
            g.setFont (Font (sans (AM::rowTitle)));
            g.setColour (t.textLabel.withMultipliedAlpha (0.6f));
            g.drawText (L ("wird übersprungen", "is skipped"), Rectangle<float> ((float) valueRight() - 220.0f, 16.0f, 220.0f, 20.0f), Justification::centredRight);
        }

        // Versatz aufgeklappt: Fläche fill, Radius 10, ab x 84 im Fenster
        if (expanded)
        {
            const auto box = Rectangle<float> ((float) (rowInset + AM::offsetPanelInset - 4), (float) rowH, (float) (getWidth() - rowInset) - (float) (rowInset + AM::offsetPanelInset - 4), 60.0f);
            g.setColour (t.fill.withMultipliedAlpha (0.8f));
            g.fillRoundedRectangle (box, 10.0f);

            g.setFont (Font (sans (AM::rowTitle, ds::Weight::semiBold)));
            g.setColour (t.textTitle);
            g.drawText (L ("Versatz", "Delay"), Rectangle<float> (box.getX() + 12.0f, box.getY() + 10.0f, 70.0f, 20.0f), Justification::centredLeft);

            g.setFont (Font (sans (AM::rowTitle, ds::Weight::semiBold, true)));
            g.drawText (splitter::formatMs (delay.getValue()), Rectangle<float> (box.getRight() - 12.0f - 60.0f, box.getY() + 10.0f, 60.0f, 20.0f),
                        Justification::centredRight);

            g.setFont (Font (sans (AM::small)));
            g.setColour (t.textLabel);
            g.drawText (L ("Verzögert dieses Gerät – für Geräte, die zu früh spielen.", "Delays this device – for devices that play too early."),
                        Rectangle<float> (box.getX() + 12.0f, box.getY() + 33.0f, box.getWidth() - 24.0f, 18.0f), Justification::centredLeft, true);
        }
    }

    void resized() override
    {
        // Schalter · Mini-Pegel · Nummer + Name · Stumm · Lautstärke 100 · Wert 52 · Aufklappen
        const int cy = rowH / 2;
        key.setBounds (rowInset, cy - AM::switchH / 2, AM::switchW, AM::switchH);
        meter.setBounds (rowInset + 44, cy - AM::miniMeterH / 2, AM::miniMeterW, AM::miniMeterH);
        chevron.setBounds (getWidth() - rowInset - 28, cy - 14, 28, 28);
        const int vr = valueRight();
        volume.setBounds (vr - AM::dbColW - 2 - AM::volumeW - AM::sliderThumb, cy - 9, AM::volumeW + AM::sliderThumb, 18);
        mute.setBounds (volume.getX() - 30, cy - 14, 28, 28);

        const int rw = fh::idealButtonWidth (retry);
        retry.setBounds (vr - rw, cy - M::ctlSmallH / 2, rw, M::ctlSmallH);

        const int boxX = rowInset + AM::offsetPanelInset - 4;
        delay.setBounds (boxX + 12 + 62 - AM::sliderThumb / 2, rowH + 11, (getWidth() - rowInset - 12 - 60 - 12) - (boxX + 12 + 62) + AM::sliderThumb, 18);
    }

private:
    int valueRight() const { return getWidth() - rowInset - 38; }
    float nameRight() const { return (float) (mute.getX() - 10); }

    String subText() const
    {
        const auto pre = label.driver.isNotEmpty() ? label.driver + splitter::sep() : String();

        switch (mode)
        {
            case Mode::playing:
            {
                auto s = pre + splitter::formatRate (status.sampleRate) + splitter::sep() + splitter::formatMs (status.totalLatencyMs());
                if (! expanded && delay.getValue() > 0.0)
                    s << splitter::sep() << L ("Versatz", "delay") << " " << splitter::formatMs (delay.getValue());
                return s;
            }
            case Mode::off:      return pre + L ("aus", "off");
            case Mode::waiting:  return pre + L ("wartet", "waiting");
            case Mode::starting: return pre + L ("startet …", "starting …");
            case Mode::missing:  return L ("Nicht verbunden – eingeschaltet und angeschlossen?", "Not connected – is it on and plugged in?");
            case Mode::error:    return L ("Gerät lässt sich nicht öffnen", "Device can't be opened");
            case Mode::loop:     return L ("Gehört zur Quelle – das wäre eine Schleife", "Belongs to the source – that would be a loop");
        }
        return {};
    }

    void updateMuteIcon()
    {
        mute.setIcon (mute.getToggleState() ? appIcons::speakerOff : appIcons::speaker);
    }

    SplitterEngine& engine;
    const String name;
    const int number;
    const splitter::DeviceLabel label;
    std::function<void()> onChanged;
    bool expanded = false;

    Mode mode = Mode::off;
    SplitterEngine::OutputStatus status;
    float textAlpha = 1.0f;

    DeviceSwitch key;
    MiniMeter meter;
    AppIconButton mute { L ("Stumm", "Mute"), appIcons::speaker, 16.0f, false };
    Slider volume, delay;
    AppIconButton chevron { L ("Versatz einstellen", "Adjust delay"), appIcons::chevronDown, 16.0f, true };
    TextButton retry;
};

//==============================================================================
/** Inhalt der Liste: Zeilen untereinander, getrennt durch eine Linie (line). */
class MainComponent::RowList : public Component
{
public:
    Array<OutputRow*> rows;   // gehören dem MainComponent

    int contentHeight() const
    {
        int h = 0;
        for (auto* r : rows)
            h += r->getPreferredHeight() + sepH;
        return jmax (0, h - sepH);
    }

    /** animate: sichtbare Zeilen gleiten an ihre neue Stelle (180 ms), statt zu springen. */
    void layout (bool animate)
    {
        auto& animator = Desktop::getInstance().getAnimator();
        int y = 0;
        for (auto* r : rows)
        {
            const Rectangle<int> target (0, y, cardW, r->getPreferredHeight());
            if (animate && r->isVisible() && r->getBounds() != target && r->getHeight() == target.getHeight())
                animator.animateComponent (r, target, 1.0f, 180, false, 0.0, 0.0);
            else if (r->getBounds() != target)
            {
                animator.cancelAnimation (r, false);
                r->setBounds (target);
            }
            y += target.getHeight() + sepH;
        }
        setSize (cardW, jmax (1, contentHeight()));
        repaint();
    }

    void childBoundsChanged (Component*) override { repaint(); }   // Linien folgen gleitenden Zeilen

    void paint (Graphics& g) override
    {
        for (int i = 1; i < rows.size(); ++i)
        {
            if (! rows[i]->isVisible() || ! rows[i - 1]->isVisible())
                continue;   // Zeile ist gerade unterwegs
            paint::line (g, (float) rowInset, (float) (cardW - rowInset), (float) (rows[i]->getY() - sepH));
        }
    }
};

//==============================================================================
MainComponent::MainComponent (SplitterEngine& e, PropertiesFile& p)
    : engine (e), props (p),
      infoButton ("", appIcons::info, 18.0f, false),
      syncBar (std::make_unique<SyncBar>()),
      sourceHint (std::make_unique<SourceHint>()),
      onList (std::make_unique<RowList>()),
      offList (std::make_unique<RowList>())
{
    setOpaque (true);

    addAndMakeVisible (minimiseButton);
    addAndMakeVisible (closeButton);
    minimiseButton.onClick = [this] { if (onMinimise) onMinimise(); };
    closeButton.onClick = [this] { if (onClose) onClose(); };

    addAndMakeVisible (sourceBox);
    makeAppCombo (sourceBox, true);
    sourceBox.onChange = [this]
    {
        const auto name = sourceBox.getText();

        if (name.isNotEmpty() && name != engine.getSource())
        {
            engine.setSource (name);
            refreshOutputs();
            saveSettings();
            updateHint();
            updateStatus();
        }
    };

    addAndMakeVisible (infoButton);
    infoButton.onClick = [this] { showInfo(); };

    addAndMakeVisible (*syncBar);
    addChildComponent (*sourceHint);

    for (auto* vp : { &onViewport, &offViewport })
    {
        addAndMakeVisible (vp);
        vp->setScrollBarsShown (true, false);
        vp->setScrollBarThickness (10);
    }
    onViewport.setViewedComponent (onList.get(), false);
    offViewport.setViewedComponent (offList.get(), false);

    for (auto* t : { &autostartToggle, &backgroundToggle })
    {
        addAndMakeVisible (t);
        t->setMouseCursor (MouseCursor::PointingHandCursor);
    }

    autostartToggle.onClick = [this]
    {
        if (onAutostartChanged)
            onAutostartChanged (autostartToggle.getToggleState());

        if (isAutostartEnabled)
            autostartToggle.setToggleState (isAutostartEnabled(), dontSendNotification);
    };

    backgroundToggle.setToggleState (props.getBoolValue ("closeToTray", true), dontSendNotification);
    backgroundToggle.onClick = [this] { props.setValue ("closeToTray", backgroundToggle.getToggleState()); };

    // Darstellung: wie Windows / hell / dunkel (Segment)
    addAndMakeVisible (themeSegment);
    themeSegment.onChange = [this] (int i)
    {
        const auto mode = (ds::ThemeMode) i;
        ds::Theme::get().setMode (mode);
        if (! engine.isDemo())
            props.setValue ("theme", ds::Theme::modeToString (mode));
    };

    // Sprache: wie Windows (Standard) / English / Deutsch - gemeinsam mit Vocal Chain (Faderhaus-Datei), ohne Neustart
    addAndMakeVisible (languageBox);
    makeAppCombo (languageBox, false);
    languageBox.onChange = [this]
    {
        const auto id = languageBox.getSelectedId();
        const auto mode = id == 2 ? lang::Mode::english : id == 3 ? lang::Mode::german : lang::Mode::system;
        if (mode == lang::getMode())
            return;
        if (! engine.isDemo())
        {
            lang::saveSharedMode (mode);
            props.setValue ("language", lang::modeToString (mode));
            props.saveIfNeeded();
        }
        applyLanguage (mode);
    };

    engine.addChangeListener (this);
    setSize (AM::asW, AM::asH);

    applyTexts();
    refreshSources();
    refreshOutputs();
    updateHint();
    updateStatus();

    lastTick = Time::getMillisecondCounterHiRes();
    startTimerHz (30);
}

MainComponent::~MainComponent()
{
    engine.removeChangeListener (this);
    glideFrames = nullptr;
    onViewport.setViewedComponent (nullptr, false);
    offViewport.setViewedComponent (nullptr, false);
}

void MainComponent::applyTexts()
{
    sourceBox.setTextWhenNothingSelected (L ("Quelle wählen …", "Choose source …"));
    sourceBox.setTextWhenNoChoicesAvailable (L ("Keine Aufnahmegeräte gefunden", "No recording devices found"));
    sourceBox.setTooltip (L ("Das virtuelle Kabel, auf das Windows ausgibt", "The virtual cable Windows plays to"));
    infoButton.setTooltip (L ("Hilfe zur Quelle", "Help with the source"));
    minimiseButton.setTooltip (L ("Minimieren", "Minimise"));
    closeButton.setTooltip (L ("Schließen", "Close"));

    autostartToggle.setButtonText (L ("Mit Windows starten", "Start with Windows"));
    autostartToggle.setTooltip (L ("Startet beim Anmelden unsichtbar im Infobereich (neben der Uhr).",
                                   "Starts hidden in the notification area (next to the clock) when you sign in."));
    backgroundToggle.setButtonText (L ("Beim Schließen im Hintergrund weiterlaufen", "Keep running in the background when closed"));

    themeSegment.setOptions ({ L ("Wie Windows", "Like Windows"), L ("Hell", "Light"), L ("Dunkel", "Dark") });
    themeSegment.setSelected ((int) ds::Theme::get().getMode());

    languageBox.clear (dontSendNotification);
    languageBox.addItem (L ("Wie Windows", "Like Windows"), 1);
    languageBox.addItem ("English", 2);
    languageBox.addItem ("Deutsch", 3);
    languageBox.setSelectedId (lang::getMode() == lang::Mode::english ? 2 : lang::getMode() == lang::Mode::german ? 3 : 1,
                               dontSendNotification);
    languageBox.setTooltip (L ("Gilt auch für Vocal Chain", "Also applies to Vocal Chain"));

    // Zeilen und Hinweise neu aufbauen (enthalten Texte), sobald die Engine-Daten da sind
    if (rows.size() > 0)
        refreshOutputs();
    updateHint();
    updateStatus();
    resized();
    repaint();
}

void MainComponent::applyLanguage (lang::Mode mode)
{
    lang::setMode (mode);
    MessageManager::callAsync ([sp = SafePointer<MainComponent> (this)]
    {
        if (sp == nullptr)
            return;
        sp->applyTexts();
        if (sp->onLanguageChanged)
            sp->onLanguageChanged();
    });
}

void MainComponent::toggleRowForSnapshot (int rowIndex)
{
    if (auto* r = rows[rowIndex])
        r->clickKeyForTest();
}

void MainComponent::refreshAutostart()
{
    if (engine.isDemo())
        autostartToggle.setToggleState (true, dontSendNotification);   // Seitenbilder wie im Entwurf
    else if (isAutostartEnabled)
        autostartToggle.setToggleState (isAutostartEnabled(), dontSendNotification);
}

void MainComponent::expandDelayForSnapshot (int rowIndex)
{
    if (auto* r = rows[rowIndex])
        r->setExpanded (true);
}

//==============================================================================
void MainComponent::saveSettings()
{
    if (engine.isDemo())
        return;

    props.setValue ("source", engine.getSource());

    XmlElement xml ("OUTPUTS");

    for (auto& s : engine.getOutputSettings())
    {
        // nur Geräte merken, die eingeschaltet sind oder etwas verstellt haben
        if (! s.enabled && s.gainDb == 0.0f && ! s.muted && s.delayMs == 0.0)
            continue;

        auto* o = xml.createNewChildElement ("OUTPUT");
        o->setAttribute ("name", s.name);
        o->setAttribute ("enabled", s.enabled);
        o->setAttribute ("gainDb", s.gainDb);
        o->setAttribute ("muted", s.muted);
        o->setAttribute ("delayMs", s.delayMs);
    }

    props.setValue ("outputs", &xml);
    props.saveIfNeeded();
}

void MainComponent::loadSettings (SplitterEngine& engine, PropertiesFile& props)
{
    std::vector<SplitterEngine::OutputSettings> list;

    if (auto xml = props.getXmlValue ("outputs"))
        for (auto* o : xml->getChildWithTagNameIterator ("OUTPUT"))
        {
            SplitterEngine::OutputSettings s;
            s.name = o->getStringAttribute ("name");
            s.enabled = o->getBoolAttribute ("enabled");
            s.gainDb = (float) o->getDoubleAttribute ("gainDb");
            s.muted = o->getBoolAttribute ("muted");
            s.delayMs = o->getDoubleAttribute ("delayMs");

            if (s.name.isNotEmpty())
                list.push_back (s);
        }

    // erster Start: passendes Kabel vorschlagen
    const auto source = props.containsKey ("source") ? props.getValue ("source")
                                                     : SplitterEngine::suggestSource (engine.getSourceNames());
    engine.setSource (source);
    engine.setOutputSettings (list);
}

//==============================================================================
void MainComponent::changeListenerCallback (ChangeBroadcaster*)
{
    refreshSources();

    if (engine.getOutputNames() != lastOutputNames)
        refreshOutputs();

    for (auto* r : rows)
        r->update();

    assignRows();
    updateHint();
    updateStatus();
}

void MainComponent::refreshSources()
{
    auto items = engine.getSourceNames();

    // gewählte Quelle bleibt in der Liste, auch wenn sie gerade fehlt
    if (engine.getSource().isNotEmpty() && ! items.contains (engine.getSource()))
        items.add (engine.getSource());

    if (items != lastSourceNames)
    {
        lastSourceNames = items;
        sourceBox.clear (dontSendNotification);

        for (int i = 0; i < items.size(); ++i)
            sourceBox.addItem (items[i], i + 1);
    }

    sourceBox.setSelectedItemIndex (items.indexOf (engine.getSource()), dontSendNotification);
}

void MainComponent::refreshOutputs()
{
    lastOutputNames = engine.getOutputNames();

    // echte Geräte zuerst, virtuelle Kabel ans Ende
    StringArray names, cables;
    for (auto& n : lastOutputNames)
        (SplitterEngine::looksLikeVirtualCable (n) ? cables : names).add (n);
    names.addArray (cables);

    // eingeschaltete Geräte, die gerade fehlen (Bluetooth aus ...), trotzdem zeigen
    for (auto& s : engine.getOutputSettings())
        if (s.enabled && ! names.contains (s.name))
            names.add (s.name);

    // aufgeklappte Zeilen merken
    for (auto* r : rows)
    {
        expandedRows.removeString (r->getDeviceName());
        if (r->isExpanded())
            expandedRows.add (r->getDeviceName());
    }

    const auto onPos = onViewport.getViewPosition(), offPos = offViewport.getViewPosition();
    glide.reset();
    glideFrames = nullptr;
    onList->rows.clear();
    offList->rows.clear();
    rows.clear();

    // Nummer = feste Position in der ganzen Liste: bleibt beim An-/Ausschalten gleich (eindeutig in der Sync-Leiste)
    for (int i = 0; i < names.size(); ++i)
    {
        auto* row = rows.add (new OutputRow (engine, names[i], i + 1, expandedRows.contains (names[i]), [this]
        {
            layoutList (true);
            saveSettings();
            updateHint();
            updateStatus();
        }));

        row->onSwitched = [safe = SafePointer<MainComponent> (this), n = names[i]]
        {
            // erst die LED umschalten lassen, dann die Zeile umziehen (nicht schon während des Klicks)
            Timer::callAfterDelay (160, [safe, n] { if (safe != nullptr) safe->moveRow (n); });
        };
    }

    assignRows();
    layoutList();
    onViewport.setViewPosition (onPos);
    offViewport.setViewPosition (offPos);
}

/** Zeilen auf die beiden Bereiche verteilen (nach Nummer); ohne Umzug-Animation. */
void MainComponent::assignRows()
{
    bool changed = false;

    for (auto* r : rows)
    {
        if (glide.has_value() && glide->name == r->getDeviceName())
            continue;   // zieht gerade um: macht moveRow

        auto* list = r->isSwitchedOn() ? onList.get() : offList.get();
        auto* other = list == onList.get() ? offList.get() : onList.get();

        if (! list->rows.contains (r))
        {
            // frisch umgeschaltet: moveRow übernimmt gleich (mit Animation)
            if (other->rows.contains (r) && r->isShowing())
                continue;

            other->rows.removeFirstMatchingValue (r);
            list->rows.add (r);
            list->addAndMakeVisible (r);
            changed = true;
        }
    }

    if (changed)
    {
        for (auto* list : { onList.get(), offList.get() })
            std::sort (list->rows.begin(), list->rows.end(), [] (OutputRow* a, OutputRow* b) { return a->getNumber() < b->getNumber(); });
        layoutList();
    }
}

/** Eine Zeile wechselt den Bereich: ihr Bild gleitet (220 ms) von der alten zur neuen Stelle, die anderen rücken nach. */
void MainComponent::moveRow (const String& deviceName)
{
    OutputRow* row = nullptr;
    for (auto* r : rows)
        if (r->getDeviceName() == deviceName)
            row = r;

    if (row == nullptr)
        return;

    auto* target = row->isSwitchedOn() ? onList.get() : offList.get();
    if (target->rows.contains (row))
        return;

    if (glide.has_value())   // vorherigen Umzug sofort beenden
    {
        for (auto* r : rows)
            r->setVisible (true);
        glide.reset();
    }

    const auto from = getLocalArea (row->getParentComponent(), row->getBounds()).toFloat();
    auto image = row->createComponentSnapshot (row->getLocalBounds(), true, 2.0f);
    row->setVisible (false);

    (target == onList.get() ? offList : onList)->rows.removeFirstMatchingValue (row);
    target->rows.add (row);
    std::sort (target->rows.begin(), target->rows.end(), [] (OutputRow* a, OutputRow* b) { return a->getNumber() < b->getNumber(); });
    target->addChildComponent (row);

    layoutList (true);

    // neue Stelle sichtbar machen (nur im Bereich, in den die Zeile kommt)
    auto& vp = target == onList.get() ? onViewport : offViewport;
    const auto rb = row->getBounds();
    const auto view = vp.getViewArea();
    if (rb.getY() < view.getY() || rb.getBottom() > view.getBottom())
        vp.setViewPosition (0, jlimit (0, jmax (0, target->getHeight() - view.getHeight()), rb.getY()));

    glide = Glide { image, from, getLocalArea (target, rb).toFloat(), Time::getMillisecondCounterHiRes(), deviceName };
    glideFrames = std::make_unique<VBlankAttachment> (this, [this, safe = SafePointer<MainComponent> (this)]
    {
        if (! glide.has_value())
            return;

        repaint (glide->from.getUnion (glide->to).expanded (30.0f).getSmallestIntegerContainer());

        if (Time::getMillisecondCounterHiRes() - glide->start > 220.0)
        {
            for (auto* r : rows)
                if (r->getDeviceName() == glide->name)
                    r->setVisible (true);
            glide.reset();
            onList->repaint();
            offList->repaint();
            MessageManager::callAsync ([safe] { if (safe != nullptr) safe->glideFrames = nullptr; });
        }
    });
}

void MainComponent::paintOverChildren (Graphics& g)
{
    if (! glide.has_value())
        return;

    // angehobene Zeile wie beim Ziehen in Vocal Chain: surface, Ring 0,5 px, Schatten 0/10/24
    const auto& t = T();
    const float p = jlimit (0.0f, 1.0f, (float) ((Time::getMillisecondCounterHiRes() - glide->start) / 220.0));
    const float e = 1.0f - std::pow (1.0f - p, 3.0f);   // sanft auslaufen
    const auto r = Rectangle<float> (glide->from.getX(), glide->from.getY() + (glide->to.getY() - glide->from.getY()) * e,
                                     glide->from.getWidth(), glide->from.getHeight());
    const auto card = r.reduced (8.0f, 2.0f);

    Graphics::ScopedSaveState s (g);
    g.reduceClipRegion (panelBounds().reduced (1));
    Path shape;
    shape.addRoundedRectangle (card, 10.0f);
    DropShadow (t.surfaceShadow, 24, { 0, 10 }).drawForPath (g, shape);
    g.setColour (t.surface);
    g.fillPath (shape);
    g.setColour (t.surfaceRing);
    g.strokePath (shape, PathStrokeType (0.5f));
    g.drawImage (glide->image, r);
}

//==============================================================================
/** Gesamtstatus (Kopf), Status der Quelle, Kopfzeile der Ausgänge, Sync-Leiste und Hinweis. */
void MainComponent::updateStatus()
{
    const auto& t = T();
    const auto state = engine.getSourceState();
    const bool sourceRunning = state == SplitterEngine::State::running;

    // Ausgänge zählen, Latenzen sammeln
    int playing = 0, total = 0, problems = 0;
    std::vector<double> latencies;
    std::vector<SyncBar::Marker> markers;

    for (auto* r : rows)
    {
        r->update();
        using Mode = OutputRow::Mode;
        const auto m = r->getMode();

        if (m == Mode::loop)
            continue;

        ++total;
        if (m == Mode::playing)
        {
            ++playing;
            latencies.push_back (r->getLatencyMs());
            markers.push_back ({ r->getNumber(), r->getLatencyMs() });
        }
        if (m == Mode::error || m == Mode::missing)
            ++problems;

        r->setAlpha (1.0f);   // ohne Quelle: Texte und Regler grau (OutputRow), Schalter bleiben bedienbar
    }

    const auto sync = splitter::summariseSync (latencies);
    syncBar->setMarkers (markers, sync, state == SplitterEngine::State::starting ? L ("Geräte werden geöffnet …", "Opening devices …") : String());

    // Nicht synchron: welches Gerät per Versatz verzögert werden soll (das früheste gegenüber dem spätesten)
    for (auto& h : syncHint)
        h = {};
    if (sourceRunning && sync.count >= 2 && ! sync.inSync)
    {
        auto early = markers.front(), late = markers.front();
        for (auto& m : markers)
        {
            if (m.ms < early.ms) early = m;
            if (m.ms > late.ms)  late = m;
        }
        syncHint[0] = L ("Gerät {0} spielt {1} ms früher als Gerät {2}. Öffne bei Gerät {0} den ",
                         "Device {0} plays {1} ms earlier than device {2}. Open the ")
                          .replace ("{0}", String (early.number)).replace ("{1}", String (sync.spreadMs)).replace ("{2}", String (late.number));
        syncHint[1] = L ("Versatz", "delay");
        syncHint[2] = L (" und verzögere es.", " of device {0} and delay it.").replace ("{0}", String (early.number));
    }

    const auto syncText = [&sync]
    {
        return sync.count >= 2 ? (sync.inSync ? L ("synchron", "in sync") : L ("nicht synchron", "out of sync"))
                                     + splitter::sep() + String (sync.spreadMs) + L (" ms Abstand", " ms apart")
                               : L ("Latenz", "latency") + String (" ") + splitter::formatMs (sync.maxMs);
    };

    // Kopf: zwei Zeilen rechts
    const auto playingText = L ("{0} von {1} spielen", "{0} of {1} playing").replace ("{0}", String (playing)).replace ("{1}", String (total));

    switch (state)
    {
        case SplitterEngine::State::off:
        case SplitterEngine::State::missing:
            headLine = { t.statusErr, true, L ("Keine Quelle", "No source") };
            headSub = { {}, false, L ("Kein Ton kommt an", "No sound is arriving") };
            break;
        case SplitterEngine::State::failed:
            headLine = { t.statusErr, true, L ("Quelle gestört", "Source error") };
            headSub = { {}, false, L ("Kein Ton kommt an", "No sound is arriving") };
            break;
        case SplitterEngine::State::starting:
            headLine = { {}, false, L ("Startet …", "Starting …"), true };
            headSub = { {}, false, L ("Geräte werden geöffnet", "Opening devices") };
            break;
        case SplitterEngine::State::running:
            if (total == 0)
            {
                headLine = { t.statusUpd, true, L ("Keine Ausgänge", "No outputs") };
                headSub = { {}, false, L ("Kein Wiedergabegerät gefunden", "No playback device found") };
            }
            else if (playing == 0 && problems == 0)
            {
                headLine = { t.statusUpd, true, L ("Kein Gerät an", "No device on") };
                headSub = { {}, false, L ("Schalte unten Geräte ein", "Switch devices on below") };
            }
            else if (problems > 0)
            {
                headLine = { t.statusUpd, true, playingText };
                headSub = { {}, false, problems == 1 ? L ("1 Gerät braucht Hilfe", "1 device needs help")
                                                     : L ("{0} Geräte brauchen Hilfe", "{0} devices need help").replace ("{0}", String (problems)) };
            }
            else
            {
                headLine = { sync.inSync ? t.statusOk : t.statusUpd, true, playingText };
                headSub = { {}, false, syncText() };
            }
            break;
    }

    // Quelle: Status 112 breit
    switch (state)
    {
        case SplitterEngine::State::running:  sourceStatus = { t.statusOk, true, splitter::formatRate (engine.getSourceRate()) + splitter::sep() + L ("aktiv", "active") }; break;
        case SplitterEngine::State::starting: sourceStatus = { {}, false, L ("startet …", "starting …"), true }; break;
        case SplitterEngine::State::failed:   sourceStatus = { t.statusErr, true, L ("nicht verbunden", "not connected") }; break;
        case SplitterEngine::State::off:
        case SplitterEngine::State::missing:  sourceStatus = { t.statusErr, true, L ("keine Quelle", "no source") }; break;
    }

    // Auswahlfeld: fehlt die Quelle, "· nicht gefunden" und roter Rand
    const bool noSource = state == SplitterEngine::State::off || state == SplitterEngine::State::missing
                       || state == SplitterEngine::State::failed;
    sourceBox.getProperties().set (appProps::comboError, noSource);
    sourceBox.getProperties().set (appProps::comboExtra, state == SplitterEngine::State::missing ? L ("nicht gefunden", "not found") : String());
    sourceBox.repaint();

    // Kopfzeile "Ausgänge": rechts Sync oder "warten auf Quelle"
    if (noSource)
        panelStatus = { {}, false, L ("wartet auf Quelle", "waiting for source") };
    else if (state == SplitterEngine::State::starting)
        panelStatus = { {}, false, L ("startet …", "starting …"), true };
    else if (sync.count > 0)
        panelStatus = { sync.inSync ? t.statusOk : t.statusUpd, true, syncText() };
    else
        panelStatus = {};

    // Hinweisbox statt Sync-Leiste, wenn kein Ton ankommt
    if (noSource)
    {
        const auto suggestion = SplitterEngine::suggestSource (engine.getSourceNames());

        if (state == SplitterEngine::State::failed)
            sourceHint->setContent (paint::Tone::error, L ("Die Quelle lässt sich nicht öffnen.", "The source can't be opened."),
                                    (engine.getSourceError().isNotEmpty() ? engine.getSourceError() + ". " : String())
                                      + L ("Nutzt ein anderes Programm sie exklusiv? Danach erneut versuchen.",
                                           "Is another program using it exclusively? Then try again."),
                                    L ("Erneut versuchen", "Try again"), appIcons::retry, [this] { engine.retrySource(); });
        else if (suggestion.isNotEmpty() && suggestion != engine.getSource())
            sourceHint->setContent (paint::Tone::error, L ("Wähle das Kabel, auf das Windows ausgibt.", "Choose the cable Windows plays to."),
                                    L ("Gefunden: „{0}“. Stell es in Windows auch als Ausgabe ein.",
                                       "Found: “{0}”. Also set it as the output in Windows.").replace ("{0}", suggestion),
                                    L ("Dieses Kabel nehmen", "Use this cable"), appIcons::check,
                                    [this, suggestion]
                                    {
                                        engine.setSource (suggestion);
                                        refreshSources();
                                        refreshOutputs();
                                        saveSettings();
                                        updateHint();
                                        updateStatus();
                                    });
        else
            sourceHint->setContent (paint::Tone::error, L ("Windows spielt auf kein virtuelles Kabel.", "Windows isn't playing to a virtual cable."),
                                    L ("Installiere ein Kabel wie „Hi-Fi Cable“ und stelle es in Windows als Ausgabe ein. "
                                       "Danach geht es hier von selbst los.",
                                       "Install a cable like “Hi-Fi Cable” and set it as the output in Windows. "
                                       "Then it starts here by itself."),
                                    L ("Kabel herunterladen", "Download cable"), appIcons::external,
                                    [] { URL (downloadUrl).launchInDefaultBrowser(); });
    }

    sourceHint->setVisible (noSource);
    syncBar->setVisible (! noSource);
    infoButton.setToggleState (noSource || hintText.isNotEmpty(), dontSendNotification);

    resized();
    repaint();
}

/** Rat zur Quelle (im Info-Fenster): fehlt das Kabel, ist es das falsche, gibt Windows woanders hin aus ...? */
void MainComponent::updateHint()
{
    String text, button, url;
    const auto source = engine.getSource();
    const auto suggestion = SplitterEngine::suggestSource (engine.getSourceNames());

    String partner;
    for (auto& n : engine.getOutputNames())
        if (engine.isSourceLoopback (n))
            partner = n;

    bool anyEnabled = false;
    for (auto& s : engine.getOutputSettings())
        anyEnabled = anyEnabled || s.enabled;

    const bool real = ! engine.isDemo();   // im Demo-Modus nichts vom echten Windows abfragen

    if (source.isEmpty() && suggestion.isEmpty())
    {
        text = L ("Dafür brauchst du ein zweites virtuelles Kabel, z. B. das kostenlose „VB-Audio Hi-Fi Cable“ "
                  "(dein VB-CABLE bleibt für Vocal Chain/Discord). Nach der Installation oben als Quelle wählen.",
                  "For this you need a second virtual cable, e.g. the free “VB-Audio Hi-Fi Cable” "
                  "(your VB-CABLE stays for Vocal Chain/Discord). After installing it, choose it as the source above.");
        url = downloadUrl;
    }
    else if (source.isEmpty())
    {
        text = L ("Wähle oben das Kabel, auf das Windows ausgeben soll, z. B. „{0}“.",
                  "Choose the cable Windows should play to above, e.g. “{0}”.").replace ("{0}", suggestion);
    }
    else if (source.containsIgnoreCase ("VB-Audio Virtual Cable"))
    {
        text = L ("Das ist das VB-CABLE, das Vocal Chain als Discord-Mikrofon nutzt. Nimm dafür ein zweites Kabel "
                  "(z. B. Hi-Fi Cable), sonst hören die anderen in Discord deinen PC-Sound.",
                  "This is the VB-CABLE that Vocal Chain uses as the Discord microphone. Use a second cable for this "
                  "(e.g. Hi-Fi Cable), otherwise the others in Discord hear your PC sound.");
        url = downloadUrl;
    }
    else if (const auto rateIn = real && partner.isNotEmpty() ? Platform::getDeviceMixRate (partner, true) : 0.0,
                        rateOut = real ? Platform::getDeviceMixRate (source, false) : 0.0;
             source.containsIgnoreCase ("Hi-Fi Cable") && rateIn > 0.0 && rateOut > 0.0 && rateIn != rateOut)
    {
        // Hi-Fi Cable rechnet nicht um: unterschiedliche Raten auf beiden Seiten -> falsche Tonhöhe/Knackser
        text = L ("Hi-Fi Cable läuft auf der Eingangsseite mit {0}, auf der Ausgangsseite mit {1}. "
                  "Stell beide gleich ein (am besten 48 kHz): Windows-Sound > Wiedergabe bzw. "
                  "Aufnahme > Hi-Fi Cable > Eigenschaften > Erweitert.",
                  "Hi-Fi Cable runs at {0} on the input side and at {1} on the output side. "
                  "Set both to the same rate (48 kHz is best): Windows Sound > Playback or "
                  "Recording > Hi-Fi Cable > Properties > Advanced.")
                 .replace ("{0}", splitter::formatRate (rateIn)).replace ("{1}", splitter::formatRate (rateOut));
        url = "mmsys";
    }
    else if (const auto current = real ? Platform::getDefaultOutputName() : partner; partner.isNotEmpty() && current != partner)
    {
        text = L ("Windows gibt gerade auf „{0}“ aus. Stell die Standardausgabe auf „{1}“, "
                  "damit dein PC-Sound hier ankommt (Rechtsklick > Als Standardgerät festlegen).",
                  "Windows is currently playing to “{0}”. Set the default output to “{1}” "
                  "so your PC sound arrives here (right-click > Set as Default Device).")
                 .replace ("{0}", current).replace ("{1}", partner);
        url = "mmsys";
    }
    else if (! anyEnabled)
    {
        text = L ("Schalte unten die Geräte ein, auf denen du gleichzeitig hören willst.",
                  "Switch on the devices below that you want to hear at the same time.");
    }

    hintText = text;
    hintUrl = url;   // Info-Knopf "gedrückt", solange es einen Rat gibt: setzt updateStatus()
}

//==============================================================================
/** Info-Knopf: Hilfe zur Quelle in einem kleinen Fenster, mit Link zum Kabel und "Windows-Sound öffnen". */
void MainComponent::showInfo()
{
    struct InfoContent : public Component
    {
        InfoContent (const String& advice)
        {
            title = L ("Woher kommt der Ton?", "Where does the sound come from?");
            body = L ("Windows spielt deinen PC-Sound auf ein virtuelles Kabel (z. B. „Hi-Fi Cable Input“). "
                      "Audio Splitter nimmt die andere Seite des Kabels auf und spielt sie auf allen eingeschalteten Geräten ab.",
                      "Windows plays your PC sound to a virtual cable (e.g. “Hi-Fi Cable Input”). "
                      "Audio Splitter records the other side of the cable and plays it on all devices you switched on.");
            tip = advice;

            for (auto* b : { &download, &sound })
                addAndMakeVisible (b);
            makeButton (download, false, appIcons::external);
            makeButton (sound, false, appIcons::speaker);
            download.setButtonText (L ("Kabel herunterladen", "Download cable"));
            sound.setButtonText (L ("Windows-Sound öffnen", "Open Windows Sound"));
            download.onClick = [] { URL (downloadUrl).launchInDefaultBrowser(); };
            sound.onClick = [] { Platform::openSoundControlPanel(); };

            const float w = 330.0f - 2.0f * 16.0f;
            int h = 14 + 20 + 6 + (int) fh::wrappedHeight (body, sans (13.0f), w);
            if (tip.isNotEmpty())
                h += 10 + (int) fh::wrappedHeight (tip, sans (13.0f, ds::Weight::semiBold), w);
            setSize (330, h + 14 + 28 + 14);
        }

        void paint (Graphics& g) override
        {
            const auto& t = T();
            auto r = getLocalBounds().toFloat().reduced (16.0f, 14.0f);
            g.setFont (Font (sans (15.0f, ds::Weight::bold)));
            g.setColour (t.textTitle);
            g.drawText (title, r.removeFromTop (20.0f), Justification::centredLeft);
            r.removeFromTop (6.0f);
            r.removeFromTop (fh::drawWrapped (g, body, sans (13.0f), t.textBody, r));
            if (tip.isNotEmpty())
            {
                r.removeFromTop (10.0f);
                fh::drawWrapped (g, tip, sans (13.0f, ds::Weight::semiBold), t.textTitle, r);
            }
        }

        void resized() override
        {
            const int y = getHeight() - 14 - 28;
            download.setBounds (16, y, fh::idealButtonWidth (download), 28);
            sound.setBounds (download.getRight() + 8, y, fh::idealButtonWidth (sound), 28);
        }

        String title, body, tip;
        TextButton download, sound;
    };

    String advice = hintText;
    if (advice.isEmpty() && engine.getSourceState() != SplitterEngine::State::running)
        advice = L ("Gerade kommt kein Ton an: Die gewählte Quelle ist nicht da.", "No sound is arriving right now: the chosen source isn't there.");

    CallOutBox::launchAsynchronously (std::make_unique<InfoContent> (advice), infoButton.getScreenBounds(), nullptr);
}

//==============================================================================
void MainComponent::timerCallback()
{
    const auto now = Time::getMillisecondCounterHiRes();
    const double dt = jlimit (0.0, 0.2, (now - lastTick) * 0.001);
    lastTick = now;

    for (auto* r : rows)
        r->updateMeter (dt);

    if (++slowCounter % 15 == 0)
        updateStatus();   // alle 0,5 s: Zustände, Latenzen, Sync-Leiste

    if (slowCounter % 60 == 0)
        updateHint();     // z. B. Standardgerät in Windows umgestellt

    // Sprache in der gemeinsamen Faderhaus-Datei geändert (z. B. in Vocal Chain): nachziehen
    if (slowCounter % 45 == 0 && ! engine.isDemo() && lang::sharedSettingsChanged())
    {
        const auto mode = lang::loadSharedMode (lang::modeToString (lang::getMode()));
        if (mode != lang::getMode())
            applyLanguage (mode);
    }

    if (sourceStatus.spin || headLine.spin)
        repaint (0, 0, getWidth(), cardTop + 40);   // Spinner drehen
}

//==============================================================================
Rectangle<int> MainComponent::panelBounds() const
{
    return { cardX, cardTop, cardW, getHeight() - AM::footerH - cardTop };
}

void MainComponent::paint (Graphics& g)
{
    const auto& t = T();
    g.fillAll (t.contentBg);

    // Kopf 64: App-Icon 36, Titel 16/700, Untertitel
    paint::appIcon (g, { 16.0f, 14.0f, (float) AM::appIconHeader, (float) AM::appIconHeader }, paint::App::audioSplitter);
    g.setFont (Font (sans (AM::appTitle, ds::Weight::bold)));
    g.setColour (t.textTitle);
    g.drawText ("Audio Splitter", Rectangle<float> (64.0f, 12.0f, 300.0f, 22.0f), Justification::centredLeft);
    g.setFont (Font (sans (13.0f)));
    g.setColour (t.textLabel);
    g.drawText (L ("Ein Sound, mehrere Geräte gleichzeitig", "One sound, several devices at once"),
                Rectangle<float> (64.0f, 31.0f, 300.0f, 18.0f), Justification::centredLeft, true);

    // Gesamtstatus rechts unter den Fensterknöpfen
    drawDotText (g, headLine.text, { 330.0f, 29.0f, 254.0f, 20.0f }, sans (AM::rowTitle, ds::Weight::bold), t.textTitle,
                 headLine.hasDot, headLine.dot, 8.0f, true, headLine.spin);
    drawDotText (g, headSub.text, { 300.0f, 49.0f, 284.0f, 18.0f }, sans (12.5f), t.textLabel, false, {}, 0.0f, true);

    // Quelle: "Quelle" (600) · das Kabel, auf das Windows ausgibt
    {
        const auto fb = sans (12.5f, ds::Weight::semiBold), fr = sans (12.5f);
        const auto head = L ("Quelle", "Source");
        const float w = fh::textWidth (fb, head);
        g.setFont (Font (fb));
        g.setColour (t.textLabel);
        g.drawText (head, Rectangle<float> (16.0f, 69.0f, w + 2.0f, 18.0f), Justification::centredLeft);
        g.setFont (Font (fr));
        g.drawText (fh::dotSep().trimStart() + L ("das Kabel, auf das Windows ausgibt", "the cable Windows plays to"),
                    Rectangle<float> (16.0f + w + 3.0f, 69.0f, 500.0f, 18.0f), Justification::centredLeft, true);
    }
    drawDotText (g, sourceStatus.text, { (float) infoButton.getRight() + 8.0f, 101.0f, 584.0f - (float) infoButton.getRight() - 8.0f, 18.0f },
                 sans (12.5f), t.textLabel, sourceStatus.hasDot, sourceStatus.dot, 8.0f, true, sourceStatus.spin);

    // Ausgänge in der Karte
    paint::card (g, panelBounds().toFloat());
    {
        const auto fTitle = sans (AM::h3, ds::Weight::bold), fSmall = sans (13.0f);
        const auto title = L ("Ausgänge", "Outputs");
        const float tw = fh::textWidth (fTitle, title);
        g.setFont (Font (fTitle));
        g.setColour (t.textTitle);
        g.drawText (title, Rectangle<float> (28.0f, 153.0f, tw + 2.0f, 22.0f), Justification::centredLeft);
        g.setFont (Font (fSmall));
        g.setColour (t.textLabel);
        g.drawText (L ("hier hörst du gleichzeitig", "you hear all of these at once"),
                    Rectangle<float> (28.0f + tw + 10.0f, 154.0f, 200.0f, 20.0f), Justification::centredLeft, true);

        if (panelStatus.text.isNotEmpty())
        {
            const auto area = Rectangle<float> (300.0f, 154.0f, 272.0f, 20.0f);
            const bool warn = panelStatus.hasDot && panelStatus.dot == t.statusUpd;
            if (warn && panelStatus.text.contains (fh::dotSep()))
            {
                // "● nicht synchron · 14 ms Abstand": erster Teil fett
                const auto first = panelStatus.text.upToFirstOccurrenceOf (fh::dotSep(), false, false);
                const auto rest = panelStatus.text.fromFirstOccurrenceOf (fh::dotSep(), true, false);
                const auto fb = sans (13.0f, ds::Weight::bold);
                const float rw = fh::textWidth (fSmall, rest) + 1.0f, fw = fh::textWidth (fb, first) + 1.0f;
                g.setFont (Font (fSmall));
                g.setColour (t.textLabel);
                g.drawText (rest, area.withLeft (area.getRight() - rw), Justification::centredLeft);
                drawDotText (g, first, area.withRight (area.getRight() - rw).withLeft (area.getRight() - rw - fw - 20.0f), fb, t.textTitle,
                             true, panelStatus.dot, 8.0f, true);
            }
            else
                drawDotText (g, panelStatus.text, area, fSmall, panelStatus.hasDot ? t.textBody : t.textLabel,
                             panelStatus.hasDot, panelStatus.dot, 8.0f, true, panelStatus.spin);
        }
    }

    // Zwischenüberschrift des Aus-Bereichs: "Aus · 2 Geräte" + Linie bis zum Rand
    if (! offHeaderArea.isEmpty())
    {
        const int n = offList->rows.size();
        const auto text = n == 1 ? L ("Aus · 1 Gerät", "Off · 1 device")
                                 : L ("Aus · {0} Geräte", "Off · {0} devices").replace ("{0}", String (n));
        const auto f = sans (12.5f, ds::Weight::semiBold);
        const auto area = offHeaderArea.toFloat();
        const float w = fh::textWidth (f, text) + 2.0f;
        g.setFont (Font (f));
        g.setColour (t.textLabel);
        g.drawText (text, area.withWidth (w), Justification::centredLeft);
        paint::line (g, area.getX() + w + 10.0f, area.getRight(), std::round (area.getCentreY()));
    }

    // Warnung unter der Liste: welches Gerät per Versatz verzögert werden soll
    if (! syncHintArea.isEmpty())
    {
        const auto r = syncHintArea.toFloat();
        g.setColour (paint::hintBackground (paint::Tone::warning));
        g.fillRoundedRectangle (r, 10.0f);
        paint::statusDot (g, { r.getX() + 15.5f, r.getY() + 19.0f }, t.statusUpd);
        AttributedString s;
        s.setWordWrap (AttributedString::byWord);
        s.setLineSpacing (jmax (0.0f, AM::rowTitle * 1.4f - Font (sans (AM::rowTitle)).getHeight()));
        s.append (syncHint[0], Font (sans (AM::rowTitle)), t.textBody);
        s.append (syncHint[1], Font (sans (AM::rowTitle, ds::Weight::bold)), t.textTitle);
        s.append (syncHint[2], Font (sans (AM::rowTitle)), t.textBody);
        TextLayout l;
        l.createLayout (s, r.getWidth() - 28.0f - 16.0f);
        l.draw (g, { r.getX() + 28.0f, r.getY() + 10.0f, r.getWidth() - 44.0f, l.getHeight() + 2.0f });
    }

    // Fuß: Labels "Darstellung", "Sprache", Version rechts
    {
        const auto y = (float) footerRow2.getY();
        g.setFont (Font (sans (13.0f)));
        g.setColour (t.textLabel);
        g.drawText (L ("Darstellung", "Appearance"), Rectangle<float> (16.0f, y, (float) themeSegment.getX() - 24.0f, 30.0f), Justification::centredLeft, true);
        g.drawText (L ("Sprache", "Language"), Rectangle<float> ((float) themeSegment.getRight() + 18.0f, y,
                                                                 (float) languageBox.getX() - (float) themeSegment.getRight() - 24.0f, 30.0f),
                    Justification::centredLeft, true);
        g.setFont (Font (sans (12.5f)));
        g.drawText ("v" + JUCEApplication::getInstance()->getApplicationVersion(), Rectangle<float> (484.0f, y, 100.0f, 30.0f),
                    Justification::centredRight);
    }
}

void MainComponent::resized()
{
    // Fensterknöpfe 40 × 32 oben rechts
    closeButton.setBounds (getWidth() - AM::winBtnW, 0, AM::winBtnW, AM::winBtnH);
    minimiseButton.setBounds (closeButton.getX() - AM::winBtnW, 0, AM::winBtnW, AM::winBtnH);

    // Quelle: Auswahl füllt · Info 28 · Status (Breite nach Text)
    {
        const auto f = sans (12.5f);
        const int statusW = (int) std::ceil (fh::textWidth (f, sourceStatus.text)) + (sourceStatus.spin ? 21 : 15);
        const int infoX = 584 - statusW - 12 - 28;
        infoButton.setBounds (infoX, 96, 28, 28);
        sourceBox.setBounds (16, 93, infoX - 12 - 16, M::inputH);
    }

    // Fuß 84: Schalter-Zeile, darunter Darstellung (Segment), Sprache (Auswahl), Version
    const int footTop = getHeight() - AM::footerH;
    autostartToggle.setBounds (16, footTop + 11, fh::FhLookAndFeel::toggleWidth (autostartToggle), 20);
    backgroundToggle.setBounds (206, footTop + 11, jmin (378, fh::FhLookAndFeel::toggleWidth (backgroundToggle)), 20);
    footerRow2 = { 16, footTop + 42, 568, 30 };
    const int labelW = (int) std::ceil (fh::textWidth (sans (13.0f), L ("Darstellung", "Appearance"))) + 18;
    themeSegment.setBounds (16 + labelW, footerRow2.getY(), themeSegment.idealWidth(), 30);
    const int langLabelW = (int) std::ceil (fh::textWidth (sans (13.0f), L ("Sprache", "Language"))) + 18;
    languageBox.setBounds (themeSegment.getRight() + 18 + langLabelW, footerRow2.getY(), 140, 30);

    layoutList();
}

void MainComponent::layoutList (bool animate)
{
    const int bottom = panelBounds().getBottom() - 12;
    int top = syncY + AM::timelineH + listGap;
    syncBar->setBounds (syncX, syncY, syncW, AM::timelineH);

    if (sourceHint->isVisible())
    {
        const int h = sourceHint->getHeightForWidth (syncW);
        sourceHint->setBounds (syncX, syncY, syncW, h);
        top = syncY + h + 10;
    }

    // Warnung (nicht synchron) unter der Liste
    int hintH = 0;
    if (syncHint[0].isNotEmpty())
    {
        AttributedString s;
        s.setWordWrap (AttributedString::byWord);
        s.append (syncHint[0] + syncHint[1] + syncHint[2], Font (sans (AM::rowTitle)));
        TextLayout l;
        l.createLayout (s, (float) contentW - 44.0f);
        hintH = (int) std::ceil (l.getHeight()) + 20;
    }

    // Eingeschaltete fest oben (scrollen nur, wenn sie allein nicht passen), darunter "Aus · N Geräte" + ausgeschaltete.
    onList->layout (animate);
    offList->layout (animate);

    const int reserve = hintH > 0 ? hintH + 14 : 0;
    const int avail = bottom - top - reserve;
    const int onH = onList->contentHeight();
    const bool anyOff = ! offList->rows.isEmpty();
    const int header = anyOff ? offHeaderH : 0;
    const int onVisible = anyOff ? jmin (onH, jmax (0, avail - header - jmin (offList->contentHeight(), rowH)))
                                 : jmin (onH, avail);

    onViewport.setBounds (cardX, top, cardW, onVisible);
    offHeaderArea = anyOff ? Rectangle<int> (contentX, top + onVisible + 4, contentW, header - 4) : Rectangle<int>();
    const int offTop = top + onVisible + header;
    const int offH = anyOff ? jmin (offList->contentHeight(), jmax (0, bottom - reserve - offTop)) : 0;
    offViewport.setBounds (cardX, offTop, cardW, offH);

    syncHintArea = hintH > 0 ? Rectangle<int> (contentX, (anyOff ? offTop + offH : top + onVisible) + 14, contentW, hintH) : Rectangle<int>();
    repaint (panelBounds());
}

void MainComponent::mouseDown (const MouseEvent& e)
{
    // Fenster am Kopf und am Fuß verschieben - wie an einer Titelleiste
    if (e.y < cardTop || e.y > panelBounds().getBottom())
        if (auto* peer = getPeer())
            Platform::startWindowDrag (peer->getNativeHandle());
}
