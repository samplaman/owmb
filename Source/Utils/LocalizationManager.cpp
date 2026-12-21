#include "LocalizationManager.h"

namespace openwav
{

namespace
{
static constexpr const char* kSpanishPack = R"LANG(language: Español
countries: es es_ES es_MX es_AR

"Play" = "Reproducir"
"Stop" = "Detener"
"Loop" = "Bucle"
"File" = "Archivo"
"Select" = "Seleccionar"
"Process" = "Procesar"
"More DSP" = "Más DSP"
"Shape" = "Forma"
"Spectral Tools" = "Herramientas espectrales"
"Samples" = "Muestras"
"Auto Map" = "Mapeo auto."
"Playback" = "Reproducción"
"Tools" = "Herramientas"
"Settings" = "Configuración"
"Language" = "Idioma"
"Text & UI Scaling" = "Escala de texto e interfaz"
"Quick Command Palette... (Cmd/Ctrl+K)" = "Paleta de comandos... (Cmd/Ctrl+K)"
"Keyboard Shortcuts..." = "Atajos de teclado..."
"Audio / MIDI Device Settings..." = "Configuración de audio / MIDI..."
"MIDI Input Devices" = "Entradas MIDI"
"MIDI Output Device" = "Salida MIDI"
"Reset All Library Data..." = "Restablecer datos de la biblioteca..."
"About OWMB..." = "Acerca de OWMB..."
"LocalSend..." = "LocalSend..."
"Export Translation Template..." = "Exportar plantilla de traducción..."
"Open Languages Folder" = "Abrir carpeta de idiomas"
"Revert to Original" = "Revertir al original"
"Save to Library" = "Guardar en la biblioteca"
"Send to Sample Map" = "Enviar al mapa de muestras"
"Export Edited Audio..." = "Exportar audio editado..."
"Select All" = "Seleccionar todo"
"Deselect All" = "Deseleccionar todo"
"Crop to Selection" = "Recortar selección"
"Reset Selection" = "Restablecer selección"
"Snap to Zero-Crossing" = "Ajustar al cruce por cero"
"Silence Selection" = "Silenciar selección"
"Reverse Selection" = "Invertir selección"
"Normalize Peak (0 dB)" = "Normalizar pico (0 dB)"
"Gain +3 dB" = "Ganancia +3 dB"
"Gain -3 dB" = "Ganancia -3 dB"
"Auto-Trim Silence" = "Recorte automático de silencio"
"Bake Fades into Audio" = "Aplicar fundidos al audio"
"Loop to Selection" = "Bucle en selección"
"Snap Loop to Zero-Crossings" = "Ajustar bucle al cruce por cero"
"Preview Loop Seam" = "Preescuchar unión de bucle"
"Add Sample(s) to Map..." = "Añadir muestra(s) al mapa..."
"Loris Resynthesis..." = "Resíntesis Loris..."
"Delete Selected Zone" = "Eliminar zona seleccionada"
"Auto Map by Pitch" = "Mapear por tono"
"Auto Map Chromatically" = "Mapear cromáticamente"
"Auto Map Velocity Layers" = "Mapear capas de velocidad"
"Auto Map Round Robin Groups" = "Mapear grupos Round Robin"
"Load Sample Map..." = "Cargar mapa de muestras..."
"Load Map from URL..." = "Cargar mapa desde URL..."
"Save / Export Sample Map..." = "Guardar / Exportar mapa..."
"Export Bundle / ZIP..." = "Exportar paquete / ZIP..."
"Clear All Zones" = "Limpiar todas las zonas"
"Pitch Track" = "Seguimiento de tono"
"One Shot" = "Un disparo"
"Random Loop" = "Bucle aleatorio"
"FX Rack" = "Rack de efectos"
"Instrument View" = "Vista de instrumento"
"Auto Sample..." = "Auto-muestreo..."
"AI Kit & Preset Builder..." = "Creador IA de kits y presets..."
"Box Select" = "Selección rectangular"
"Time Select" = "Selección de tiempo"
"Frequency Select" = "Selección de frecuencia"
"Lasso Select" = "Selección lazo"
"Ellipse Select" = "Selección elíptica"
"Heal / Inpaint" = "Reparar / Rellenar"
"De-Harmonic (De-Hum)" = "Quitar armónicos (De-Hum)"
"Denoise" = "Reducir ruido"
"Stereo Spread" = "Amplitud estéreo"
"Warmth / Saturation" = "Calidez / Saturación"
"Remove Selection" = "Eliminar selección"
"Boost (+6 dB)" = "Realzar (+6 dB)"
"Attenuate (-6 dB)" = "Atenuar (-6 dB)"
"Isolate Selection" = "Aislar selección"
"Close" = "Cerrar"
"Scan" = "Escanear"
"Connect" = "Conectar"
)LANG";

static constexpr const char* kFrenchPack = R"LANG(language: Français
countries: fr fr_FR fr_CA

"Play" = "Lecture"
"Stop" = "Arrêt"
"Loop" = "Boucle"
"File" = "Fichier"
"Select" = "Sélection"
"Process" = "Traiter"
"More DSP" = "Plus DSP"
"Shape" = "Forme"
"Spectral Tools" = "Outils spectraux"
"Samples" = "Échantillons"
"Auto Map" = "Mappage auto"
"Playback" = "Lecture"
"Tools" = "Outils"
"Settings" = "Paramètres"
"Language" = "Langue"
"Text & UI Scaling" = "Échelle du texte et de l'interface"
"Quick Command Palette... (Cmd/Ctrl+K)" = "Palette de commandes... (Cmd/Ctrl+K)"
"Keyboard Shortcuts..." = "Raccourcis clavier..."
"Audio / MIDI Device Settings..." = "Paramètres audio / MIDI..."
"MIDI Input Devices" = "Entrées MIDI"
"MIDI Output Device" = "Sortie MIDI"
"Reset All Library Data..." = "Réinitialiser la bibliothèque..."
"About OWMB..." = "À propos d'OWMB..."
"LocalSend..." = "LocalSend..."
"Export Translation Template..." = "Exporter le modèle de traduction..."
"Open Languages Folder" = "Ouvrir le dossier des langues"
"Revert to Original" = "Revenir à l'original"
"Save to Library" = "Enregistrer dans la bibliothèque"
"Send to Sample Map" = "Envoyer vers le sample map"
"Export Edited Audio..." = "Exporter l'audio modifié..."
"Select All" = "Tout sélectionner"
"Deselect All" = "Tout désélectionner"
"Crop to Selection" = "Rogner la sélection"
"Reset Selection" = "Réinitialiser la sélection"
"Snap to Zero-Crossing" = "Aligner au passage à zéro"
"Silence Selection" = "Mettre en silence"
"Reverse Selection" = "Inverser la sélection"
"Normalize Peak (0 dB)" = "Normaliser la crête (0 dB)"
"Gain +3 dB" = "Gain +3 dB"
"Gain -3 dB" = "Gain -3 dB"
"Auto-Trim Silence" = "Couper les silences"
"Bake Fades into Audio" = "Appliquer les fondus à l'audio"
"Loop to Selection" = "Boucler la sélection"
"Snap Loop to Zero-Crossings" = "Aligner la boucle à zéro"
"Preview Loop Seam" = "Écouter la jointure de boucle"
"Add Sample(s) to Map..." = "Ajouter des échantillons..."
"Loris Resynthesis..." = "Resynthèse Loris..."
"Delete Selected Zone" = "Supprimer la zone"
"Auto Map by Pitch" = "Mapper par hauteur"
"Auto Map Chromatically" = "Mapper chromatiquement"
"Auto Map Velocity Layers" = "Mapper les vélocités"
"Auto Map Round Robin Groups" = "Mapper les groupes Round Robin"
"Load Sample Map..." = "Charger un sample map..."
"Load Map from URL..." = "Charger depuis une URL..."
"Save / Export Sample Map..." = "Enregistrer / Exporter..."
"Export Bundle / ZIP..." = "Exporter en ZIP..."
"Clear All Zones" = "Effacer toutes les zones"
"Pitch Track" = "Suivi de hauteur"
"One Shot" = "One Shot"
"Random Loop" = "Boucle aléatoire"
"FX Rack" = "Rack d'effets"
"Instrument View" = "Vue instrument"
"Auto Sample..." = "Auto-échantillonnage..."
"AI Kit & Preset Builder..." = "Générateur IA de kits..."
"Box Select" = "Sélection rectangle"
"Time Select" = "Sélection temporelle"
"Frequency Select" = "Sélection fréquentielle"
"Lasso Select" = "Sélection lasso"
"Ellipse Select" = "Sélection ellipse"
"Heal / Inpaint" = "Réparer / Combler"
"De-Harmonic (De-Hum)" = "Anti-harmoniques (De-Hum)"
"Denoise" = "Réduire le bruit"
"Stereo Spread" = "Largeur stéréo"
"Warmth / Saturation" = "Chaleur / Saturation"
"Remove Selection" = "Supprimer la sélection"
"Boost (+6 dB)" = "Amplifier (+6 dB)"
"Attenuate (-6 dB)" = "Atténuer (-6 dB)"
"Isolate Selection" = "Isoler la sélection"
"Close" = "Fermer"
"Scan" = "Scanner"
"Connect" = "Connecter"
)LANG";

