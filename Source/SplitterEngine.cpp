#include "SplitterEngine.h"
#include "Platform.h"
#include "Lang.h"
#include <map>

using namespace juce;

namespace
{
    double nowSeconds() { return Time::getMillisecondCounterHiRes() * 0.001; }

    /** Text in der letzten Klammer, z.B. "VB-Audio Hi-Fi Cable" aus "Hi-Fi Cable Output (VB-Audio Hi-Fi Cable)". */
    String bracketPart (const String& name)
    {
        const int open = name.lastIndexOfChar ('(');
        return open < 0 ? String() : name.substring (open + 1).upToLastOccurrenceOf (")", false, false).trim();
    }

    String describeState (SplitterEngine::State s)
    {
        switch (s)
        {
            // nur fürs Protokoll (Logdatei), nicht in der Oberfläche
            case SplitterEngine::State::off:      return "off";
            case SplitterEngine::State::missing:  return "missing";
            case SplitterEngine::State::starting: return "starting";
            case SplitterEngine::State::running:  return "running";
            case SplitterEngine::State::failed:   return "failed";
        }
        return {};
    }

    constexpr double retryAfterFailureMs = 10000.0;
}

//==============================================================================
class SplitterEngine::Output : public AudioIODeviceCallback
{
public:
    Output (const String& name, std::atomic<bool>& silentFlag) : forceSilent (silentFlag)
    {
        settings.name = name;
        applySettings();
    }

    void applySettings()
    {
        gain.store (settings.muted ? 0.0f : Decibels::decibelsToGain (settings.gainDb, -100.0f));
        buffer.setExtraDelayMs (settings.delayMs);
    }

    void audioDeviceAboutToStart (AudioIODevice* d) override
    {
        rate = d->getCurrentSampleRate();
        block = d->getCurrentBufferSizeSamples();
        buffer.prepareOutput (rate, block);
        smoothGain.reset (rate, 0.05);
        smoothGain.setCurrentAndTargetValue (0.0f);   // sanft einblenden
        accepting.store (true);
    }

    void audioDeviceStopped() override         { accepting.store (false); }

    void audioDeviceError (const String& e) override
    {
        Logger::writeToLog ("Ausgang " + settings.name + ": " + e);
        failed.store (true);
    }

    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut,
                                           int numSamples, const AudioIODeviceCallbackContext&) override
    {
        const double now = nowSeconds();
        smoothGain.setTargetValue (forceSilent.load() ? 0.0f : gain.load());

        float peakL = 0.0f, peakR = 0.0f;

        for (int done = 0; done < numSamples;)
        {
            const int n = jmin (tmpSize, numSamples - done);
            buffer.read (tmpL, tmpR, n, now);
            tap.push (tmpL, n, now * 1000.0);

            for (int i = 0; i < n; ++i)
            {
                const float g = smoothGain.getNextValue();
                tmpL[i] *= g;
                tmpR[i] *= g;
                peakL = jmax (peakL, std::abs (tmpL[i]));
                peakR = jmax (peakR, std::abs (tmpR[i]));
            }

            for (int ch = 0; ch < numOut; ++ch)
            {
                if (out[ch] == nullptr)
                    continue;

                auto* dest = out[ch] + done;

                if (numOut == 1)
                {
                    for (int i = 0; i < n; ++i)
                        dest[i] = 0.5f * (tmpL[i] + tmpR[i]);
                }
                else if (ch < 2)
                {
                    FloatVectorOperations::copy (dest, ch == 0 ? tmpL : tmpR, n);
                }
                else
                {
                    FloatVectorOperations::clear (dest, n);   // Surround-Geräte: nur vorne links/rechts
                }
            }

            done += n;
        }

        peak[0].store (jmax (peak[0].load(), peakL));
        peak[1].store (jmax (peak[1].load(), peakR));
    }

    OutputSettings settings;
    std::unique_ptr<AudioIODevice> device;
    DriftBuffer buffer;

    std::atomic<bool> accepting { false }, failed { false };
    std::atomic<float> gain { 1.0f };
    std::array<std::atomic<float>, 2> peak {};

    // nur Message-Thread
    State state = State::off;
    String error;
    double rate = 0.0;
    int block = 0;
    double deviceLatencyMs = 0.0;   // Latenz des Geräts selbst (WASAPI), beim Öffnen gemessen
    double retryAt = 0.0;
    int loggedUnderruns = 0, loggedOverruns = 0;

    TapRecorder tap;   // Fehlersuche: Signal vor der Lautstärke

