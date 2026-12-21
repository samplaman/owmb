#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_gui_basics/juce_gui_basics.h>
 #include <BinaryData.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace openwav
{

class RackGrungeTexture
{
public:
    static const juce::Image& getMaskImage()
    {
        static const juce::Image cached = loadEmbeddedMask();
        return cached;
    }

    static void drawOnRackPanel(juce::Graphics& g,
                                const juce::Rectangle<float>& bounds,
                                float earWidth,
                                std::uint32_t seed)
    {
        const auto& tex = getMaskImage();
        if (!tex.isValid() || bounds.isEmpty())
            return;

        g.saveState();
        juce::Path clipPath;
        clipPath.addRoundedRectangle(bounds, 5.0f);
        g.reduceClipRegion(clipPath);

        // Slice a unique horizontal band of the high-res worn steel texture per rack unit
        // so every module displays distinct chipped paint, scratches & heavy road wear.
        const float targetAspect = bounds.getWidth() / std::max(1.0f, bounds.getHeight());
        const int texW = tex.getWidth();
        const int texH = tex.getHeight();
        int srcW = texW;
        int srcH = juce::jlimit(64, texH, static_cast<int>(std::round(static_cast<float>(srcW) / targetAspect)));
        if (srcH < texH / 3)
            srcH = texH / 3; // Preserve rich recognizable paint chips & scratches

        const int maxSrcY = std::max(0, texH - srcH);
        const int srcY = (maxSrcY > 0) ? static_cast<int>(seed % static_cast<std::uint32_t>(maxSrcY + 1)) : 0;

        // Very subtle worn-steel texture hint
        g.setOpacity(0.09f);
        g.drawImage(tex,
                    static_cast<int>(bounds.getX()), static_cast<int>(bounds.getY()),
                    static_cast<int>(bounds.getWidth()) + 1, static_cast<int>(bounds.getHeight()) + 1,
                    0, srcY, srcW, srcH);

        // Clean finish wash keeps text/controls sharp
        g.setOpacity(1.0f);
        g.setColour(juce::Colour(8, 8, 7).withAlpha(0.08f));
        g.fillRect(bounds);

        // Extra edge paint chips along rack-ear seams & front chamfers
        juce::Random rng(static_cast<juce::int64>(seed ^ 0x9E3779B9u));
        const float leftSeam = bounds.getX() + earWidth;
        const float rightSeam = bounds.getRight() - earWidth;

        for (int i = 0; i < 36; ++i)
        {
            const bool isTop = rng.nextBool();
            const float x = bounds.getX() + rng.nextFloat() * bounds.getWidth();
            const float y = isTop ? (bounds.getY() + 1.0f + rng.nextFloat() * 3.0f)
                                  : (bounds.getBottom() - 1.5f - rng.nextFloat() * 3.5f);
            const float w = 1.5f + rng.nextFloat() * 8.0f;
            const float h = 0.8f + rng.nextFloat() * 2.0f;
            const float alpha = 0.04f + rng.nextFloat() * 0.05f;
            g.setColour(rng.nextFloat() > 0.2f
                ? juce::Colour(185, 180, 168).withAlpha(alpha)
                : juce::Colour(125, 80, 44).withAlpha(alpha * 0.8f));
            g.fillRect(x, y, w, h);
        }

        for (int i = 0; i < 18; ++i)
        {
            const bool onLeft = rng.nextBool();
            const float sx = onLeft ? (leftSeam + rng.nextFloat() * 4.5f)
                                    : (rightSeam - 1.5f - rng.nextFloat() * 4.5f);
            const float sy = bounds.getY() + 4.0f + rng.nextFloat() * (bounds.getHeight() - 8.0f);
            g.setColour(juce::Colour(176, 170, 158).withAlpha(0.03f + rng.nextFloat() * 0.05f));
            g.fillRect(sx, sy, 1.2f + rng.nextFloat() * 2.4f, 2.0f + rng.nextFloat() * 9.0f);
        }

        g.restoreState();
    }

private:
    static juce::Image loadEmbeddedMask()
    {
        return juce::ImageCache::getFromMemory(BinaryData::rack_heavy_wear_jpg,
                                               BinaryData::rack_heavy_wear_jpgSize);
    }
};

} // namespace openwav
