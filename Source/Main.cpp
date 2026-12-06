#include "MainComponent.h"
#include "Background.h"
#include "Platform.h"

using namespace juce;

//==============================================================================
class MainWindow final : public DocumentWindow
{
public:
    MainWindow (const String& name, SplitterEngine& engine, PropertiesFile& props, bool startVisible)
        : DocumentWindow (name, fh::T().contentBg, DocumentWindow::minimiseButton | DocumentWindow::closeButton)
    {
        // Fenster 600 × 720 ohne Windows-Titelleiste (Handoff §2): Minimieren und Schließen zeichnet der Inhalt selbst.
        // Breite fest, Höhe ziehbar ab 560 (am unteren Rand); die Geräteliste scrollt.
        setUsingNativeTitleBar (false);
        setTitleBarHeight (0);
        setDropShadowEnabled (false);   // Schatten und runde Ecken macht Windows (DWM)
        setResizable (true, false);
        setResizeLimits (AM::asW, AM::asMinH, AM::asW, 10000);

        content = new MainComponent (engine, props);
        content->onMinimise = [this] { minimiseButtonPressed(); };
        content->onClose = [this] { closeButtonPressed(); };
        setContentOwned (content, true);

        // Ältere Fassungen hatten feste 600 × 690: dann die neue Starthöhe
        const auto state = props.getValue ("windowState");
        const bool testRun = JUCEApplication::getCommandLineParameters().contains ("--snapshot");
        if (state.isEmpty() || testRun || props.getIntValue ("windowLayout") < 2 || ! restoreWindowStateFromString (state))
            centreWithSize (AM::asW, AM::asH);
        setSize (AM::asW, jmax (AM::asMinH, getHeight()));
        props.setValue ("windowLayout", 2);

        setVisible (startVisible);
        Platform::setRoundedCorners (getWindowHandle());
    }

    // kein Rahmen: der Inhalt ist das ganze Fenster
    BorderSize<int> getBorderThickness() const override        { return {}; }
    BorderSize<int> getContentComponentBorder() const override { return {}; }

    /** Unterer Rand: Höhe ändern (die Breite ist fest). */
    WindowControlKind findControlAtPoint (Point<float> pt) const override
    {
        return pt.y > (float) getHeight() - 5.0f ? WindowControlKind::sizeBottom : WindowControlKind::client;
    }

    int getDesktopWindowStyleFlags() const override
    {
        return ComponentPeer::windowAppearsOnTaskbar | ComponentPeer::windowHasMinimiseButton | ComponentPeer::windowHasCloseButton
             | ComponentPeer::windowIsResizable;
    }

    void closeButtonPressed() override
    {
        if (onClose)
            onClose();
        else
            JUCEApplication::getInstance()->systemRequestedQuit();
    }

    MainComponent* content = nullptr;
    std::function<void()> onClose;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
};

//==============================================================================
class AudioSplitterApplication final : public JUCEApplication
{
public:
    const String getApplicationName() override       { return JUCE_APPLICATION_NAME_STRING; }
    const String getApplicationVersion() override    { return JUCE_APPLICATION_VERSION_STRING; }

    // Zwei normale Instanzen würden alles doppelt abspielen. Test-Modi dürfen parallel laufen.
    bool moreThanOneInstanceAllowed() override
    {
        const auto args = getCommandLineParameters();
        return args.contains ("--selftest") || args.contains ("--snapshot") || args.contains ("--state");
    }

    /** Test-Szene aus der Kommandozeile: --state running|error|nosource|starting|outofsync (--demo = running). */
    static SplitterEngine::DemoScene sceneFromArgs (const StringArray& args)
    {
        const int i = args.indexOf ("--state");
        const auto name = i >= 0 ? args[i + 1] : args.contains ("--demo") ? String ("running") : String();
        if (name == "running")   return SplitterEngine::DemoScene::running;
        if (name == "error")     return SplitterEngine::DemoScene::deviceError;
        if (name == "nosource")  return SplitterEngine::DemoScene::noSource;
        if (name == "starting")  return SplitterEngine::DemoScene::starting;
        if (name == "outofsync") return SplitterEngine::DemoScene::outOfSync;
        return SplitterEngine::DemoScene::none;
    }

