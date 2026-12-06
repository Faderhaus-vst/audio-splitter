#include "Lang.h"

using namespace juce;

namespace lang
{
    namespace
    {
        Mode mode = Mode::system;
        String systemOverride;
    }

    Mode getMode()              { return mode; }
    void setMode (Mode m)       { mode = m; }

    String modeToString (Mode m)
    {
        switch (m)
        {
            case Mode::english: return "en";
            case Mode::german:  return "de";
            case Mode::system:  break;
        }
        return "system";
    }

    Mode modeFromString (const String& s)
    {
        if (s == "en") return Mode::english;
        if (s == "de") return Mode::german;
        return Mode::system;
    }

    void setSystemLanguageOverride (const String& s) { systemOverride = s.trim().toLowerCase(); }

    String systemLanguage()
    {
        if (systemOverride.isNotEmpty())
            return systemOverride;

        // Anzeigesprache von Windows ("de-DE", "en-US" ...), sonst die Sprache der Region; einmal gelesen
        static const String fromSystem = []
        {
            auto display = SystemStats::getDisplayLanguage();
            if (display.isEmpty())
                display = SystemStats::getUserLanguage();
            return display.upToFirstOccurrenceOf ("-", false, false).upToFirstOccurrenceOf ("_", false, false).toLowerCase();
        }();
        return fromSystem;
    }

    bool isGerman()
    {
        switch (mode)
        {
            case Mode::german:  return true;
            case Mode::english: return false;
            case Mode::system:  break;
        }
        return systemLanguage() == "de";
    }
}

//==============================================================================
namespace lang
{
    namespace
    {
        File sharedOverride;
        Time seenModification;
        int64 seenSize = -1;

        void remember (const File& f)
        {
            seenModification = f.getLastModificationTime();
            seenSize = f.existsAsFile() ? f.getSize() : -1;
        }
    }

    File sharedSettingsFile()
    {
        if (sharedOverride != File())
            return sharedOverride;
        return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Faderhaus").getChildFile ("settings.json");
    }

    File legacySharedSettingsFile()
    {
        // Früherer Name der Marke: nur noch für die einmalige Übernahme gelesen
        const auto base = sharedOverride != File() ? sharedOverride.getParentDirectory().getParentDirectory()
                                                   : File::getSpecialLocation (File::userApplicationDataDirectory);
        return base.getChildFile ("Patchbay").getChildFile ("settings.json");
    }

    void setSharedSettingsFileOverride (const File& f) { sharedOverride = f; }

    bool migrateSharedSettings()
    {
        const auto now = sharedSettingsFile(), old = legacySharedSettingsFile();
        if (now.existsAsFile() || ! old.existsAsFile())
            return false;
        return now.getParentDirectory().createDirectory().wasOk() && old.copyFileTo (now);
    }

    Mode loadSharedMode (const String& fallback)
    {
        migrateSharedSettings();
        const auto file = sharedSettingsFile();
        remember (file);
        const auto value = JSON::parse (file).getProperty ("appLanguage", var()).toString();
        return modeFromString (value.isNotEmpty() ? value : fallback);
    }

    bool saveSharedMode (Mode m)
    {
        migrateSharedSettings();
        const auto file = sharedSettingsFile();
        auto json = JSON::parse (file);
        if (json.getDynamicObject() == nullptr)
            json = var (new DynamicObject());
        json.getDynamicObject()->setProperty ("appLanguage", modeToString (m));
        const bool ok = file.getParentDirectory().createDirectory().wasOk() && file.replaceWithText (JSON::toString (json) + "\n");
        remember (file);
        return ok;
    }

    bool sharedSettingsChanged()
    {
        const auto file = sharedSettingsFile();
        return file.getLastModificationTime() != seenModification || (file.existsAsFile() ? file.getSize() : -1) != seenSize;
    }
}