static constexpr const char* kGermanPack = R"LANG(language: Deutsch
countries: de de_DE de_AT de_CH

"Play" = "Wiedergabe"
"Stop" = "Stopp"
"Loop" = "Schleife"
"File" = "Datei"
"Select" = "Auswahl"
"Process" = "Bearbeiten"
"More DSP" = "Mehr DSP"
"Shape" = "Form"
"Spectral Tools" = "Spektral-Tools"
"Samples" = "Samples"
"Auto Map" = "Auto-Map"
"Playback" = "Wiedergabe"
"Tools" = "Werkzeuge"
"Settings" = "Einstellungen"
"Language" = "Sprache"
"Text & UI Scaling" = "Text- & UI-Skalierung"
"Quick Command Palette... (Cmd/Ctrl+K)" = "Befehlspalette... (Cmd/Ctrl+K)"
"Keyboard Shortcuts..." = "Tastaturkürzel..."
"Audio / MIDI Device Settings..." = "Audio-/MIDI-Einstellungen..."
"MIDI Input Devices" = "MIDI-Eingänge"
"MIDI Output Device" = "MIDI-Ausgang"
"Reset All Library Data..." = "Bibliothek zurücksetzen..."
"About OWMB..." = "Über OWMB..."
"LocalSend..." = "LocalSend..."
"Export Translation Template..." = "Übersetzungsvorlage exportieren..."
"Open Languages Folder" = "Sprachordner öffnen"
"Revert to Original" = "Original wiederherstellen"
"Save to Library" = "In Bibliothek speichern"
"Send to Sample Map" = "An Sample-Map senden"
"Export Edited Audio..." = "Bearbeitetes Audio exportieren..."
"Select All" = "Alles auswählen"
"Deselect All" = "Auswahl aufheben"
"Crop to Selection" = "Auf Auswahl zuschneiden"
"Reset Selection" = "Auswahl zurücksetzen"
"Snap to Zero-Crossing" = "An Nulldurchgang einrasten"
"Silence Selection" = "Auswahl stummschalten"
"Reverse Selection" = "Auswahl umkehren"
"Normalize Peak (0 dB)" = "Peak normalisieren (0 dB)"
"Gain +3 dB" = "Pegel +3 dB"
"Gain -3 dB" = "Pegel -3 dB"
"Auto-Trim Silence" = "Stille automatisch kürzen"
"Bake Fades into Audio" = "Fades einrechnen"
"Loop to Selection" = "Loop auf Auswahl"
"Snap Loop to Zero-Crossings" = "Loop an Nulldurchgang"
"Preview Loop Seam" = "Loop-Übergang vorhören"
"Add Sample(s) to Map..." = "Sample(s) hinzufügen..."
"Loris Resynthesis..." = "Loris-Resynthese..."
"Delete Selected Zone" = "Ausgewählte Zone löschen"
"Auto Map by Pitch" = "Nach Tonhöhe mappen"
"Auto Map Chromatically" = "Chromatisch mappen"
"Auto Map Velocity Layers" = "Velocity-Layer mappen"
"Auto Map Round Robin Groups" = "Round-Robin-Gruppen mappen"
"Load Sample Map..." = "Sample-Map laden..."
"Load Map from URL..." = "Map von URL laden..."
"Save / Export Sample Map..." = "Speichern / Exportieren..."
"Export Bundle / ZIP..." = "Paket / ZIP exportieren..."
"Clear All Zones" = "Alle Zonen löschen"
"Pitch Track" = "Pitch-Tracking"
"One Shot" = "One Shot"
"Random Loop" = "Zufalls-Loop"
"FX Rack" = "FX-Rack"
"Instrument View" = "Instrumentenansicht"
"Auto Sample..." = "Auto-Sampling..."
"AI Kit & Preset Builder..." = "KI-Kit- & Preset-Builder..."
"Box Select" = "Rechteckauswahl"
"Time Select" = "Zeitauswahl"
"Frequency Select" = "Frequenzauswahl"
"Lasso Select" = "Lassoauswahl"
"Ellipse Select" = "Ellipsenauswahl"
"Heal / Inpaint" = "Reparieren / Füllen"
"De-Harmonic (De-Hum)" = "De-Harmonic (De-Hum)"
"Denoise" = "Rauschen entfernen"
"Stereo Spread" = "Stereobreite"
"Warmth / Saturation" = "Wärme / Sättigung"
"Remove Selection" = "Auswahl entfernen"
"Boost (+6 dB)" = "Anheben (+6 dB)"
"Attenuate (-6 dB)" = "Absenken (-6 dB)"
"Isolate Selection" = "Auswahl isolieren"
"Close" = "Schließen"
"Scan" = "Scannen"
"Connect" = "Verbinden"
)LANG";

