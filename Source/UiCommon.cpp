#include "UiCommon.h"
#include "DeviceText.h"

using namespace juce;
using fh::T;
using fh::sans;
namespace paint = fh::paint;

//==============================================================================
AppLookAndFeel::AppLookAndFeel()
{
    setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
}

int AppLookAndFeel::getSliderThumbRadius (Slider& s)
{
    if (s.getProperties()[appProps::capSlider])
        return AM::sliderThumb / 2;
    return FhLookAndFeel::getSliderThumbRadius (s);
}

void AppLookAndFeel::drawLinearSlider (Graphics& g, int x, int y, int width, int height, float sliderPos, float minPos,
                                       float maxPos, Slider::SliderStyle style, Slider& s)
{
    if (! s.getProperties()[appProps::capSlider])
    {
        FhLookAndFeel::drawLinearSlider (g, x, y, width, height, sliderPos, minPos, maxPos, style, s);
        return;
    }

    // x/width sind um den Griff-Radius eingerückt (getSliderThumbRadius): das ist die sichtbare Spur
    const float half = (float) AM::sliderThumb * 0.5f;
    const auto area = Rectangle<float> ((float) x - half, (float) y, (float) width + 2.0f * half, (float) height);
    const float fraction = width > 0 ? (sliderPos - (float) x) / (float) width : 0.0f;
    float zero = -1.0f;
    if (s.getProperties()[appProps::zeroTick] && width > 0)
        zero = ((float) s.getPositionOfValue (0.0) - (float) x) / (float) width;
    const bool dim = (bool) s.getProperties()[appProps::dimmed] || ! s.isEnabled();
    paint::slider (g, area, fraction, zero, ! dim, s.hasKeyboardFocus (false));
}

void makeCapSlider (Slider& s, bool zeroTick)
{
    s.setSliderStyle (Slider::LinearHorizontal);
    s.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    s.getProperties().set (appProps::capSlider, true);
    s.getProperties().set (appProps::zeroTick, zeroTick);
    s.setPaintingIsUnclipped (true);   // Fokusring des Griffs
    s.setMouseCursor (MouseCursor::PointingHandCursor);
}

//==============================================================================
void makeAppCombo (ComboBox& box, bool split)
{
    box.getProperties().set (appProps::comboApp, true);
    box.getProperties().set (appProps::comboSplit, split);
    box.setMouseCursor (MouseCursor::PointingHandCursor);
    box.setPaintingIsUnclipped (true);
}

void AppLookAndFeel::drawComboBox (Graphics& g, int width, int height, bool down, int bx, int by, int bw, int bh, ComboBox& box)
{
    auto& p = box.getProperties();
    if (! p.contains (appProps::comboApp))
    {
        FhLookAndFeel::drawComboBox (g, width, height, down, bx, by, bw, bh, box);
        return;
    }

    // Handoff §2 "Auswahlfelder": gefüllt, Radius 9, erster Teil fett, Rest "· …" in textLabel, Fehler 1,5-px-Ring
    const auto& t = T();
    const auto r = Rectangle<float> ((float) width, (float) height);
    const auto st = ! box.isEnabled() ? paint::State::normal
                  : (down || box.isPopupActive()) ? paint::State::pressed
                  : box.isMouseOver (true) ? paint::State::hover : paint::State::normal;
    const bool error = (bool) p[appProps::comboError];

    if (! box.isEnabled())
        g.beginTransparencyLayer (0.45f);

    paint::fill (g, r, M::inputRadius, st);
    if (error)
    {
        g.setColour (t.statusErr);
        g.drawRoundedRectangle (r.reduced (0.75f), M::inputRadius, 1.5f);
    }

    const auto chevron = Rectangle<float> (14.0f, 14.0f).withPosition (r.getRight() - 12.0f - 14.0f, r.getCentreY() - 7.0f);
    paint::icon (g, ds::Icon::chevronDown, chevron, t.textLabel);

    String first, second;
    const auto text = box.getText().isNotEmpty() ? box.getText() : box.getTextWhenNothingSelected();
    const auto extra = p[appProps::comboExtra].toString();
    if (p[appProps::comboSplit] && box.getText().isNotEmpty())
    {
        const auto label = splitter::splitDeviceName (text);
        first = label.name;
        const auto more = extra.isNotEmpty() ? extra : label.driver;
        if (more.isNotEmpty())
            second = String::fromUTF8 ("  \xc2\xb7 ") + more;
    }
    else
        first = text;

    const auto area = Rectangle<float> (12.0f, 0.0f, chevron.getX() - 10.0f - 12.0f, r.getHeight());
    const auto strong = sans (13.5f, ds::Weight::semiBold), soft = sans (13.5f);
    const bool placeholder = box.getText().isEmpty();
    const float w1 = jmin (area.getWidth(), fh::textWidth (strong, first) + 1.0f);

    g.setFont (Font (strong));
    g.setColour (placeholder ? t.textLabel : t.textTitle);
    g.drawText (first, area.withWidth (w1), Justification::centredLeft, true);

    if (second.isNotEmpty() && w1 < area.getWidth() - 20.0f)
    {
        g.setFont (Font (soft));
        g.setColour (error && extra.isNotEmpty() ? t.dangerInk : t.textLabel);
        g.drawText (second, area.withTrimmedLeft (w1), Justification::centredLeft, true);
    }

    if (! box.isEnabled())
        g.endTransparencyLayer();

    if (box.hasKeyboardFocus (true))
        paint::focusRing (g, r, M::inputRadius);
}