    void initialise (const String&) override
    {
        lookAndFeel = std::make_unique<AppLookAndFeel>();
        LookAndFeel::setDefaultLookAndFeel (lookAndFeel.get());

        // nach einem Update durch die Faderhaus-App bleibt die alte .exe liegen
        const auto exe = File::getSpecialLocation (File::currentExecutableFile);
        exe.getSiblingFile (exe.getFileNameWithoutExtension() + ".old.exe").deleteFile();

        const auto args = getCommandLineParameterArray();

        if (args.contains ("--quit"))   // lief gar nicht: nichts zu beenden
        {
            quit();
            return;
        }

        testMode = args.contains ("--selftest") || args.contains ("--snapshot") || args.contains ("--state");

        PropertiesFile::Options options;
        options.applicationName = "AudioSplitter";
        options.folderName = testMode ? "AudioSplitter-Test" : "AudioSplitter";
        options.filenameSuffix = ".settings";
        options.osxLibrarySubFolder = "Application Support";
        options.storageFormat = PropertiesFile::storeAsXML;
        appProperties.setStorageParameters (options);

        auto& props = *appProperties.getUserSettings();
        { const int ti = args.indexOf ("--theme"); ds::Theme::get().setMode (ds::Theme::modeFromString (ti >= 0 ? args[ti + 1] : props.getValue ("theme", "system"))); }
        // Sprache: gespeicherte Wahl (Standard "system" = wie Windows, Deutsch nur bei deutschem Windows).
        // Tests/Bilder: --syslang de|en tut so, als wäre Windows so eingestellt (ändert nichts am System),
        //               --lang system|en|de gilt nur für diesen Start (wird nicht gespeichert).
        if (const int sl = args.indexOf ("--syslang"); sl >= 0)
            lang::setSystemLanguageOverride (args[sl + 1]);
        {
            const int li = args.indexOf ("--lang");
            // Gemeinsame Datei %APPDATA%\Faderhaus\settings.json (wie Vocal Chain); ohne Eintrag gilt die bisherige Wahl
            lang::setMode (li >= 0 ? lang::modeFromString (args[li + 1])
                                   : testMode ? lang::modeFromString (props.getValue ("language", "system"))
                                              : lang::loadSharedMode (props.getValue ("language", "system")));
        }

        const auto dataDir = props.getFile().getParentDirectory();
        dataDir.createDirectory();

        logger = std::make_unique<FileLogger> (dataDir.getChildFile ("AudioSplitter.log"),
                                               "Audio Splitter " + getApplicationVersion(), 512 * 1024);
        Logger::setCurrentLogger (logger.get());
        Logger::writeToLog ("Start, Version " + getApplicationVersion() + ", Daten: " + dataDir.getFullPathName());

        engine = std::make_unique<SplitterEngine>();
        engine->setForceSilentForTest (testMode);

        if (args.contains ("--selftest"))
        {
            runSelfTest (args);
            return;
        }

        const auto scene = sceneFromArgs (args);

        if (scene != SplitterEngine::DemoScene::none)
            engine->startDemo (scene);   // feste Geräte und Zustände, nichts Echtes wird geöffnet
        else
            MainComponent::loadSettings (*engine, props);

        if (testMode && scene == SplitterEngine::DemoScene::none)
        {
            // Bild für die Doku/Prüfung: stumm, mit den angegebenen Ausgängen eingeschaltet
            engine->setForceSilentForTest (true);
            const int i = args.indexOf ("--outputs");
            if (i >= 0)
                for (auto& o : StringArray::fromTokens (args[i + 1], "|", {}))
                    engine->setOutputEnabled (o, true);
        }

        const bool startInBackground = args.contains ("--background") && ! testMode;

        mainWindow = std::make_unique<MainWindow> (getApplicationName(), *engine, props, ! startInBackground);
        mainWindow->content->isAutostartEnabled = [] { return Autostart::isEnabled(); };
        if (! testMode)   // Tests und Bilder schreiben nichts in die Registry
            mainWindow->content->onAutostartChanged = [] (bool on) { Autostart::setEnabled (on); };
        mainWindow->content->refreshAutostart();

        if (scene == SplitterEngine::DemoScene::running)
            mainWindow->content->expandDelayForSnapshot (1);   // wie im Entwurf: Versatz von Gerät 2 offen

        // Test-Hilfe: "Audio Splitter.exe --snapshot bild.png" speichert ein Bild des Fensters und beendet sich
        if (args.contains ("--snapshot"))
        {
            engine->setForceSilentForTest (true);
            const File target (args[args.indexOf ("--snapshot") + 1]);

            // --toggle N: Taste von Gerät N drücken (Umzug in den anderen Bereich), --shot-delay ms: Zeitpunkt des Bildes
            if (const int ti = args.indexOf ("--toggle"); ti >= 0)
                Timer::callAfterDelay (400, [this, n = args[ti + 1].getIntValue()] { mainWindow->content->toggleRowForSnapshot (n - 1); });
            const int si = args.indexOf ("--shot-delay");
            const int delay = si >= 0 ? args[si + 1].getIntValue() : scene != SplitterEngine::DemoScene::none ? 1200 : 3000;

            Timer::callAfterDelay (delay, [this, target]
            {
                // Bild in 2-facher Auflösung, mit den runden Ecken und dem feinen Rand des Fensters (wie die Sollbilder)
                auto* c = mainWindow->content;
                const float scale = 2.0f;
                auto shot = c->createComponentSnapshot (c->getLocalBounds(), true, scale);
                Image image (Image::ARGB, shot.getWidth(), shot.getHeight(), true);
                {
                    Graphics g (image);
                    Path frame;
                    frame.addRoundedRectangle (image.getBounds().toFloat(), 8.0f * scale);
                    g.reduceClipRegion (frame);
                    g.drawImageAt (shot, 0, 0);
                    g.setColour (Colours::black.withAlpha (0.35f));
                    g.strokePath (frame, PathStrokeType (scale));
                }
                target.deleteFile();
                FileOutputStream out (target);
                PNGImageFormat().writeImageToStream (image, out);
                quit();
            });
            return;
        }

        setUpTrayIcon();
        mainWindow->onClose = [this] { closeMainWindow(); };
        Autostart::refreshPathIfEnabled();

        if (startInBackground)
            Logger::writeToLog ("Im Hintergrund gestartet (Autostart)");
    }

