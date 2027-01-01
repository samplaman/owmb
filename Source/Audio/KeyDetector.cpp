#include "KeyDetector.h"

#include <cmath>
#include <mutex>
#include <vector>

#if defined(OWMB_HAS_KEYFINDER)
 #include <keyfinder.h>
#endif

namespace openwav
{

namespace
{
#if defined(OWMB_HAS_KEYFINDER)
std::mutex& getKeyFinderMutex()
{
    static std::mutex mtx;
    return mtx;
}

KeyDetectionResult resultFromKeyEnum(KeyFinder::key_t key)
{
    KeyDetectionResult r;
    r.rawKeyEnum = static_cast<int>(key);

    switch (key)
    {
        case KeyFinder::A_MAJOR:      r.valid = true; r.keyTag = "#Key_A_Major";  r.displayName = "A Major";  r.camelotCode = "11B"; break;
        case KeyFinder::A_MINOR:      r.valid = true; r.keyTag = "#Key_A_Minor";  r.displayName = "A Minor";  r.camelotCode = "8A";  break;
        case KeyFinder::B_FLAT_MAJOR: r.valid = true; r.keyTag = "#Key_Bb_Major"; r.displayName = "Bb Major"; r.camelotCode = "6B";  break;
        case KeyFinder::B_FLAT_MINOR: r.valid = true; r.keyTag = "#Key_Bb_Minor"; r.displayName = "Bb Minor"; r.camelotCode = "3A";  break;
        case KeyFinder::B_MAJOR:      r.valid = true; r.keyTag = "#Key_B_Major";  r.displayName = "B Major";  r.camelotCode = "1B";  break;
        case KeyFinder::B_MINOR:      r.valid = true; r.keyTag = "#Key_B_Minor";  r.displayName = "B Minor";  r.camelotCode = "10A"; break;
        case KeyFinder::C_MAJOR:      r.valid = true; r.keyTag = "#Key_C_Major";  r.displayName = "C Major";  r.camelotCode = "8B";  break;
        case KeyFinder::C_MINOR:      r.valid = true; r.keyTag = "#Key_C_Minor";  r.displayName = "C Minor";  r.camelotCode = "5A";  break;
        case KeyFinder::D_FLAT_MAJOR: r.valid = true; r.keyTag = "#Key_Db_Major"; r.displayName = "Db Major"; r.camelotCode = "3B";  break;
        case KeyFinder::D_FLAT_MINOR: r.valid = true; r.keyTag = "#Key_Db_Minor"; r.displayName = "Db Minor"; r.camelotCode = "12A"; break;
        case KeyFinder::D_MAJOR:      r.valid = true; r.keyTag = "#Key_D_Major";  r.displayName = "D Major";  r.camelotCode = "10B"; break;
        case KeyFinder::D_MINOR:      r.valid = true; r.keyTag = "#Key_D_Minor";  r.displayName = "D Minor";  r.camelotCode = "7A";  break;
        case KeyFinder::E_FLAT_MAJOR: r.valid = true; r.keyTag = "#Key_Eb_Major"; r.displayName = "Eb Major"; r.camelotCode = "5B";  break;
        case KeyFinder::E_FLAT_MINOR: r.valid = true; r.keyTag = "#Key_Eb_Minor"; r.displayName = "Eb Minor"; r.camelotCode = "2A";  break;
        case KeyFinder::E_MAJOR:      r.valid = true; r.keyTag = "#Key_E_Major";  r.displayName = "E Major";  r.camelotCode = "12B"; break;
        case KeyFinder::E_MINOR:      r.valid = true; r.keyTag = "#Key_E_Minor";  r.displayName = "E Minor";  r.camelotCode = "9A";  break;
        case KeyFinder::F_MAJOR:      r.valid = true; r.keyTag = "#Key_F_Major";  r.displayName = "F Major";  r.camelotCode = "7B";  break;
        case KeyFinder::F_MINOR:      r.valid = true; r.keyTag = "#Key_F_Minor";  r.displayName = "F Minor";  r.camelotCode = "4A";  break;
        case KeyFinder::G_FLAT_MAJOR: r.valid = true; r.keyTag = "#Key_Gb_Major"; r.displayName = "Gb Major"; r.camelotCode = "2B";  break;
        case KeyFinder::G_FLAT_MINOR: r.valid = true; r.keyTag = "#Key_Gb_Minor"; r.displayName = "Gb Minor"; r.camelotCode = "11A"; break;
        case KeyFinder::G_MAJOR:      r.valid = true; r.keyTag = "#Key_G_Major";  r.displayName = "G Major";  r.camelotCode = "9B";  break;
        case KeyFinder::G_MINOR:      r.valid = true; r.keyTag = "#Key_G_Minor";  r.displayName = "G Minor";  r.camelotCode = "6A";  break;
        case KeyFinder::A_FLAT_MAJOR: r.valid = true; r.keyTag = "#Key_Ab_Major"; r.displayName = "Ab Major"; r.camelotCode = "4B";  break;
        case KeyFinder::A_FLAT_MINOR: r.valid = true; r.keyTag = "#Key_Ab_Minor"; r.displayName = "Ab Minor"; r.camelotCode = "1A";  break;
        case KeyFinder::SILENCE:
        default:
            r.valid = false;
            break;
    }
    return r;
}
#endif
} // namespace

KeyDetectionResult KeyDetector::detectKey(const juce::AudioBuffer<float>& buffer,
                                          double sampleRate,
                                          double maxSeconds)
{
    const int numChannels = buffer.getNumChannels();
    const int totalSamples = buffer.getNumSamples();
    if (numChannels <= 0 || totalSamples <= 0 || sampleRate <= 0.0)
        return {};

    // Cap analysis length (default 45s) for fast scanning on long stems/songs.
    const int maxSamples = (maxSeconds > 0.0)
        ? static_cast<int>(std::min<double>(static_cast<double>(totalSamples), maxSeconds * sampleRate))
        : totalSamples;
    const int startOffset = (totalSamples > maxSamples) ? (totalSamples - maxSamples) / 2 : 0;

    std::vector<float> mono(static_cast<size_t>(maxSamples), 0.0f);
    const float invCh = 1.0f / static_cast<float>(numChannels);
    for (int ch = 0; ch < numChannels; ++ch)
    {
        const float* src = buffer.getReadPointer(ch, startOffset);
        for (int i = 0; i < maxSamples; ++i)
            mono[static_cast<size_t>(i)] += src[i] * invCh;
    }

    return detectKey(mono.data(), maxSamples, sampleRate, maxSeconds);
}

KeyDetectionResult KeyDetector::detectKey(const float* monoSamples,
                                          int numSamples,
                                          double sampleRate,
                                          double /*maxSeconds*/)
{
    KeyDetectionResult result;
    if (monoSamples == nullptr || numSamples < 2048 || sampleRate <= 0.0)
        return result;

#if defined(OWMB_HAS_KEYFINDER)
    // Skip near-silent buffers before running FFTW/KeyFinder.
    double energySq = 0.0;
    for (int i = 0; i < numSamples; ++i)
        energySq += static_cast<double>(monoSamples[i]) * static_cast<double>(monoSamples[i]);
    const double rms = std::sqrt(energySq / static_cast<double>(numSamples));
    if (rms < 1e-4)
        return result;

    // libKeyFinder uses FFTW3 plans (fftw_plan_dft_1d is not thread-safe).
    try
    {
        std::lock_guard<std::mutex> lock(getKeyFinderMutex());

        KeyFinder::AudioData audio;
        audio.setFrameRate(static_cast<unsigned int>(std::llround(sampleRate)));
        audio.setChannels(1);
        audio.addToSampleCount(static_cast<unsigned int>(numSamples));
        for (int i = 0; i < numSamples; ++i)
            audio.setSample(static_cast<unsigned int>(i), monoSamples[i]);

        KeyFinder::KeyFinder kf;
        const KeyFinder::key_t key = kf.keyOfAudio(audio);
        return resultFromKeyEnum(key);
    }
    catch (...)
    {
        return {};
    }
#else
    juce::ignoreUnused(monoSamples, numSamples, sampleRate);
    return result;
#endif
}

juce::String KeyDetector::formatKeyTagForDisplay(const juce::String& keyTag)
{
    if (!keyTag.startsWithIgnoreCase("#Key_"))
        return {};
    return keyTag.substring(5).replaceCharacter('_', ' ');
}

juce::String KeyDetector::camelotCodeForKeyTag(const juce::String& keyTag)
{
    struct Entry { const char* tag; const char* code; };
    static const Entry kTable[] = {
        { "#Key_A_Major",  "11B" }, { "#Key_A_Minor",  "8A"  },
        { "#Key_Bb_Major", "6B"  }, { "#Key_Bb_Minor", "3A"  },
        { "#Key_A#_Major", "6B"  }, { "#Key_A#_Minor", "3A"  },
        { "#Key_B_Major",  "1B"  }, { "#Key_B_Minor",  "10A" },
        { "#Key_C_Major",  "8B"  }, { "#Key_C_Minor",  "5A"  },
        { "#Key_Db_Major", "3B"  }, { "#Key_Db_Minor", "12A" },
        { "#Key_C#_Major", "3B"  }, { "#Key_C#_Minor", "12A" },
        { "#Key_D_Major",  "10B" }, { "#Key_D_Minor",  "7A"  },
        { "#Key_Eb_Major", "5B"  }, { "#Key_Eb_Minor", "2A"  },
        { "#Key_D#_Major", "5B"  }, { "#Key_D#_Minor", "2A"  },
        { "#Key_E_Major",  "12B" }, { "#Key_E_Minor",  "9A"  },
        { "#Key_F_Major",  "7B"  }, { "#Key_F_Minor",  "4A"  },
        { "#Key_Gb_Major", "2B"  }, { "#Key_Gb_Minor", "11A" },
        { "#Key_F#_Major", "2B"  }, { "#Key_F#_Minor", "11A" },
        { "#Key_G_Major",  "9B"  }, { "#Key_G_Minor",  "6A"  },
        { "#Key_Ab_Major", "4B"  }, { "#Key_Ab_Minor", "1A"  },
        { "#Key_G#_Major", "4B"  }, { "#Key_G#_Minor", "1A"  },
    };
    for (const auto& e : kTable)
    {
        if (keyTag.equalsIgnoreCase(e.tag))
            return e.code;
    }
    return {};
}

} // namespace openwav