private:
    static constexpr int tmpSize = 1024;
    float tmpL[tmpSize] {}, tmpR[tmpSize] {};
    SmoothedValue<float> smoothGain;
    std::atomic<bool>& forceSilent;
};

//==============================================================================
/** Feste Geräte für Bilder und Tests (--state ...). Einstellungen liegen wie sonst in den Output-Objekten,
    nur Zustände, Latenzen und Pegel kommen von hier. Gerätenamen sind so, wie Windows sie liefert. */
struct SplitterEngine::Demo
{
    struct Device
    {
        OutputStatus status;          // latencyMs = Puffer ohne Versatz
        bool loopback = false;
        float levelL = 0.0f, levelR = 0.0f;
    };

    StringArray sources, outputs;
    std::map<String, Device> devices;

    static OutputStatus playing (double rate, double bufferMs)
    {
        OutputStatus s;
        s.state = State::running;
        s.sampleRate = rate;
        s.blockSize = 480;
        s.latencyMs = bufferMs;
        s.targetMs = bufferMs;
        s.deviceLatencyMs = 10.0;
        return s;
    }

    /** Anteil der Pegelanzeige (0..1) -> linearer Pegel (Anzeige: -60..0 dB). */
    static float level (float fraction) { return Decibels::decibelsToGain (-60.0f + 60.0f * fraction); }
};

