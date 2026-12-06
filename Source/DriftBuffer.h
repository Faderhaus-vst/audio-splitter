#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <cmath>

/**
    Verbindet zwei Audiogeräte mit eigenem Takt: die Quelle schreibt (Thread A), ein Ausgang liest (Thread B).

    Kein Gerät läuft exakt mit seiner Nenn-Abtastrate - zwei Geräte laufen über Stunden auseinander (typisch
    10-200 ppm, also bis zu 0,7 s pro Stunde). Darum wird beim Lesen ganz leicht nachgeregelt: der Füllstand
    des Puffers wird gemessen und das Resampling-Verhältnis minimal angepasst (PI-Regler), sodass der Puffer
    auf seinem Soll bleibt. Das ist unhörbar (Bruchteile eines Cents) und es gibt keine Knackser durch
    weggeworfene oder eingefügte Blöcke.

    Gleichzeitig wird von der Abtastrate der Quelle auf die des Ausgangs umgerechnet (z.B. 48 kHz -> 44,1 kHz),
    mit kubischer Hermite-Interpolation.

    Echtzeit-sicher: nach prepare() keine Speicheranforderungen und keine Sperren.
*/
class DriftBuffer
{
public:
    static constexpr int capacityFrames = 1 << 18;   // 262144 Frames = 5,4 s bei 48 kHz
    static constexpr int numChannels = 2;

    DriftBuffer() : fifo (capacityFrames)
    {
        buffer.setSize (numChannels, capacityFrames);
        buffer.clear();
        scratch.setSize (numChannels, chunk * 9 + 16);
    }

    //==============================================================================
    // Einstellungen (jeder Thread)

    /** Zusätzliche Verzögerung, um z.B. Lautsprecher mit Bluetooth-Kopfhörern gleichzuziehen. */
    void setExtraDelayMs (double ms) { extraDelayMs.store (juce::jlimit (0.0, maxExtraDelayMs, ms)); }

    static constexpr double maxExtraDelayMs = 1000.0;

    //==============================================================================
    // Schreiben (Thread der Quelle)

    /** Rate der Quelle melden: beim Start der Quelle (Ausgang läuft neu an) und 0, wenn sie stoppt
        (Ausgang still, ohne das als Aussetzer zu zählen). */
    void setSourceRate (double rate) { sourceRate.store (rate); sourceGeneration.fetch_add (1); }

    /** Block der Quelle anhängen. Ist der Puffer voll (Ausgang hängt), wird der Rest verworfen.
        nowSeconds: Zeitpunkt des Aufrufs (monotone Uhr), siehe read(). */
    void write (const float* left, const float* right, int numFrames, double nowSeconds) noexcept
    {
        {
            const auto scope = fifo.write (juce::jmin (numFrames, fifo.getFreeSpace()));
            copyIn (left, right, 0, scope.startIndex1, scope.blockSize1);
            copyIn (left, right, scope.blockSize1, scope.startIndex2, scope.blockSize2);
        }

        lastWriteTime.store (nowSeconds);
        lastSourceBlock.store (numFrames);
    }

    //==============================================================================
    // Lesen (Thread des Ausgangs)

    /** Vom Ausgang vor dem Start aufrufen (darf nicht gleichzeitig mit read laufen). */
    void prepareOutput (double outputRate, int expectedBlockSize) noexcept
    {
        outRate = outputRate;
        outBlock = juce::jmax (1, expectedBlockSize);
        flushPending = true;
        resetToPriming();
        safetyMs.store (baseSafetyMs);
    }