void AppLookAndFeel::positionComboBoxText (ComboBox& box, Label& label)
{
    if (box.getProperties().contains (appProps::comboApp))
    {
        label.setBounds ({});   // Text zeichnet drawComboBox selbst
        return;
    }
    FhLookAndFeel::positionComboBoxText (box, label);
}

//==============================================================================
AppIconButton::AppIconButton (const String& tooltip, const char* d, float size, bool fill)
    : Button (tooltip), svg (d), iconSize (size), fillWhenOn (fill)
{
    setTooltip (tooltip);
    setMouseCursor (MouseCursor::PointingHandCursor);
    setPaintingIsUnclipped (true);
}

void AppIconButton::paintButton (Graphics& g, bool over, bool down)
{
    const auto& t = T();
    const auto r = getLocalBounds().toFloat();
    const float side = jmin (r.getWidth(), r.getHeight());
    const auto box = Rectangle<float> (side, side).withCentre (r.getCentre());
    const bool on = getToggleState() && fillWhenOn;

    if (on || down)
    {
        g.setColour (down ? t.fillPress : t.fill);
        g.fillEllipse (box);
    }
    else if (over && isEnabled())
    {
        g.setColour (t.fillSoft);
        g.fillEllipse (box);
    }

    auto ink = t.textLabel;
    if (! isEnabled())
        ink = ink.withMultipliedAlpha (0.45f);

    paint::svgIcon (g, svg, Rectangle<float> (iconSize, iconSize).withCentre (box.getCentre()), ink);

    if (hasKeyboardFocus (false) && isShowing())
        paint::focusRing (g, box, side * 0.5f);
}

//==============================================================================
DeviceSwitch::DeviceSwitch()
{
    setMouseCursor (MouseCursor::PointingHandCursor);
    setPaintingIsUnclipped (true);
}

//==============================================================================
void MiniMeter::setActive (bool a)
{
    if (active != a)
    {
        active = a;
        if (! a)
            level = {};
        repaint();
    }
}

void MiniMeter::setLevels (float left, float right, double dt)
{
    const float fall = (float) std::pow (10.0, -30.0 * dt / 20.0);   // 30 dB/s abklingen
    level[0] = jmax (left, level[0] * fall);
    level[1] = jmax (right, level[1] * fall);
    repaint();
}

void MiniMeter::paint (Graphics& g)
{
    // Handoff §4: 12 × 26 Display (dunkel), zwei Balken; Füllung grün bis −12, gelb bis −3, rot darüber
    const auto r = getLocalBounds().toFloat();
    paint::display (g, r, 3.0f);

    const auto inner = r.reduced (3.0f, 3.0f);
    const float barW = (inner.getWidth() - 2.0f) * 0.5f;

    for (int ch = 0; ch < 2; ++ch)
    {
        const auto bar = Rectangle<float> (inner.getX() + (float) ch * (barW + 2.0f), inner.getY(), barW, inner.getHeight());
        g.setColour (fh::apps::meterOff.withMultipliedAlpha (2.0f));
        g.fillRoundedRectangle (bar, 1.0f);

        if (! active)
            continue;

        const float lv = level[(size_t) ch];
        const float db = lv > 0.001f ? 20.0f * std::log10 (lv) : -60.0f;
        const float frac = jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        if (frac <= 0.0f)
            continue;

        const auto colour = db > -3.0f ? fh::apps::meterRed : db > -12.0f ? fh::apps::meterYellow : fh::apps::meterGreen;
        g.setColour (colour);
        g.fillRoundedRectangle (bar.withTop (bar.getBottom() - bar.getHeight() * frac), 1.0f);
    }
}