    //==============================================================================
    /** Entwickler-Test mit echten Geräten, aber stumm:
        --selftest --source "<Aufnahmegerät>" --outputs "<Gerät1>|<Gerät2>" --seconds 120 --out <ordner>
        Ohne --source/--outputs werden nur die Geräte aufgelistet. */
    void runSelfTest (const StringArray& args)
    {
        auto value = [&args] (const char* key) { const int i = args.indexOf (key); return i >= 0 ? args[i + 1] : String(); };

        const File outDir (value ("--out"));
        outDir.createDirectory();
        const auto report = outDir.getChildFile ("selftest.txt");
        report.replaceWithText ({});
        auto log = [report] (const String& s) { report.appendText (s + "\n", false, false, "\n"); };

        engine->setForceSilentForTest (true);   // es wird nichts hörbar abgespielt

        log ("Standardausgabe: " + Platform::getDefaultOutputName());
        log ("Aufnahmegeraete:");
        for (auto& n : engine->getSourceNames())
            log ("  " + n);
        log ("Wiedergabegeraete:");
        for (auto& n : engine->getOutputNames())
            log ("  " + n);
        log ("Vorschlag Quelle: " + SplitterEngine::suggestSource (engine->getSourceNames()));

        const auto source = value ("--source");
        const auto outputs = StringArray::fromTokens (value ("--outputs"), "|", {});
        const int seconds = jmax (5, value ("--seconds").getIntValue());

        if (source.isEmpty())
        {
            quit();
            return;
        }

        engine->setSource (source);
        log ("Quelle: " + source + " -> " + String ((int) engine->getSourceState()) + " " + String (engine->getSourceRate()) + " Hz " + engine->getSourceError());

        for (auto& o : outputs)
        {
            log ("Loopback " + o + ": " + String ((int) engine->isSourceLoopback (o)));
            engine->setOutputEnabled (o, true);
        }

        auto elapsed = std::make_shared<int> (0);
        auto peak = std::make_shared<float> (0.0f);

        // --record N: nach 5 s Anlauf N Sekunden Quelle und Ausgänge aufzeichnen und auf Aussetzer prüfen
        const int recordSeconds = value ("--record").getIntValue();

        auto recorded = std::make_shared<bool> (false);

        selfTestTimer = std::make_unique<LambdaTimer> ([this, log, outputs, seconds, elapsed, peak, outDir, recordSeconds, recorded]
        {
            *peak = jmax (*peak, engine->getAndResetSourcePeak (0), engine->getAndResetSourcePeak (1));
            ++*elapsed;

            if (recordSeconds > 0 && *elapsed == 5)
                engine->startDiagnostics (recordSeconds);

            if (recordSeconds > 0 && ! *recorded && *elapsed > 5 && (engine->isDiagnosticsDone() || *elapsed >= seconds))
            {
                log ("AUFNAHME:\n" + engine->finishDiagnostics (outDir));
                *recorded = true;
            }

            if (*elapsed % 10 == 0 || *elapsed >= seconds)
            {
                String line = String (*elapsed) + "s  Quelle-Peak " + String (Decibels::gainToDecibels (*peak), 1) + " dB";
                *peak = 0.0f;

                for (auto& o : outputs)
                {
                    const auto st = engine->getOutputStatus (o);
                    line << "\n    " << o << ": state " << (int) st.state << " " << st.sampleRate << " Hz block " << st.blockSize
                         << "  fill " << String (st.latencyMs, 2) << " / soll " << String (st.targetMs, 2) << " ms"
                         << "  korrektur " << String (st.ppm, 1) << " ppm  aussetzer " << st.underruns
                         << "  ueberlaeufe " << st.overruns << (st.error.isNotEmpty() ? "  " + st.error : String());
                }

                log (line);
            }

            if (*elapsed >= seconds)
            {
                selfTestTimer->stopTimer();
                log ("ENDE");
                quit();
            }
        });

        selfTestTimer->startTimer (1000);
    }