void SplitterEngine::startDemo (DemoScene scene)
{
    // alles Echte schließen, die Engine öffnet ab jetzt nichts mehr
    stopTimer();
    closeSource();

    for (auto& o : outputs)
        if (o->device != nullptr)
        {
            o->device->stop();
            o->device->close();
            o->device = nullptr;
        }

    {
        const ScopedLock sl (outputLock);
        outputs.clear();
    }

    demo = std::make_unique<Demo>();

    const String cable = "Hi-Fi Cable Output (VB-Audio Hi-Fi Cable)";
    const String line = "Line (AG06/AG03)", monitor = "VA2407 Series (NVIDIA High Definition Audio)",
                 monitor2 = monitor + " (2)", monitor3 = monitor + " (3)", realtek = "Realtek Digital Output (Realtek(R) Audio)",
                 cableIn = "Hi-Fi Cable Input (VB-Audio Hi-Fi Cable)";

    demo->sources = scene == DemoScene::noSource ? StringArray { "Line In (AG06/AG03)" }
                                                 : StringArray { cable, "Line In (AG06/AG03)" };

    auto add = [this] (const String& name, bool enabled, float gainDb, double delayMs, OutputStatus st,
                       float levelL = 0.0f, float levelR = 0.0f, bool loopback = false)
    {
        demo->outputs.add (name);
        demo->devices[name] = { st, loopback, Demo::level (levelL), Demo::level (levelR) };
        auto& o = findOrCreate (name);
        o.settings.enabled = enabled;
        o.settings.gainDb = gainDb;
        o.settings.delayMs = delayMs;
        o.applySettings();
    };

    // Gesamtlatenz = Puffer + Versatz + 10 ms Gerät
    switch (scene)
    {
        case DemoScene::running:
            add (line,     true,  0.0f,  0.0, Demo::playing (44100.0, 27.0), 0.62f, 0.58f);   // 37 ms
            add (monitor,  true,  0.0f, 12.0, Demo::playing (48000.0, 18.0), 0.70f, 0.66f);   // 40 ms
            add (monitor2, true, -4.5f,  0.0, Demo::playing (48000.0, 30.0), 0.48f, 0.44f);   // 40 ms
            add (realtek,  true,  0.0f,  0.0, Demo::playing (48000.0, 31.0), 0.66f, 0.63f);   // 41 ms
            add (monitor3, false, 0.0f,  0.0, {});
            break;

        case DemoScene::outOfSync:   // Prüfbild: gelbe Sync-Leiste und ein sehr langer Gerätename
            add (line,     true,  0.0f,  0.0, Demo::playing (44100.0, 22.0), 0.62f, 0.58f);   // 32 ms
            add ("Speakers with a very long manufacturer name (Realtek(R) High Definition Audio with a long driver name) (4)",
                 true, -12.0f, 0.0, Demo::playing (48000.0, 36.0), 0.55f, 0.52f);           // 46 ms
            add (realtek,  true,  0.0f,  0.0, Demo::playing (48000.0, 30.0), 0.66f, 0.63f);   // 40 ms
            break;

        case DemoScene::deviceError:
        {
            OutputStatus failed;
            failed.state = State::failed;
            failed.error = L ("Gerät lässt sich nicht öffnen (wird von einem anderen Programm exklusiv benutzt?)",
                              "Device can't be opened (is another program using it exclusively?)");
            add (line,     true,  0.0f,  0.0, Demo::playing (44100.0, 27.0), 0.62f, 0.58f);   // 37 ms
            add (monitor,  true,  0.0f,  0.0, Demo::playing (48000.0, 30.0), 0.70f, 0.66f);   // 40 ms
            add (monitor2, true,  0.0f,  0.0, failed);
            add (cableIn,  false, 0.0f,  0.0, {}, 0.0f, 0.0f, true);
            add (monitor3, false, 0.0f,  0.0, {});
            break;
        }

        case DemoScene::noSource:
            add (line,     true,  0.0f,  0.0, Demo::playing (44100.0, 27.0));
            add (monitor,  true,  0.0f,  0.0, Demo::playing (48000.0, 30.0));
            add (monitor2, true, -4.5f,  0.0, Demo::playing (48000.0, 30.0));
            add (realtek,  true,  0.0f,  0.0, Demo::playing (48000.0, 31.0));
            add (monitor3, false, 0.0f,  0.0, {});
            break;

        case DemoScene::starting:
        {
            OutputStatus starting;
            starting.state = State::starting;
            add (line,     true,  0.0f,  0.0, starting);
            add (monitor,  true,  0.0f,  0.0, starting);
            add (monitor2, true, -4.5f,  0.0, starting);
            add (realtek,  true,  0.0f,  0.0, starting);
            add (monitor3, false, 0.0f,  0.0, {});
            break;
        }

        case DemoScene::none:
            break;
    }

    sourceName = cable;
    sourceRate = 48000.0;
    sourceState = scene == DemoScene::noSource ? State::missing
                : scene == DemoScene::starting ? State::starting
                                               : State::running;
    sendChangeMessage();
}

//==============================================================================
SplitterEngine::SplitterEngine()
{
    deviceType.reset (AudioIODeviceType::createAudioIODeviceType_WASAPI (WASAPIDeviceMode::shared));

    if (deviceType != nullptr)
    {
        deviceType->scanForDevices();
        deviceType->addListener (this);
    }

    startTimer (2000);
}

SplitterEngine::~SplitterEngine()
{
    shutdown();
}

void SplitterEngine::shutdown()
{
    demo = nullptr;
    stopTimer();

    if (deviceType != nullptr)
        deviceType->removeListener (this);

    closeSource();

    for (auto& o : outputs)
        if (o->device != nullptr)
        {
            o->device->stop();
            o->device->close();
            o->device = nullptr;
        }
}

//==============================================================================
StringArray SplitterEngine::getSourceNames() const
{
    if (demo != nullptr)
        return demo->sources;

    return deviceType != nullptr ? deviceType->getDeviceNames (true) : StringArray();
}

StringArray SplitterEngine::getOutputNames() const
{
    if (demo != nullptr)
        return demo->outputs;

    return deviceType != nullptr ? deviceType->getDeviceNames (false) : StringArray();
}

bool SplitterEngine::looksLikeVirtualCable (const String& name)
{
    for (auto* word : { "CABLE", "VB-Audio", "Voicemeeter", "Virtual", "VAIO", "BlackHole" })
        if (name.containsIgnoreCase (word))
            return true;

    return false;
}