//==============================================================================
WindowButton::WindowButton (bool isClose) : Button (isClose ? "close" : "minimise"), close (isClose)
{
    setTooltip (isClose ? L ("Schließen", "Close") : L ("Minimieren", "Minimise"));
    setWantsKeyboardFocus (false);
}

void WindowButton::paintButton (Graphics& g, bool over, bool down)
{
    const auto& t = T();
    const auto r = getLocalBounds().toFloat();
    auto ink = t.textLabel;

    if (close && (over || down))
    {
        g.setColour (Colour (down ? 0xFFB22A1E : 0xFFC42B1C));   // wie Windows: Schließen rot
        g.fillRect (r);
        ink = Colours::white;
    }
    else if (over || down)
    {
        g.setColour (down ? t.fillPress : t.fillHover);
        g.fillRect (r);
    }

    paint::svgIcon (g, close ? "M5.5 5.5l9 9 M14.5 5.5l-9 9" : "M4.5 10h11", Rectangle<float> (12.0f, 12.0f).withCentre (r.getCentre()),
                    ink, 1.1f * 20.0f / 12.0f);
}

//==============================================================================
Segment::Segment()
{
    setWantsKeyboardFocus (true);
    setPaintingIsUnclipped (true);
    setMouseCursor (MouseCursor::PointingHandCursor);
}

void Segment::setOptions (const StringArray& o) { options = o; repaint(); }

void Segment::setSelected (int i, NotificationType n)
{
    i = jlimit (0, jmax (0, options.size() - 1), i);
    if (i == selected)
        return;
    selected = i;
    repaint();
    if (n != dontSendNotification && onChange)
        onChange (i);
}

float Segment::tabWidth (int i) const
{
    return std::ceil (fh::textWidth (sans (M::segText, ds::Weight::semiBold), options[i])) + 2.0f * 11.0f;
}

int Segment::idealWidth() const
{
    float w = 2.0f * (float) M::segPad;
    for (int i = 0; i < options.size(); ++i)
        w += tabWidth (i) + (i > 0 ? (float) M::segGap : 0.0f);
    return (int) std::ceil (w);
}

Rectangle<float> Segment::tabArea (int index) const
{
    float x = (float) M::segPad;
    for (int i = 0; i < index; ++i)
        x += tabWidth (i) + (float) M::segGap;
    return { x, (float) M::segPad, tabWidth (index), (float) getHeight() - 2.0f * (float) M::segPad };
}

int Segment::tabAt (Point<float> p) const
{
    for (int i = 0; i < options.size(); ++i)
        if (tabArea (i).expanded (1.0f, 3.0f).contains (p))
            return i;
    return -1;
}

void Segment::paint (Graphics& g)
{
    const auto& t = T();
    const auto track = Rectangle<float> (0.0f, 0.0f, (float) idealWidth(), (float) getHeight());
    g.setColour (t.fill);
    g.fillRoundedRectangle (track, M::segTrackRadius);

    for (int i = 0; i < options.size(); ++i)
    {
        const auto r = tabArea (i);
        const bool sel = i == selected;
        if (sel)
        {
            Path p;
            p.addRoundedRectangle (r, M::segTabRadius);
            DropShadow (t.segSelectedShadow, 3, { 0, 1 }).drawForPath (g, p);
            g.setColour (t.segSelected);
            g.fillPath (p);
        }
        else if (i == hover)
        {
            g.setColour (t.fillSoft);
            g.fillRoundedRectangle (r, M::segTabRadius);
        }
        g.setColour (t.textTitle);
        g.setFont (Font (sans (M::segText, sel ? ds::Weight::semiBold : ds::Weight::medium)));
        g.drawText (options[i], r, Justification::centred, false);
    }

    if (hasKeyboardFocus (false))
        paint::focusRing (g, track, M::segTrackRadius);
}

void Segment::mouseMove (const MouseEvent& e)  { const int h = tabAt (e.position); if (h != hover) { hover = h; repaint(); } }
void Segment::mouseExit (const MouseEvent&)    { hover = -1; repaint(); }

void Segment::mouseDown (const MouseEvent& e)
{
    if (const int i = tabAt (e.position); i >= 0)
        setSelected (i, sendNotificationSync);
}

bool Segment::keyPressed (const KeyPress& k)
{
    if (k == KeyPress::leftKey)  { setSelected (selected - 1, sendNotificationSync); return true; }
    if (k == KeyPress::rightKey) { setSelected (selected + 1, sendNotificationSync); return true; }
    return false;
}
