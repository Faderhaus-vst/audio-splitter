// Simuliert Quelle und Ausgang mit unterschiedlichen Takten über mehrere Stunden und prüft,
// dass der Taktausgleich in DriftBuffer stabil bleibt: keine Aussetzer, Füllstand auf Soll,
// Korrektur = tatsächliche Taktabweichung, saubere Wiedergabe eines Sinus.
//
// Aufruf: DriftTest [Stunden]     Exit-Code 0 = alles bestanden

#include "../Source/DriftBuffer.h"
#include <cstdio>
#include <random>
#include <vector>

namespace
{
struct Scenario
{
    const char* name;
    double inRate;  int inBlock;  double inPpm;
    double outRate; int outBlock; double outPpm;
    double extraDelayMs = 0.0;
};

int failures = 0;

void check (bool ok, const char* what, double value)
{
    std::printf ("    %-44s %12.4f  %s\n", what, value, ok ? "ok" : "FEHLER");
    if (! ok)
        ++failures;
}

/** Restfehler nach bestem Sinus-Fit (Amplitude/Phase frei) relativ zum Signal, in dB. */
double sineResidualAt (const std::vector<float>& y, double cyclesPerSample)
{
    const double w = juce::MathConstants<double>::twoPi * cyclesPerSample;
    double ss = 0, cc = 0, sc = 0, ys = 0, yc = 0;

    for (size_t i = 0; i < y.size(); ++i)
    {
        const double s = std::sin (w * (double) i), c = std::cos (w * (double) i);
        ss += s * s; cc += c * c; sc += s * c; ys += y[i] * s; yc += y[i] * c;
    }

    const double det = ss * cc - sc * sc;
    const double a = (ys * cc - yc * sc) / det;
    const double b = (yc * ss - ys * sc) / det;

    double err = 0, sig = 0;
    for (size_t i = 0; i < y.size(); ++i)
    {
        const double fit = a * std::sin (w * (double) i) + b * std::cos (w * (double) i);
        err += (y[i] - fit) * (y[i] - fit);
        sig += fit * fit;
    }

    return 10.0 * std::log10 (juce::jmax (1.0e-30, err) / juce::jmax (1.0e-30, sig));
}

/** Wie oben, aber die Frequenz darf um bis zu +-1000 ppm abweichen (die Regelung verschiebt sie minimal,
    das ist gewollt und unhörbar) - gemessen wird nur, ob das Signal sauber ist. */
double sineResidualDb (const std::vector<float>& y, double cyclesPerSample)
{
    double best = 0.0, lo = cyclesPerSample * (1.0 - 1.0e-3), hi = cyclesPerSample * (1.0 + 1.0e-3);

    for (int round = 0; round < 6; ++round)
    {
        double bestF = lo;
        best = 1.0e9;

        for (int i = 0; i <= 20; ++i)
        {
            const double f = lo + (hi - lo) * i / 20.0;
            const double r = sineResidualAt (y, f);
            if (r < best) { best = r; bestF = f; }
        }

        const double step = (hi - lo) / 20.0;
        lo = bestF - step;
        hi = bestF + step;
    }

    return best;
}

void run (const Scenario& sc, double hours, bool changeDelayMidway)
{
    std::printf ("\n%s\n", sc.name);

    auto db = std::make_unique<DriftBuffer>();
    db->setSourceRate (sc.inRate);
    db->setExtraDelayMs (sc.extraDelayMs);
    db->prepareOutput (sc.outRate, sc.outBlock);

    const double inActual = sc.inRate * (1.0 + sc.inPpm * 1.0e-6);
    const double outActual = sc.outRate * (1.0 + sc.outPpm * 1.0e-6);
    const double toneHz = 997.0;

    std::mt19937 rng (1234);
    std::uniform_real_distribution<double> jitter (0.0, 0.002);   // bis 2 ms zu spät

    std::vector<float> inL ((size_t) sc.inBlock), outL ((size_t) sc.outBlock), outR ((size_t) sc.outBlock);
    std::vector<float> capture;

    long long inCount = 0, outCount = 0;
    long long inSamples = 0;
    const double endTime = hours * 3600.0;
    const double settle = 120.0;
    const double delayChangeAt = endTime * 0.5;
    bool delayChanged = false;

    double maxFillErr = 0.0, sumCorr = 0.0, sumCorr2 = 0.0;
    long long corrN = 0;
    int underrunsAfterSettle = -1, overrunsAfterSettle = -1;
    double lastPrintedHour = 0.0;

    // Aufrufzeitpunkte: Takt des Geräts + bis zu 2 ms Verspätung (wie bei WASAPI)
    double jitterIn = jitter (rng), jitterOut = jitter (rng);

    for (;;)
    {
        const double tIn = (double) inCount * sc.inBlock / inActual + jitterIn;
        const double tOut = (double) outCount * sc.outBlock / outActual + 0.3 + jitterOut;   // Ausgang startet später
        const double t = juce::jmin (tIn, tOut);

        if (t > endTime)
            break;

        if (tIn <= tOut)
        {
            for (int i = 0; i < sc.inBlock; ++i)
                inL[(size_t) i] = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * toneHz * (double) (inSamples + i) / sc.inRate);

            db->write (inL.data(), inL.data(), sc.inBlock, t);
            inSamples += sc.inBlock;
            ++inCount;
            jitterIn = jitter (rng);
            continue;
        }

        db->read (outL.data(), outR.data(), sc.outBlock, t);
        ++outCount;
        jitterOut = jitter (rng);

        if (t > settle && underrunsAfterSettle < 0)
        {
            underrunsAfterSettle = db->getUnderruns();
            overrunsAfterSettle = db->getOverruns();
        }

        if (changeDelayMidway && ! delayChanged && t > delayChangeAt)
        {
            db->setExtraDelayMs (250.0);
            delayChanged = true;
        }

        // Auswertung: letzte 40 % der Laufzeit (nach einer eventuellen Verzögerungsänderung eingeschwungen)
        if (t > endTime * 0.6 + 60.0)
        {
            const double err = std::abs (db->getFillMs() - db->getTargetMs());
            maxFillErr = juce::jmax (maxFillErr, err);
            const double c = db->getCorrectionPpm();
            sumCorr += c; sumCorr2 += c * c; ++corrN;

            if (capture.size() < 16384)
                capture.insert (capture.end(), outL.begin(), outL.end());
        }

        if (t / 3600.0 >= lastPrintedHour + 1.0)
        {
            lastPrintedHour += 1.0;
            std::printf ("    nach %.0f h: Fuellstand %.2f ms (Soll %.2f), Korrektur %+.1f ppm\n",
                         lastPrintedHour, db->getFillMs(), db->getTargetMs(), db->getCorrectionPpm());
        }
    }