String SplitterEngine::suggestSource (const StringArray& names)
{
    for (auto* preferred : { "Hi-Fi Cable", "CABLE-A", "CABLE-B", "CABLE-C", "CABLE-D" })
        for (auto& n : names)
            if (n.containsIgnoreCase (preferred))
                return n;

    // irgendein anderes virtuelles Kabel - aber nicht das normale VB-CABLE (das ist für Vocal Chain/Discord)
    for (auto& n : names)
        if (looksLikeVirtualCable (n) && ! n.containsIgnoreCase ("VB-Audio Virtual Cable"))
            return n;

    return {};
}

bool SplitterEngine::isSourceLoopback (const String& outputName) const
{
    if (demo != nullptr)
        return demo->devices.count (outputName) > 0 && demo->devices.at (outputName).loopback;

    if (sourceName.isEmpty())
        return false;

    const auto a = bracketPart (sourceName), b = bracketPart (outputName);
    return a.isNotEmpty() && a == b && looksLikeVirtualCable (sourceName);
}

//==============================================================================
void SplitterEngine::setSource (const String& name)
{
    if (name == sourceName && sourceDevice != nullptr)
        return;

    if (demo != nullptr)
    {
        sourceName = name;
        sourceState = name.isEmpty() ? State::off : demo->sources.contains (name) ? State::running : State::missing;
        sendChangeMessage();
        return;
    }

    sourceName = name;
    closeSource();
    openSource();

    // auf das Kabel der Quelle auszugeben wäre eine Rückkopplung -> solche Ausgänge abschalten
    for (auto& o : outputs)
        if (o->settings.enabled && isSourceLoopback (o->settings.name))
            o->settings.enabled = false;

    maintainDevices();
    sendChangeMessage();
}

void SplitterEngine::openSource()
{
    sourceError.clear();
    sourceFailed.store (false);

    if (sourceName.isEmpty() || deviceType == nullptr)
    {
        sourceState = State::off;
        return;
    }

    if (! getSourceNames().contains (sourceName))
    {
        sourceState = State::missing;
        return;
    }

    sourceDevice.reset (deviceType->createDevice ({}, sourceName));

    if (sourceDevice == nullptr)
    {
        sourceState = State::failed;
        sourceError = L ("Gerät lässt sich nicht öffnen", "Device can't be opened");
        return;
    }

    BigInteger inputs;
    inputs.setRange (0, jmin (2, jmax (1, sourceDevice->getInputChannelNames().size())), true);

    const auto error = sourceDevice->open (inputs, {}, 0.0, 0);

    if (error.isNotEmpty())
    {
        Logger::writeToLog ("Quelle " + sourceName + ": " + error);
        sourceDevice = nullptr;
        sourceState = State::failed;
        sourceError = error;
        return;
    }

    sourceRate = sourceDevice->getCurrentSampleRate();
    sourceDevice->start (this);
    sourceState = State::running;

    Logger::writeToLog ("Quelle offen: " + sourceName + ", " + String (sourceRate) + " Hz, Block "
                        + String (sourceDevice->getCurrentBufferSizeSamples()));
}

void SplitterEngine::closeSource()
{
    if (sourceDevice != nullptr)
    {
        sourceDevice->stop();
        sourceDevice->close();
        sourceDevice = nullptr;
    }

    sourceState = sourceName.isEmpty() ? State::off : State::missing;
}

float SplitterEngine::getAndResetSourcePeak (int channel)
{
    return sourcePeak[(size_t) jlimit (0, 1, channel)].exchange (0.0f);
}

//==============================================================================
// Audio-Thread der Quelle

void SplitterEngine::audioDeviceAboutToStart (AudioIODevice* device)
{
    const ScopedLock sl (outputLock);

    for (auto& o : outputs)
        o->buffer.setSourceRate (device->getCurrentSampleRate());
}

void SplitterEngine::audioDeviceStopped()
{
    const ScopedLock sl (outputLock);

    for (auto& o : outputs)
        o->buffer.setSourceRate (0.0);
}

void SplitterEngine::audioDeviceError (const String& message)
{
    Logger::writeToLog ("Quelle: " + message);
    sourceFailed.store (true);
}

