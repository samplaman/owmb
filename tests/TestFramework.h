#pragma once

// Small header-only assertion/registry harness. No external fetch: keeps the build reproducible
// and offline. Every case is registered at static-init time, then run by main().
//
// Test bodies are written inline in the OW_TEST definition, so the generated function name is the
// only name in play and there is nothing to collide with.

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_core/juce_core.h>
 #include <juce_audio_basics/juce_audio_basics.h>
#endif

#include <cmath>
#include <cstdio>
#include <exception>
#include <functional>
#include <vector>

namespace owtest
{

struct Case
{
    const char* suite;
    const char* name;
    std::function<bool()> fn;
};

inline std::vector<Case>& cases()
{
    static std::vector<Case> registry;
    return registry;
}

struct Registrar
{
    Registrar(const char* suite, const char* name, std::function<bool()> fn)
    {
        cases().push_back({ suite, name, std::move(fn) });
    }
};

struct Failure
{
    const char* file;
    int line { 0 };
    juce::String message;
};

inline std::vector<Failure>& failures()
{
    static std::vector<Failure> f;
    return f;
}

inline bool check(bool ok, const char* file, int line, const juce::String& expr, const juce::String& detail = {})
{
    if (!ok)
        failures().push_back({ file, line, expr + (detail.isNotEmpty() ? " (" + detail + ")" : "") });
    return ok;
}

// The value checks take the values, not the expressions, so an argument is evaluated once: a check
// on a function with side effects (a cache prune, an index rebuild) must not run twice.
template <typename A, typename B>
inline bool check_eq(const A& a, const B& b, const char* file, int line, const char* expr)
{
    if (a == b)
        return true;

    failures().push_back({ file, line, juce::String(expr) + " (" + juce::String(a) + " vs " + juce::String(b) + ")" });
    return false;
}

template <typename A, typename B>
inline bool check_near(const A& a, const B& b, double eps, const char* file, int line, const char* expr)
{
    if (std::abs(static_cast<double>(a) - static_cast<double>(b)) <= eps)
        return true;

    failures().push_back({ file, line, juce::String(expr) + " (" + juce::String(a) + " vs " + juce::String(b) + ")" });
    return false;
}

#define OW_CHECK(expr) owtest::check((expr), __FILE__, __LINE__, #expr)
#define OW_CHECK_EQ(a, b) owtest::check_eq((a), (b), __FILE__, __LINE__, #a " == " #b)
#define OW_CHECK_NEAR(a, b, eps) owtest::check_near((a), (b), (eps), __FILE__, __LINE__, #a " ~= " #b)

#define OW_TEST(suite, name) \
    static bool name(); \
    static owtest::Registrar registrar_##name(suite, #name, name); \
    static bool name()

inline int run(const char* suiteFilter = nullptr)
{
    int passed = 0, failed = 0;
    for (const auto& c : cases())
    {
        if (suiteFilter && juce::String(c.suite) != juce::String(suiteFilter))
            continue;

        failures().clear();
        bool ok = false;
        try
        {
            ok = c.fn();
        }
        catch (const std::exception& e)
        {
            failures().push_back({ "exception", 0, e.what() });
        }

        if (!failures().empty())
            ok = false;

        if (ok)
        {
            ++passed;
            std::printf("  ok      %s::%s\n", c.suite, c.name);
        }
        else
        {
            ++failed;
            std::printf("  FAILED  %s::%s\n", c.suite, c.name);
            for (const auto& f : failures())
                std::printf("          %s:%d  %s\n", f.file, f.line, f.message.toRawUTF8());
        }
    }

    std::printf("\n%d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}

} // namespace owtest