    const double expectedPpm = ((1.0 + sc.inPpm * 1.0e-6) / (1.0 + sc.outPpm * 1.0e-6) - 1.0) * 1.0e6;
    const double meanCorr = sumCorr / (double) juce::jmax (1LL, corrN);
    const double stdCorr = std::sqrt (juce::jmax (0.0, sumCorr2 / (double) juce::jmax (1LL, corrN) - meanCorr * meanCorr));

    // Frequenz des Tons in Ausgangs-Samples (Ausgang spielt mit seinem echten Takt ab)
    const double cyclesPerOutSample = toneHz * (inActual / sc.inRate) / outActual;
    const double residual = sineResidualDb (capture, cyclesPerOutSample);

    std::printf ("    Soll-Latenz %.1f ms, Reserve %.1f ms\n", db->getTargetMs(), db->getSafetyMs());
    check (db->getUnderruns() - juce::jmax (0, underrunsAfterSettle) == 0, "Aussetzer nach dem Einschwingen", db->getUnderruns() - juce::jmax (0, underrunsAfterSettle));
    check (db->getOverruns() - juce::jmax (0, overrunsAfterSettle) == 0, "Ueberlaeufe nach dem Einschwingen", db->getOverruns() - juce::jmax (0, overrunsAfterSettle));
    check (maxFillErr < 3.0, "max. Abweichung vom Soll-Fuellstand (ms)", maxFillErr);
    check (std::abs (meanCorr - expectedPpm) < 5.0, "Korrektur minus echte Taktabweichung (ppm)", meanCorr - expectedPpm);
    check (stdCorr < 30.0, "Schwankung der Korrektur (ppm, < 0,05 Cent)", stdCorr);
    check (residual < -50.0, "Sinus-Restfehler (dB)", residual);

    if (changeDelayMidway)
        check (std::abs (db->getTargetMs() - db->getFillMs()) < 3.0 && db->getTargetMs() > 250.0,
               "Verzoegerung 250 ms uebernommen (Fuellstand ms)", db->getFillMs());
}
}

int main (int argc, char** argv)
{
    const double hours = argc > 1 ? juce::jmax (0.05, std::atof (argv[1])) : 3.0;
    std::printf ("Taktausgleich-Test, %.2f Stunden simuliert je Szenario\n", hours);

    run ({ "48 kHz (+150 ppm) -> 44,1 kHz (-80 ppm), WASAPI-Bloecke 10 ms",   48000, 480, 150, 44100, 441, -80 }, hours, false);
    run ({ "48 kHz -> 48 kHz (+200 ppm), gleiche Rate",                       48000, 480, 0,   48000, 480, 200 }, hours, true);
    run ({ "44,1 kHz (-300 ppm), 1024er Bloecke -> 48 kHz, 128er Bloecke",     44100, 1024, -300, 48000, 128, 40 }, hours, false);
    run ({ "48 kHz -> 96 kHz (+60 ppm), Bluetooth-artig 20 ms Bloecke",        48000, 480, 25,  96000, 1920, 60, 40.0 }, hours, false);

    std::printf ("\n%s\n", failures == 0 ? "ALLE TESTS BESTANDEN" : "TESTS FEHLGESCHLAGEN");
    return failures == 0 ? 0 : 1;
}