void SplitterEngine::audioDeviceIOCallbackWithContext (const float* const* input, int numIn, float* const* output, int numOut,
                                                       int numSamples, const AudioIODeviceCallbackContext&)
{
    for (int ch = 0; ch < numOut; ++ch)
        if (output[ch] != nullptr)
            FloatVectorOperations::clear (output[ch], numSamples);

    if (numIn <= 0 || input[0] == nullptr)
        return;

    const float* left = input[0];
    const float* right = (numIn > 1 && input[1] != nullptr) ? input[1] : left;

    const auto l = FloatVectorOperations::findMinAndMax (left, numSamples);
    const auto r = FloatVectorOperations::findMinAndMax (right, numSamples);
    sourcePeak[0].store (jmax (sourcePeak[0].load(), l.getEnd(), -l.getStart()));
    sourcePeak[1].store (jmax (sourcePeak[1].load(), r.getEnd(), -r.getStart()));

    const double now = nowSeconds();
    sourceTap.push (left, numSamples, now * 1000.0);

    const ScopedLock sl (outputLock);

    for (auto& o : outputs)
        if (o->accepting.load())
            o->buffer.write (left, right, numSamples, now);
}

//==============================================================================
SplitterEngine::Output* SplitterEngine::find (const String& name) const
{
    for (auto& o : outputs)
        if (o->settings.name == name)
            return o.get();

    return nullptr;
}

SplitterEngine::Output& SplitterEngine::findOrCreate (const String& name)
{
    if (auto* o = find (name))
        return *o;

    auto o = std::make_unique<Output> (name, forceSilent);
    o->buffer.setSourceRate (sourceState == State::running ? sourceRate : 0.0);

    auto* raw = o.get();
    const ScopedLock sl (outputLock);
    outputs.push_back (std::move (o));
    return *raw;
}

std::vector<SplitterEngine::OutputSettings> SplitterEngine::getOutputSettings() const
{
    std::vector<OutputSettings> result;

    for (auto& o : outputs)
        result.push_back (o->settings);

    return result;
}

void SplitterEngine::setOutputSettings (const std::vector<OutputSettings>& list)
{
    for (auto& s : list)
    {
        auto& o = findOrCreate (s.name);
        o.settings = s;
        o.applySettings();
    }

    maintainDevices();
}

void SplitterEngine::setOutputEnabled (const String& name, bool enabled)
{
    if (enabled && isSourceLoopback (name))
        enabled = false;

    auto& o = findOrCreate (name);
    o.settings.enabled = enabled;
    o.retryAt = 0.0;
    maintainDevices();
}

void SplitterEngine::setOutputGainDb (const String& name, float db)
{
    auto& o = findOrCreate (name);
    o.settings.gainDb = db;
    o.applySettings();
}

void SplitterEngine::setOutputMuted (const String& name, bool muted)
{
    auto& o = findOrCreate (name);
    o.settings.muted = muted;
    o.applySettings();
}

void SplitterEngine::setOutputDelayMs (const String& name, double ms)
{
    auto& o = findOrCreate (name);
    o.settings.delayMs = ms;
    o.applySettings();
}

SplitterEngine::OutputStatus SplitterEngine::getOutputStatus (const String& name) const
{
    OutputStatus s;

    if (auto* o = find (name))
    {
        s.state = o->state;
        s.error = o->error;
        s.sampleRate = o->rate;
        s.blockSize = o->block;
        s.latencyMs = o->buffer.getFillMs();
        s.ppm = o->buffer.getCorrectionPpm();
        s.underruns = o->buffer.getUnderruns();
        s.overruns = o->buffer.getOverruns();
        s.targetMs = o->buffer.getTargetMs();
        s.deviceLatencyMs = o->deviceLatencyMs;

        if (demo != nullptr)
        {
            const auto& d = demo->devices[name];
            s = d.status;

            if (! o->settings.enabled || d.loopback)
                s.state = State::off;
            else if (s.state == State::off)
                s = Demo::playing (48000.0, 28.0);   // erst im Bild eingeschaltet

            if (s.state == State::running)
                s.latencyMs += o->settings.delayMs;   // der Versatz verschiebt den Marker wie in echt
        }
    }

    return s;
}