    struct LambdaTimer : public Timer
    {
        explicit LambdaTimer (std::function<void()> f) : fn (std::move (f)) {}
        void timerCallback() override { fn(); }
        std::function<void()> fn;
    };

    //==============================================================================
    void setUpTrayIcon()
    {
        tray = std::make_unique<TrayIcon>();
        tray->onOpen = [this] { showMainWindow(); };
        tray->onQuit = [this] { systemRequestedQuit(); };
    }

    void showMainWindow()
    {
        if (mainWindow == nullptr)
            return;

        mainWindow->content->refreshAutostart();
        mainWindow->setVisible (true);
        mainWindow->setMinimised (false);
        mainWindow->toFront (true);
    }

    /** "X" gedrückt: je nach Einstellung im Hintergrund weiterlaufen oder beenden. */
    void closeMainWindow()
    {
        auto& props = *appProperties.getUserSettings();

        if (tray == nullptr || ! props.getBoolValue ("closeToTray", true))
        {
            systemRequestedQuit();
            return;
        }

        mainWindow->setVisible (false);
        mainWindow->content->saveSettings();

        if (! props.getBoolValue ("trayHintShown", false))
        {
            tray->showInfoBubble (L ("Audio Splitter läuft weiter", "Audio Splitter keeps running"),
                                  L ("Dein Sound wird weiter auf alle Geräte verteilt. Klick auf dieses Symbol öffnet das Fenster, "
                                     "Rechtsklick → Beenden.",
                                     "Your sound is still sent to all devices. Click this icon to open the window, "
                                     "right-click → Quit."));
            props.setValue ("trayHintShown", true);
        }

        Logger::writeToLog ("Fenster geschlossen, laeuft im Hintergrund weiter");
    }

    void shutdown() override
    {
        selfTestTimer = nullptr;
        tray = nullptr;

        if (mainWindow != nullptr)
        {
            if (! testMode)
            {
                mainWindow->content->saveSettings();
                appProperties.getUserSettings()->setValue ("windowState", mainWindow->getWindowStateAsString());
            }
        }

        mainWindow = nullptr;

        if (engine != nullptr)
            engine->shutdown();

        engine = nullptr;

        appProperties.saveIfNeeded();
        appProperties.closeFiles();

        Logger::writeToLog ("Beendet");
        Logger::setCurrentLogger (nullptr);
        logger = nullptr;

        LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    void systemRequestedQuit() override
    {
        quit();
    }

    void anotherInstanceStarted (const String& commandLine) override
    {
        // "Audio Splitter.exe --quit": laufende Instanz sauber beenden (speichert vorher)
        if (commandLine.contains ("--quit"))
        {
            systemRequestedQuit();
            return;
        }

        // "--background" nochmal gestartet (z.B. Autostart doppelt): nichts tun
        if (commandLine.contains ("--background"))
            return;

        // z.B. über die Verknüpfung oder den Launcher nochmal gestartet: verstecktes Fenster zeigen
        showMainWindow();
    }

private:
    std::unique_ptr<AppLookAndFeel> lookAndFeel;
    std::unique_ptr<FileLogger> logger;
    ApplicationProperties appProperties;
    std::unique_ptr<SplitterEngine> engine;
    std::unique_ptr<MainWindow> mainWindow;
    std::unique_ptr<TrayIcon> tray;
    std::unique_ptr<LambdaTimer> selfTestTimer;
    bool testMode = false;
};

//==============================================================================
START_JUCE_APPLICATION (AudioSplitterApplication)