static constexpr const char* kTemplateEn = R"LANG(language: English (Template)
countries: en

# Copy this file, rename it (e.g. OWMB_Japanese.txt), change language/countries,
# and translate the values on the right-hand side of '='.

"File" = "File"
"Select" = "Select"
"Process" = "Process"
"Loop" = "Loop"
"More DSP" = "More DSP"
"Shape" = "Shape"
"Spectral Tools" = "Spectral Tools"
"Samples" = "Samples"
"Auto Map" = "Auto Map"
"Playback" = "Playback"
"Tools" = "Tools"
"Language" = "Language"
"Text & UI Scaling" = "Text & UI Scaling"
"Quick Command Palette... (Cmd/Ctrl+K)" = "Quick Command Palette... (Cmd/Ctrl+K)"
"Keyboard Shortcuts..." = "Keyboard Shortcuts..."
"LocalSend..." = "LocalSend..."
"Audio / MIDI Device Settings..." = "Audio / MIDI Device Settings..."
"MIDI Input Devices" = "MIDI Input Devices"
"MIDI Output Device" = "MIDI Output Device"
"Reset All Library Data..." = "Reset All Library Data..."
"About OWMB..." = "About OWMB..."
"Revert to Original" = "Revert to Original"
"Save to Library" = "Save to Library"
"Send to Sample Map" = "Send to Sample Map"
"Export Edited Audio..." = "Export Edited Audio..."
"Select All" = "Select All"
"Deselect All" = "Deselect All"
"Crop to Selection" = "Crop to Selection"
"Reset Selection" = "Reset Selection"
"Snap to Zero-Crossing" = "Snap to Zero-Crossing"
"Silence Selection" = "Silence Selection"
"Reverse Selection" = "Reverse Selection"
"Normalize Peak (0 dB)" = "Normalize Peak (0 dB)"
"Gain +3 dB" = "Gain +3 dB"
"Gain -3 dB" = "Gain -3 dB"
"Auto-Trim Silence" = "Auto-Trim Silence"
"Bake Fades into Audio" = "Bake Fades into Audio"
"Loop to Selection" = "Loop to Selection"
"Snap Loop to Zero-Crossings" = "Snap Loop to Zero-Crossings"
"Preview Loop Seam" = "Preview Loop Seam"
"Add Sample(s) to Map..." = "Add Sample(s) to Map..."
"Loris Resynthesis..." = "Loris Resynthesis..."
"Delete Selected Zone" = "Delete Selected Zone"
"Auto Map by Pitch" = "Auto Map by Pitch"
"Auto Map Chromatically" = "Auto Map Chromatically"
"Auto Map Velocity Layers" = "Auto Map Velocity Layers"
"Auto Map Round Robin Groups" = "Auto Map Round Robin Groups"
"Load Sample Map..." = "Load Sample Map..."
"Load Map from URL..." = "Load Map from URL..."
"Save / Export Sample Map..." = "Save / Export Sample Map..."
"Export Bundle / ZIP..." = "Export Bundle / ZIP..."
"Clear All Zones" = "Clear All Zones"
"Pitch Track" = "Pitch Track"
"One Shot" = "One Shot"
"Random Loop" = "Random Loop"
"FX Rack" = "FX Rack"
"Instrument View" = "Instrument View"
"Auto Sample..." = "Auto Sample..."
"AI Kit & Preset Builder..." = "AI Kit & Preset Builder..."
"Box Select" = "Box Select"
"Time Select" = "Time Select"
"Frequency Select" = "Frequency Select"
"Lasso Select" = "Lasso Select"
"Ellipse Select" = "Ellipse Select"
"Heal / Inpaint" = "Heal / Inpaint"
"De-Harmonic (De-Hum)" = "De-Harmonic (De-Hum)"
"Denoise" = "Denoise"
"Stereo Spread" = "Stereo Spread"
"Warmth / Saturation" = "Warmth / Saturation"
"Remove Selection" = "Remove Selection"
"Boost (+6 dB)" = "Boost (+6 dB)"
"Attenuate (-6 dB)" = "Attenuate (-6 dB)"
"Isolate Selection" = "Isolate Selection"
"Close" = "Close"
"Scan" = "Scan"
"Connect" = "Connect"
)LANG";
} // anonymous namespace