std::pair<float, float> SplitterEngine::getAndResetOutputPeaks (const String& name)
{
    if (demo != nullptr)
    {
        const auto st = getOutputStatus (name);
        if (st.state != State::running || sourceState != State::running)
            return { 0.0f, 0.0f };
        auto& d = demo->devices[name];
        return { d.levelL, d.levelR };
    }

    if (auto* o = find (name))
        return { o->peak[0].exchange (0.0f), o->peak[1].exchange (0.0f) };

    return { 0.0f, 0.0f };
}

void SplitterEngine::retryOutput (const String& name)
{
    if (demo != nullptr)
    {
        demo->devices[name].status = Demo::playing (48000.0, 42.0);
        sendChangeMessage();
        return;
    }

    if (auto* o = find (name))
    {
        o->retryAt = 0.0;
        o->failed.store (false);
    }

    maintainDevices();
    sendChangeMessage();
}

void SplitterEngine::retrySource()
{
    if (demo != nullptr)
        return;

    closeSource();
    openSource();
    maintainDevices();
    sendChangeMessage();
}

float SplitterEngine::getAndResetOutputPeak (const String& name)
{
    if (auto* o = find (name))
        return jmax (o->peak[0].exchange (0.0f), o->peak[1].exchange (0.0f));

    return 0.0f;
}

//==============================================================================
void SplitterEngine::audioDeviceListChanged()
{
    if (demo != nullptr)
        return;

    maintainDevices();
    sendChangeMessage();
}

void SplitterEngine::timerCallback()
{
    if (demo != nullptr)
        return;

    maintainDevices();
}

/** Öffnet, was offen sein soll und verfügbar ist; schließt, was weg ist oder gestört. */
void SplitterEngine::maintainDevices()
{
    if (deviceType == nullptr || demo != nullptr)
        return;

    bool changed = false;
    const auto now = Time::getMillisecondCounterHiRes();

    // Quelle
    {
        const auto before = sourceState;
        const bool present = getSourceNames().contains (sourceName);

        if (sourceDevice != nullptr && (sourceFailed.load() || ! sourceDevice->isPlaying() || ! present))
        {
            Logger::writeToLog ("Quelle weg oder gestoert, wird neu geoeffnet: " + sourceName);
            closeSource();
        }

        // Abtastrate in Windows umgestellt: neu öffnen, sonst rechnet Windows still um (schlechter, mehr Last)
        if (sourceDevice != nullptr)
        {
            const auto mixRate = Platform::getDeviceMixRate (sourceName, false);

            if (mixRate > 0.0 && mixRate != sourceRate)
            {
                Logger::writeToLog ("Quelle: Windows-Rate jetzt " + String (mixRate) + " Hz, wird neu geoeffnet");
                closeSource();
            }
        }

        if (sourceDevice == nullptr && sourceName.isNotEmpty() && present)
            openSource();
        else if (sourceDevice == nullptr)
            sourceState = sourceName.isEmpty() ? State::off : State::missing;

        changed |= before != sourceState;
    }

    // Ausgänge
    const auto available = getOutputNames();

    for (auto& o : outputs)
    {
        const auto before = o->state;
        const bool present = available.contains (o->settings.name);
        const bool wanted = o->settings.enabled && ! isSourceLoopback (o->settings.name);

        bool rateChanged = false;

        if (o->device != nullptr && wanted && present)
        {
            const auto mixRate = Platform::getDeviceMixRate (o->settings.name, true);
            rateChanged = mixRate > 0.0 && mixRate != o->rate;

            if (rateChanged)
                Logger::writeToLog ("Ausgang " + o->settings.name + ": Windows-Rate jetzt " + String (mixRate) + " Hz, wird neu geoeffnet");
        }

        // Aussetzer protokollieren (zur Fehlersuche)
        if (const int u = o->buffer.getUnderruns(), ov = o->buffer.getOverruns(); u != o->loggedUnderruns || ov != o->loggedOverruns)
        {
            Logger::writeToLog ("Ausgang " + o->settings.name + ": Aussetzer " + String (u) + ", Ueberlaeufe " + String (ov)
                                + ", Puffer " + String (o->buffer.getFillMs(), 1) + "/" + String (o->buffer.getTargetMs(), 1) + " ms");
            o->loggedUnderruns = u;
            o->loggedOverruns = ov;
        }

        if (o->device != nullptr && (! wanted || ! present || rateChanged || o->failed.load() || ! o->device->isPlaying()))
        {
            if (wanted)
                Logger::writeToLog ("Ausgang weg oder gestoert: " + o->settings.name);

            o->device->stop();
            o->device->close();
            o->device = nullptr;
        }

        if (! wanted)
        {
            o->state = State::off;
            o->error.clear();
        }
        else if (! present)
        {
            o->state = State::missing;
        }
        else if (o->device == nullptr && now >= o->retryAt)
        {
            o->failed.store (false);
            o->error.clear();
            o->device.reset (deviceType->createDevice (o->settings.name, {}));

            String error = o->device == nullptr ? L ("Gerät lässt sich nicht öffnen", "Device can't be opened") : String();

            if (o->device != nullptr)
            {
                BigInteger outs;
                outs.setRange (0, jmin (2, jmax (1, o->device->getOutputChannelNames().size())), true);
                error = o->device->open ({}, outs, 0.0, 0);
            }

            if (error.isEmpty())
            {
                const auto deviceRate = o->device->getCurrentSampleRate();
                o->deviceLatencyMs = deviceRate > 0.0 ? o->device->getOutputLatencyInSamples() * 1000.0 / deviceRate : 0.0;
                o->device->start (o.get());
                o->state = State::running;
                Logger::writeToLog ("Ausgang offen: " + o->settings.name + ", " + String (o->rate) + " Hz, Block " + String (o->block));
            }
            else
            {
                Logger::writeToLog ("Ausgang " + o->settings.name + ": " + error);
                o->device = nullptr;
                o->state = State::failed;
                o->error = error;
                o->retryAt = now + retryAfterFailureMs;
            }
        }

        if (before != o->state)
        {
            changed = true;
            Logger::writeToLog ("Ausgang " + o->settings.name + ": " + describeState (o->state));
        }
    }

    if (changed)
        sendChangeMessage();
}