    /** Füllt numFrames Ausgangs-Frames. Gibt false zurück, wenn (noch) nichts kam - dann Stille.

        nowSeconds (dieselbe Uhr wie bei write): Die Quelle liefert in Blöcken, der Füllstand springt also.
        Je nachdem, wann der Ausgang relativ zur Quelle drankommt, misst er mehr oder weniger - und weil beide
        Takte leicht verschieden sind, wandert dieser Versatz langsam (Schwebung, oft im Minutenbereich).
        Das ließe sich nicht wegglätten und würde die Regelung pendeln lassen. Darum wird die seit dem letzten
        Block der Quelle vergangene Zeit dazugerechnet: das ergibt einen gleichmäßigen Füllstand. */
    bool read (float* left, float* right, int numFrames, double nowSeconds) noexcept
    {
        const double inRate = sourceRate.load();

        if (inRate <= 0.0 || outRate <= 0.0)
        {
            silence (left, right, numFrames);
            return false;
        }

        if (const int gen = sourceGeneration.load(); gen != cachedGeneration)
        {
            cachedGeneration = gen;
            flushPending = true;
            resetToPriming();
        }

        // Reste eines früheren Laufs wegwerfen (nur der Leser darf das, darum hier)
        if (flushPending)
        {
            discard (fifo.getNumReady());
            flushPending = false;
        }

        const double target = targetFrames();
        const int ready = fifo.getNumReady();

        if (priming)
        {
            if ((double) ready < target)
            {
                silence (left, right, numFrames);
                return false;
            }

            // Überschuss verwerfen -> exakt mit dem Soll-Füllstand starten
            discard (ready - (int) target);
            priming = false;
            smoothedFill = target;
            integral = 0.0;
            correction.store (0.0);
        }
        else
        {
            const double tolerance = juce::jmax (0.08 * inRate, 3.0 * (double) lastSourceBlock.load());

            // Viel zu voll (z.B. Ausgang hing, Verzögerung verkleinert): hart auf das Soll springen
            if ((double) ready > target + tolerance)
            {
                discard (ready - (int) target);
                smoothedFill = target;
                integral = 0.0;
                overruns.fetch_add (1);
            }
            // Viel zu leer (Verzögerung vergrößert): kurz still, bis das neue Soll erreicht ist
            else if ((double) ready < target - tolerance)
            {
                resetToPriming();
                silence (left, right, numFrames);
                return false;
            }
        }

        // gleichmäßiger Füllstand (siehe oben), dann gegen Zeit-Jitter der Aufrufe glätten
        const double sourceBlock = (double) lastSourceBlock.load();
        const double sinceWrite = juce::jlimit (0.0, 2.0 * sourceBlock / inRate, nowSeconds - lastWriteTime.load());
        const double evenFill = (double) fifo.getNumReady() + sinceWrite * inRate - 0.5 * sourceBlock;

        const double blockSeconds = (double) numFrames / outRate;
        const double alpha = 1.0 - std::exp (-blockSeconds / fillSmoothingSeconds);
        smoothedFill += alpha * (evenFill - smoothedFill);

        // PI-Regler: Abweichung in Sekunden -> relative Korrektur des Verhältnisses
        const double error = (smoothedFill - target) / inRate;
        integral = juce::jlimit (-maxCorrection / ki, maxCorrection / ki, integral + error * blockSeconds);
        const double corr = juce::jlimit (-maxCorrection, maxCorrection, kp * error + ki * integral);
        correction.store (corr);
        fillMs.store (smoothedFill / inRate * 1000.0);

        const double ratio = inRate / outRate * (1.0 + corr);

        for (int done = 0; done < numFrames;)
        {
            const int n = juce::jmin (chunk, numFrames - done);

            if (! resampleChunk (left + done, right + done, n, ratio))
            {
                // Puffer leer gelaufen: Rest still, neu anlaufen (mit etwas mehr Reserve)
                silence (left + done, right + done, numFrames - done);
                underruns.fetch_add (1);
                safetyMs.store (juce::jmin (maxSafetyMs, safetyMs.load() + 10.0));
                resetToPriming();
                return done > 0;
            }

            done += n;
        }

        return true;
    }

    //==============================================================================
    // Zustand (jeder Thread, für Anzeige und Tests)

    double getCorrectionPpm() const   { return correction.load() * 1.0e6; }
    double getFillMs() const          { return fillMs.load(); }
    double getTargetMs() const        { const double r = sourceRate.load(); return r > 0.0 ? targetFrames (r) / r * 1000.0 : 0.0; }
    double getSafetyMs() const        { return safetyMs.load(); }
    int getUnderruns() const          { return underruns.load(); }
    int getOverruns() const           { return overruns.load(); }

private:
    static constexpr int chunk = 256;
    static constexpr double kp = 0.08;                // 10 ms Abweichung -> 800 ppm
    static constexpr double ki = 0.004;
    static constexpr double maxCorrection = 0.005;    // höchstens 0,5 % (8,6 Cent), real sind es < 0,03 %
    static constexpr double fillSmoothingSeconds = 1.0;
    static constexpr double baseSafetyMs = 20.0;      // USB-Geräte melden sich gern mal 10-20 ms zu spät
    static constexpr double maxSafetyMs = 120.0;

    double targetFrames() const { return targetFrames (sourceRate.load()); }