LocalizationManager& LocalizationManager::instance()
{
    static LocalizationManager mgr;
    return mgr;
}

juce::File LocalizationManager::getLanguagesDirectory()
{
    auto docs = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    auto dir = docs.getChildFile("OWMB_Languages");
    if (!dir.exists())
        dir.createDirectory();
    return dir;
}

juce::File LocalizationManager::exportEnglishTemplate()
{
    auto out = getLanguagesDirectory().getChildFile("OWMB_Template_en.txt");
    out.replaceWithText(juce::String::fromUTF8(kTemplateEn));
    return out;
}

juce::String LocalizationManager::getBuiltInPackText(const juce::String& code)
{
    if (code == "es") return juce::String::fromUTF8(kSpanishPack);
    if (code == "fr") return juce::String::fromUTF8(kFrenchPack);
    if (code == "de") return juce::String::fromUTF8(kGermanPack);
    return {};
}

std::vector<LanguageEntry> LocalizationManager::getAvailableLanguages() const
{
    std::vector<LanguageEntry> list;
    list.push_back({ "en", "English (Default)", true, {} });
    list.push_back({ "es", juce::String::fromUTF8("Espa\xc3\xb1" "ol"), true, {} });
    list.push_back({ "fr", juce::String::fromUTF8("Fran\xc3\xa7" "ais"), true, {} });
    list.push_back({ "de", "Deutsch", true, {} });

    auto langDir = getLanguagesDirectory();
    if (langDir.isDirectory())
    {
        auto files = langDir.findChildFiles(juce::File::findFiles, false, "*.txt");
        files.sort();
        for (const auto& f : files)
        {
            if (f.getFileName().equalsIgnoreCase("OWMB_Template_en.txt"))
                continue;

            LanguageEntry entry;
            entry.code = "custom:" + f.getFileName();
            entry.displayName = f.getFileNameWithoutExtension();
            entry.isBuiltIn = false;
            entry.externalFile = f;

            // Read "language: ..." header if present
            auto text = f.loadFileAsString();
            for (const auto& line : juce::StringArray::fromLines(text))
            {
                if (line.startsWithIgnoreCase("language:"))
                {
                    auto label = line.fromFirstOccurrenceOf(":", false, false).trim();
                    if (label.isNotEmpty())
                        entry.displayName = label;
                    break;
                }
            }
            list.push_back(entry);
        }
    }

    return list;
}