//==============================================================================
void SplitterEngine::startDiagnostics (double seconds)
{
    sourceTap.prepare (sourceRate > 0.0 ? sourceRate : 48000.0, seconds);

    for (auto& o : outputs)
        if (o->state == State::running)
            o->tap.prepare (o->rate, seconds);

    sourceTap.start();

    for (auto& o : outputs)
        if (o->state == State::running)
            o->tap.start();
}

bool SplitterEngine::isDiagnosticsDone() const
{
    if (! sourceTap.isFull())
        return false;

    for (auto& o : outputs)
        if (o->state == State::running && ! o->tap.isFull())
            return false;

    return true;
}

String SplitterEngine::finishDiagnostics (const File& dir)
{
    String report;

    auto describe = [&report] (const String& label, const TapRecorder& tap)
    {
        const auto r = tap.analyse();
        report << label << ": " << String (r.seconds, 1) << " s, Peak " << String (Decibels::gainToDecibels (r.peak), 1)
               << " dB, Aussetzer " << r.dropouts << " (laengster " << String (r.longestDropoutMs, 1) << " ms), Knackser "
               << r.clicks << " [" << r.clickTimes.trim() << "], max. Abstand der Aufrufe " << String (r.maxIntervalMs, 1) << " ms\n";

        if (r.dropoutTimes.isNotEmpty())
            report << "    Stille: " << r.dropoutTimes << "\n";

        if (r.clickSamples.isNotEmpty())
            report << "    Knackser-Umgebung:" << r.clickSamples << "\n";
    };

    describe ("Quelle " + sourceName, sourceTap);
    sourceTap.writeWav (dir.getChildFile ("quelle.wav"));

    int index = 1;
    for (auto& o : outputs)
        if (o->state == State::running)
        {
            describe ("Ausgang " + o->settings.name + " (vor Lautstaerke)", o->tap);
            o->tap.writeWav (dir.getChildFile ("ausgang" + String (index++) + ".wav"));
        }

    return report;
}