    double targetFrames (double inRate) const
    {
        // Ein Block der Quelle + ein Block des Ausgangs (in Quell-Frames) + Reserve + gewünschte Verzögerung
        const double outBlockInSource = outRate > 0.0 ? (double) outBlock * inRate / outRate : 0.0;
        const double frames = (double) lastSourceBlock.load() + outBlockInSource
                            + (safetyMs.load() + extraDelayMs.load()) * 0.001 * inRate + 4.0;
        return juce::jmin (frames, (double) capacityFrames * 0.9);
    }

    void copyIn (const float* left, const float* right, int srcOffset, int dest, int n) noexcept
    {
        if (n <= 0)
            return;

        buffer.copyFrom (0, dest, left + srcOffset, n);
        buffer.copyFrom (1, dest, (right != nullptr ? right : left) + srcOffset, n);
    }

    void discard (int n) noexcept
    {
        if (n > 0)
            fifo.read (juce::jmin (n, fifo.getNumReady()));   // ScopedRead gibt beim Zerstören frei
    }

    void resetToPriming() noexcept
    {
        priming = true;
        frac = 0.0;
        window = {};
    }

    static void silence (float* l, float* r, int n) noexcept
    {
        juce::FloatVectorOperations::clear (l, n);
        juce::FloatVectorOperations::clear (r, n);
    }

    /** n Ausgangs-Frames erzeugen. false, wenn nicht genug Quell-Frames da sind. */
    bool resampleChunk (float* left, float* right, int n, double ratio) noexcept
    {
        // Quell-Frames, um die das Fenster nach diesem Stück weiterrückt
        const int need = (int) std::floor (frac + (double) n * ratio);

        if (need > fifo.getNumReady() || need + 4 > scratch.getNumSamples())
            return false;

        // scratch = [ die 3 letzten Frames | 'need' neue Frames ]  (Fenster s[b-1], s[b], s[b+1], s[b+2])
        {
            const auto scope = fifo.read (need);

            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto* s = scratch.getWritePointer (ch);
                s[0] = window[(size_t) ch][0];
                s[1] = window[(size_t) ch][1];
                s[2] = window[(size_t) ch][2];
                s[3] = window[(size_t) ch][3];

                if (scope.blockSize1 > 0) juce::FloatVectorOperations::copy (s + 4, buffer.getReadPointer (ch, scope.startIndex1), scope.blockSize1);
                if (scope.blockSize2 > 0) juce::FloatVectorOperations::copy (s + 4 + scope.blockSize1, buffer.getReadPointer (ch, scope.startIndex2), scope.blockSize2);
            }
        }

        float* out[2] = { left, right };

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto* s = scratch.getReadPointer (ch);
            auto* o = out[ch];
            double t = frac;

            for (int i = 0; i < n; ++i)
            {
                const int k = (int) t;                 // Basis-Index (Fenster beginnt bei s[k])
                const float x = (float) (t - (double) k);
                o[i] = hermite (s[k], s[k + 1], s[k + 2], s[k + 3], x);
                t += ratio;
            }
        }

        // Fenster für das nächste Stück: s[need .. need+3]
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto* s = scratch.getReadPointer (ch);
            for (int j = 0; j < 4; ++j)
                window[(size_t) ch][(size_t) j] = s[need + j];
        }

        frac = frac + (double) n * ratio - (double) need;
        return true;
    }

    /** Kubische Hermite-Interpolation zwischen y1 und y2 (x in [0, 1)). */
    static float hermite (float y0, float y1, float y2, float y3, float x) noexcept
    {
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * x + c2) * x + c1) * x + y1;
    }

    juce::AbstractFifo fifo;
    juce::AudioBuffer<float> buffer, scratch;

    std::atomic<double> sourceRate { 0.0 }, extraDelayMs { 0.0 }, safetyMs { baseSafetyMs }, lastWriteTime { 0.0 };
    std::atomic<int> lastSourceBlock { 480 }, sourceGeneration { 0 };

    // nur Ausgangs-Thread
    double outRate = 0.0;
    int outBlock = 480, cachedGeneration = -1;
    bool priming = true, flushPending = true;
    double frac = 0.0, smoothedFill = 0.0, integral = 0.0;
    std::array<std::array<float, 4>, numChannels> window {};

    // Anzeige
    std::atomic<double> correction { 0.0 }, fillMs { 0.0 };
    std::atomic<int> underruns { 0 }, overruns { 0 };
};
