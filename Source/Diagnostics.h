#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <vector>

/** Fehlersuche: zeichnet ein Signal im Audio-Thread auf (vorher reservierter Speicher, keine Sperren)
    und sucht darin nach Aussetzern und Knacksern. */
class TapRecorder
{
public:
    /** Nur aufrufen, solange die Aufnahme nicht läuft. */
    void prepare (double sampleRate, double seconds)
    {
        active.store (false);
        rate = sampleRate;
        data.assign ((size_t) juce::jmax (1.0, sampleRate * seconds), 0.0f);
        pos.store (0);
        maxIntervalMs.store (0.0);
        lastCall = 0.0;
    }

    void start() { active.store (! data.empty()); }

    /** Audio-Thread */
    void push (const float* x, int n, double nowMs) noexcept
    {
        if (! active.load())
            return;

        if (lastCall > 0.0)
            maxIntervalMs.store (juce::jmax (maxIntervalMs.load(), nowMs - lastCall));
        lastCall = nowMs;

        const int p = pos.load();
        const int k = juce::jmin (n, (int) data.size() - p);

        if (k > 0)
        {
            std::copy (x, x + k, data.begin() + p);
            pos.store (p + k);
        }
    }

    bool isFull() const { return pos.load() >= (int) data.size(); }

    struct Result
    {
        int dropouts = 0;        // Stille-Löcher mitten im Signal
        int clicks = 0;          // Sprünge, die nicht zum Signal passen
        juce::String clickTimes; // die ersten Knackser (Sekunden)
        juce::String clickSamples, dropoutTimes;
        double longestDropoutMs = 0.0;
        double maxIntervalMs = 0.0;
        double seconds = 0.0;
        float peak = 0.0f;
    };

    Result analyse() const
    {
        Result r;
        const int n = pos.load();
        const float* x = data.data();
        r.seconds = n / juce::jmax (1.0, rate);
        r.maxIntervalMs = maxIntervalMs.load();

        const int window = juce::jmax (1, (int) (rate * 0.010));   // 10 ms
        auto rms = [x, n] (int from, int len)
        {
            from = juce::jlimit (0, n, from);
            len = juce::jlimit (0, n - from, len);
            double s = 0.0;
            for (int i = from; i < from + len; ++i)
                s += (double) x[i] * x[i];
            return len > 0 ? std::sqrt (s / len) : 0.0;
        };

        // Aussetzer: >= 1 ms exakte Stille, davor und danach deutlich Signal
        const int minRun = juce::jmax (8, (int) (rate * 0.001));

        for (int i = 0; i < n;)
        {
            r.peak = juce::jmax (r.peak, std::abs (x[i]));

            if (std::abs (x[i]) < 1.0e-7f)
            {
                int j = i;
                while (j < n && std::abs (x[j]) < 1.0e-7f)
                    ++j;

                const int len = j - i;

                if (len >= minRun && i > window && j < n - window && rms (i - window, window) > 0.003 && rms (j, window) > 0.003)
                {
                    if (++r.dropouts <= 8)
                        r.dropoutTimes << juce::String (i / rate, 3) << "s/" << juce::String (len * 1000.0 / rate, 1) << "ms"
                                       << "(davor " << juce::String (x[i - 1], 3) << ", danach " << juce::String (x[j], 3) << ") ";
                    r.longestDropoutMs = juce::jmax (r.longestDropoutMs, len * 1000.0 / rate);
                }

                i = j;
            }
            else
            {
                ++i;
            }
        }

        // Knackser: zweite Ableitung viel größer als in der Umgebung
        for (int i = window; i < n - window; ++i)
        {
            const float d2 = std::abs (x[i + 1] - 2.0f * x[i] + x[i - 1]);

            if (d2 > 0.25f)
            {
                double local = 0.0;
                for (int k = i - window; k < i + window; ++k)
                    if (k != i && k != i + 1 && k != i - 1)
                        local += std::abs (x[k + 1] - 2.0f * x[k] + x[k - 1]);

                local /= (2.0 * window);

                if (d2 > 12.0 * local + 0.05)
                {
                    if (++r.clicks <= 12)
                        r.clickTimes << juce::String (i / rate, 3) << " ";

                    if (r.clicks <= 3)
                    {
                        r.clickSamples << "\n      @" << juce::String (i / rate, 3) << ":";
                        for (int k = i - 6; k <= i + 6; ++k)
                            r.clickSamples << " " << juce::String (x[k], 3);
                    }
                    i += window;   // ein Knackser = ein Ereignis
                }
            }
        }

        return r;
    }

    bool writeWav (const juce::File& file) const
    {
        file.deleteFile();
        auto stream = file.createOutputStream();
        if (stream == nullptr)
            return false;

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> out (stream.release());
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        if (writer == nullptr)
            return false;

        const float* ch[] = { data.data() };
        return writer->writeFromFloatArrays (ch, 1, pos.load());
    }

    double getRate() const { return rate; }

private:
    std::vector<float> data;
    std::atomic<int> pos { 0 };
    std::atomic<bool> active { false };
    std::atomic<double> maxIntervalMs { 0.0 };
    double lastCall = 0.0, rate = 48000.0;
};