bool LocalizationManager::setLanguage(const juce::String& code)
{
    const juce::String clean = code.trim().isEmpty() ? juce::String("en") : code.trim();

    if (clean == "en")
    {
        juce::LocalisedStrings::setCurrentMappings(nullptr);
        currentCode = "en";
        return true;
    }

    const juce::String builtIn = getBuiltInPackText(clean);
    if (builtIn.isNotEmpty())
    {
        juce::LocalisedStrings::setCurrentMappings(new juce::LocalisedStrings(builtIn, false));
        currentCode = clean;
        return true;
    }

    if (clean.startsWith("custom:"))
    {
        const juce::String fileName = clean.fromFirstOccurrenceOf("custom:", false, false);
        auto file = getLanguagesDirectory().getChildFile(fileName);
        if (file.existsAsFile())
        {
            juce::LocalisedStrings::setCurrentMappings(new juce::LocalisedStrings(file, false));
            currentCode = clean;
            return true;
        }
    }

    // Unknown code -> safely fall back to English default
    juce::LocalisedStrings::setCurrentMappings(nullptr);
    currentCode = "en";
    return false;
}

juce::String LocalizationManager::getLanguageDisplayName(const juce::String& code) const
{
    for (const auto& e : getAvailableLanguages())
    {
        if (e.code == code)
            return e.displayName;
    }
    return "English (Default)";
}

} // namespace openwav
