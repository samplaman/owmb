#include "CommunityLibrariesComponent.h"
#include "OpenWavLookAndFeel.h"
#include "SampleMapComponent.h"
#include "ToastOverlay.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <set>

namespace openwav
{

namespace
{
constexpr const char* kCommunityApiUrl    = "https://www.owmbaudio.com/api/libraries";
constexpr const char* kCommunitySiteUrl   = "https://www.owmbaudio.com/libraries";
constexpr const char* kCommunityUploadUrl = "https://www.owmbaudio.com/upload";

juce::URL::InputStreamOptions makeCommunityHttpOptions(int timeoutMs = 15000, bool acceptJson = false)
{
    juce::String headers = "User-Agent: OWMB-Desktop/1.0\r\n";
    if (acceptJson)
        headers += "Accept: application/json\r\n";

    return juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
        .withConnectionTimeoutMs(timeoutMs)
        .withNumRedirectsToFollow(8)
        .withExtraHeaders(headers);
}

juce::Colour accentForCategory(const juce::String& category)
{
    const auto lower = category.toLowerCase();
    if (lower.contains("drum") || lower.contains("perc"))
        return juce::Colour::fromRGB(245, 158, 11);
    if (lower.contains("piano") || lower.contains("acoustic"))
        return juce::Colour::fromRGB(56, 189, 248);
    if (lower.contains("synth") || lower.contains("key"))
        return juce::Colour::fromRGB(168, 85, 247);
    if (lower.contains("bass") || lower.contains("808"))
        return juce::Colour::fromRGB(239, 68, 68);
    if (lower.contains("vocal"))
        return juce::Colour::fromRGB(236, 72, 153);
    if (lower.contains("fx") || lower.contains("foley"))
        return juce::Colour::fromRGB(20, 184, 166);
    if (lower.contains("instrument") || lower.contains("map"))
        return OpenWavLookAndFeel::accentCyan;
    return OpenWavLookAndFeel::accentBlue;
}

juce::String detectAudioExtensionFromHeader(const unsigned char* hdr, size_t len)
{
    if (len >= 12 && hdr[0] == 'R' && hdr[1] == 'I' && hdr[2] == 'F' && hdr[3] == 'F')
    {
        if (hdr[8] == 's' && hdr[9] == 'f' && hdr[10] == 'b' && hdr[11] == 'k')
            return ".sf2";
        if (hdr[8] == 'W' && hdr[9] == 'A' && hdr[10] == 'V' && hdr[11] == 'E')
            return ".wav";
    }
    if (len >= 4)
    {
        if (hdr[0] == 'R' && hdr[1] == 'I' && hdr[2] == 'F' && hdr[3] == 'F') return ".wav";
        if (hdr[0] == 'f' && hdr[1] == 'L' && hdr[2] == 'a' && hdr[3] == 'C') return ".flac";
        if (hdr[0] == 'O' && hdr[1] == 'g' && hdr[2] == 'g' && hdr[3] == 'S') return ".ogg";
        if (hdr[0] == 'F' && hdr[1] == 'O' && hdr[2] == 'R' && hdr[3] == 'M') return ".aiff";
        if (hdr[0] == 'I' && hdr[1] == 'D' && hdr[2] == '3') return ".mp3";
        if (hdr[0] == 0xFF && (hdr[1] & 0xE0) == 0xE0) return ".mp3";
    }
    return ".wav";
}

void repairMisnamedSoundFontFilesInDirectory(const juce::File& dir)
{
    if (!dir.isDirectory())
        return;

    juce::Array<juce::File> wavFiles;
    dir.findChildFiles(wavFiles, juce::File::findFiles, true, "*.wav;*.download");
    for (const auto& f : wavFiles)
    {
        unsigned char hdr[16] = {};
        int n = 0;
        {
            juce::FileInputStream fin(f);
            if (fin.openedOk())
                n = fin.read(hdr, sizeof(hdr));
        }
        if (n >= 12
            && hdr[0] == 'R' && hdr[1] == 'I' && hdr[2] == 'F' && hdr[3] == 'F'
            && hdr[8] == 's' && hdr[9] == 'f' && hdr[10] == 'b' && hdr[11] == 'k')
        {
            const juce::File sf2File = f.withFileExtension(".sf2");
            if (!sf2File.existsAsFile())
                f.moveFileTo(sf2File);
        }
    }
}

bool directoryHasLoadableContent(const juce::File& dir)
{
    if (!dir.isDirectory())
        return false;

    juce::Array<juce::File> files;
    dir.findChildFiles(files, juce::File::findFiles, true,
                       "*.sfz;*.sf2;*.exs;*.adv;*.adg;*.xpm;*.multisample;*.dspreset;*.dslibrary;*.owmap;*.samplemap;*.xml;*.wav;*.flac;*.aif;*.aiff;*.mp3;*.ogg;*.m4a;*.caf");
    for (const auto& f : files)
    {
        const auto fn = f.getFileName();
        if (fn.startsWith("._") || fn.startsWith(".") || f.getFullPathName().contains("__MACOSX"))
            continue;
        return true;
    }
    return false;
}
} // namespace

// =============================================================================
//  LibraryCardComponent
// =============================================================================
class CommunityLibrariesComponent::LibraryCardComponent : public juce::Component,
                                                          private juce::Timer
{
public:
    LibraryCardComponent(CommunityLibrariesComponent& ownerComp, const juce::String& librarySlug)
        : owner(ownerComp), slug(librarySlug)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);

        primaryBtn.onClick = [this] {
            owner.selectLibrary(slug);
            owner.downloadOrLoadLibrary(slug, true, false);
        };
        addAndMakeVisible(primaryBtn);

        rackBtn.setButtonText("Sampler");
        rackBtn.setTooltip("Download (if needed) and replace the currently active Sampler slot instead of adding a new Rack slot");
        rackBtn.onClick = [this] {
            owner.selectLibrary(slug);
            owner.downloadOrLoadLibrary(slug, false, false);
        };
        addAndMakeVisible(rackBtn);

        cancelBtn.setButtonText("X");
        cancelBtn.setTooltip("Cancel download");
        cancelBtn.onClick = [this] {
            owner.cancelDownload(slug);
        };
        addChildComponent(cancelBtn);

        previewBtn.setTooltip("Preview audio demo");
        previewBtn.onClick = [this] {
            owner.togglePreview(slug);
        };
        addChildComponent(previewBtn);
    }

    const juce::String& getSlug() const { return slug; }

    void syncFromItem(const CommunityLibraryItem& item, bool isSelectedCard)
    {
        snapshot = item;
        selected = isSelectedCard;

        const bool busy = item.isDownloading || item.isExtracting;
        primaryBtn.setVisible(!busy);
        rackBtn.setVisible(false);
        cancelBtn.setVisible(item.isDownloading);

        if (busy || item.isPreviewLoading)
        {
            if (!isTimerRunning())
                startTimerHz(30);
        }
        else if (isTimerRunning())
        {
            stopTimer();
        }

        if (!busy)
        {
            if (item.isInstalled)
            {
                primaryBtn.setButtonText("Load to Rack");
                primaryBtn.setTooltip("Load downloaded library into a new Sampler Rack slot");
                primaryBtn.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.28f));
                primaryBtn.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan.brighter(0.25f));
            }
            else if (item.isFailed)
            {
                primaryBtn.setButtonText("Retry Download");
                primaryBtn.setTooltip(item.failReason.isNotEmpty() ? ("Failed: " + item.failReason) : "Retry downloading library");
                primaryBtn.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::favoriteRed.withAlpha(0.22f));
                primaryBtn.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::favoriteRed.brighter(0.25f));
            }
            else
            {
                primaryBtn.setButtonText("Download & Rack");
                primaryBtn.setTooltip("Download library from owmbaudio.com and load straight into a new Sampler Rack slot");
                primaryBtn.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentBlue.withAlpha(0.30f));
                primaryBtn.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::textPrimary);
            }

            rackBtn.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::bgDark.withAlpha(0.6f));
            rackBtn.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::textSecondary);
        }

        const bool hasPreview = item.previewUrl.isNotEmpty();
        previewBtn.setVisible(hasPreview);
        if (hasPreview)
        {
            if (item.isPreviewLoading)
                previewBtn.setButtonText("...");
            else if (item.isPreviewPlaying)
                previewBtn.setButtonText("Stop");
            else
                previewBtn.setButtonText("Play");
            previewBtn.setToggleState(item.isPreviewPlaying, juce::dontSendNotification);
        }

        resized();
        repaint();
    }

    void mouseEnter(const juce::MouseEvent&) override
    {
        hovered = true;
        repaint();
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        hovered = false;
        repaint();
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        juce::ignoreUnused(e);
        owner.selectLibrary(slug);
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        juce::ignoreUnused(e);
        owner.selectLibrary(slug);
        owner.downloadOrLoadLibrary(slug, false, false);
    }

    void paint(juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat().reduced(1.0f);
        const float radius = 9.0f;

        // Card background (opaque composited color so text fade-out blends seamlessly)
        const juce::Colour cardBgColour = hovered
            ? OpenWavLookAndFeel::bgDark.interpolatedWith(OpenWavLookAndFeel::bgHover, 0.75f)
            : OpenWavLookAndFeel::bgCard;
        g.setColour(cardBgColour);
        g.fillRoundedRectangle(bounds, radius);

        // Cover area (top 116px)
        auto coverRect = bounds.withHeight(116.0f);
        {
            juce::Graphics::ScopedSaveState ss(g);
            juce::Path clipPath;
            clipPath.addRoundedRectangle(coverRect.getX(), coverRect.getY(),
                                         coverRect.getWidth(), coverRect.getHeight(),
                                         radius, radius, true, true, false, false);
            g.reduceClipRegion(clipPath);

            const auto catAccent = accentForCategory(snapshot.category);
            if (snapshot.coverImage.isValid())
            {
                g.drawImage(snapshot.coverImage, coverRect,
                            juce::RectanglePlacement::fillDestination | juce::RectanglePlacement::centred);
            }
            else
            {
                juce::ColourGradient grad(catAccent.withAlpha(0.32f), coverRect.getTopLeft(),
                                          OpenWavLookAndFeel::bgDark, coverRect.getBottomRight(), false);
                g.setGradientFill(grad);
                g.fillRect(coverRect);

                // Subtle decorative waveform bars in fallback cover
                g.setColour(catAccent.withAlpha(0.30f));
                const int bars = 18;
                const float barW = 4.0f;
                const float gap = 4.0f;
                const float totalW = bars * barW + (bars - 1) * gap;
                const float startX = coverRect.getCentreX() - totalW * 0.5f;
                const float midY = coverRect.getCentreY() + 4.0f;
                for (int i = 0; i < bars; ++i)
                {
                    float phase = static_cast<float>(i) * 0.55f + static_cast<float>(snapshot.id % 7);
                    float h = 10.0f + 26.0f * std::abs(std::sin(phase));
                    g.fillRoundedRectangle(startX + i * (barW + gap), midY - h * 0.5f, barW, h, 2.0f);
                }
            }

            // Bottom dark scrim for contrast
            juce::ColourGradient scrim(juce::Colours::transparentBlack, coverRect.getX(), coverRect.getY() + 44.0f,
                                       OpenWavLookAndFeel::bgDark.withAlpha(0.86f), coverRect.getX(), coverRect.getBottom(), false);
            g.setGradientFill(scrim);
            g.fillRect(coverRect);
        }

        // Top-left category pill
        if (snapshot.category.isNotEmpty())
        {
            auto catFont = OpenWavLookAndFeel::getCaptionFont(10.0f);
            float catW = std::min(coverRect.getWidth() - 96.0f, catFont.getStringWidthFloat(snapshot.category) + 14.0f);
            auto pill = juce::Rectangle<float>(coverRect.getX() + 8.0f, coverRect.getY() + 8.0f, catW, 19.0f);
            g.setColour(OpenWavLookAndFeel::bgDark.withAlpha(0.80f));
            g.fillRoundedRectangle(pill, 9.5f);
            g.setColour(accentForCategory(snapshot.category).withAlpha(0.75f));
            g.drawRoundedRectangle(pill, 9.5f, 1.0f);
            g.setColour(OpenWavLookAndFeel::textPrimary);
            g.setFont(catFont);
            g.drawFittedText(snapshot.category, pill.reduced(6.0f, 0.0f).toNearestInt(), juce::Justification::centred, 1);
        }

        // Top-right status pill (Installed / External)
        if (snapshot.isInstalled || snapshot.storageBackend.equalsIgnoreCase("external"))
        {
            const juce::String badgeText = snapshot.isInstalled ? "DOWNLOADED" : "EXTERNAL";
            const juce::Colour badgeCol = snapshot.isInstalled ? juce::Colour::fromRGB(34, 197, 94)
                                                               : juce::Colour::fromRGB(245, 158, 11);
            auto badgeFont = OpenWavLookAndFeel::getSectionHeaderFont(9.2f);
            float badgeW = badgeFont.getStringWidthFloat(badgeText) + 14.0f;
            auto pill = juce::Rectangle<float>(coverRect.getRight() - badgeW - 8.0f, coverRect.getY() + 8.0f, badgeW, 19.0f);
            g.setColour(OpenWavLookAndFeel::bgDark.withAlpha(0.84f));
            g.fillRoundedRectangle(pill, 9.5f);
            g.setColour(badgeCol.withAlpha(0.85f));
            g.drawRoundedRectangle(pill, 9.5f, 1.0f);
            g.setColour(badgeCol.brighter(0.25f));
            g.setFont(badgeFont);
            g.drawText(badgeText, pill.toNearestInt(), juce::Justification::centred, false);
        }

        // Body content area
        auto body = bounds.withTrimmedTop(120.0f).reduced(11.0f, 6.0f);
        auto footerArea = body.removeFromBottom(32.0f);
        body.removeFromBottom(6.0f);
        auto infoRow = body.removeFromBottom(20.0f);
        body.removeFromBottom(6.0f);

        // Title
        auto titleRow = body.removeFromTop(20.0f);
        g.setColour(OpenWavLookAndFeel::textPrimary);
        g.setFont(OpenWavLookAndFeel::getBodyFont(13.5f, true));
        g.drawFittedText(snapshot.title, titleRow.toNearestInt(), juce::Justification::centredLeft, 1);

        // Author + relative date
        auto metaRow = body.removeFromTop(16.0f);
        juce::String authorStr = "by @" + (snapshot.authorDisplayName.isNotEmpty() ? snapshot.authorDisplayName : snapshot.authorUsername);
        const auto relDate = formatRelativeDate(snapshot.createdAt);
        if (relDate.isNotEmpty())
            authorStr += "  " + juce::String::fromUTF8("\xC2\xB7") + "  " + relDate;
        g.setColour(OpenWavLookAndFeel::textSecondary);
        g.setFont(OpenWavLookAndFeel::getCaptionFont(10.5f));
        g.drawFittedText(authorStr, metaRow.toNearestInt(), juce::Justification::centredLeft, 1);

        body.removeFromTop(4.0f);

        // Description (strictly clipped to 2-3 lines with smooth bottom fade-out when overflowing)
        auto descArea = body;
        if (descArea.getHeight() > 6.0f && descArea.getWidth() > 20.0f)
        {
            juce::String desc = snapshot.description.isNotEmpty()
                ? snapshot.description
                : "Community sample library submitted to owmbaudio.com";
            desc = desc.replace("\r\n", " ").replace("\n", " ").replace("\r", " ");
            while (desc.contains("  "))
                desc = desc.replace("  ", " ");
            desc = desc.trim();

            juce::AttributedString attr;
            attr.setJustification(juce::Justification::topLeft);
            attr.setWordWrap(juce::AttributedString::WordWrap::byWord);
            attr.setLineSpacing(1.5f);
            attr.append(desc, OpenWavLookAndFeel::getBodyFont(11.2f, false),
                        OpenWavLookAndFeel::textSecondary.withAlpha(0.92f));

            juce::TextLayout layout;
            layout.createLayout(attr, descArea.getWidth());

            {
                juce::Graphics::ScopedSaveState ss(g);
                g.reduceClipRegion(descArea.toNearestInt());
                layout.draw(g, descArea);

                if (layout.getHeight() > descArea.getHeight() - 1.0f || layout.getNumLines() > 3)
                {
                    const float fadeH = std::min(descArea.getHeight() * 0.55f, 20.0f);
                    auto fadeRect = descArea.withTop(descArea.getBottom() - fadeH);
                    juce::ColourGradient fadeGrad(cardBgColour.withAlpha(0.0f), fadeRect.getX(), fadeRect.getY(),
                                                  cardBgColour, fadeRect.getX(), fadeRect.getBottom(), false);
                    g.setGradientFill(fadeGrad);
                    g.fillRect(fadeRect);
                }
            }
        }

        // Format pills + size/downloads strip (pinned cleanly above action buttons)
        float px = infoRow.getX();
        auto pillFont = OpenWavLookAndFeel::getMonoFont(9.5f, true);
        g.setFont(pillFont);

        int maxFormats = std::min(3, snapshot.formats.size());
        for (int i = 0; i < maxFormats; ++i)
        {
            const auto fmt = snapshot.formats[i].toUpperCase();
            float w = pillFont.getStringWidthFloat(fmt) + 10.0f;
            if (px + w > infoRow.getRight() - 95.0f)
                break;
            auto r = juce::Rectangle<float>(px, infoRow.getY() + 1.0f, w, 17.0f);
            g.setColour(OpenWavLookAndFeel::bgHeader);
            g.fillRoundedRectangle(r, 4.0f);
            g.setColour(OpenWavLookAndFeel::borderColour.brighter(0.18f));
            g.drawRoundedRectangle(r, 4.0f, 1.0f);
            g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.9f));
            g.drawText(fmt, r.toNearestInt(), juce::Justification::centred, false);
            px += w + 4.0f;
        }

        // Right-aligned size & download count
        const auto dotSep = juce::String::fromUTF8(" \xC2\xB7 ");
        const auto dlArrow = juce::String::fromUTF8("\xE2\x86\x93");
        juce::String stats;
        if (snapshot.fileCount > 0)
            stats += juce::String(snapshot.fileCount) + " files" + dotSep;
        if (snapshot.humanSize.isNotEmpty())
            stats += snapshot.humanSize;
        else if (snapshot.fileSize > 0)
            stats += formatBytes(snapshot.fileSize);
        if (snapshot.downloads > 0)
            stats += dotSep + dlArrow + juce::String(snapshot.downloads);

        g.setColour(OpenWavLookAndFeel::textSecondary);
        g.setFont(OpenWavLookAndFeel::getCaptionFont(10.2f));
        g.drawFittedText(stats, juce::Rectangle<int>(static_cast<int>(px + 4.0f),
                                                     static_cast<int>(infoRow.getY()),
                                                     std::max(0, static_cast<int>(infoRow.getRight() - px - 4.0f)),
                                                     static_cast<int>(infoRow.getHeight())),
                         juce::Justification::centredRight, 1);

        // Progress bar & animated loading overlay when downloading or extracting
        if (snapshot.isDownloading || snapshot.isExtracting)
        {
            // Cover overlay with crisp rotating arc spinner + status readout
            const auto coverOverlay = bounds.withHeight(115.0f).reduced(1.0f, 1.0f);
            g.setColour(OpenWavLookAndFeel::bgDark.withAlpha(0.62f));
            g.fillRoundedRectangle(coverOverlay, 6.0f);

            const float cx = coverOverlay.getCentreX();
            const float cy = coverOverlay.getCentreY() - 6.0f;
            const float spinnerR = 16.0f;

            // Track ring
            g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.55f));
            g.drawEllipse(cx - spinnerR, cy - spinnerR, spinnerR * 2.0f, spinnerR * 2.0f, 2.5f);

            // Rotating arc
            juce::Path arc;
            const float startAngle = animPhase;
            const float sweepAngle = snapshot.isExtracting
                ? 2.2f
                : (snapshot.totalBytes > 0
                    ? std::max(0.55f, static_cast<float>(juce::jlimit(0.05, 0.95, snapshot.progress)) * juce::MathConstants<float>::twoPi)
                    : 1.85f);
            arc.addCentredArc(cx, cy, spinnerR, spinnerR, 0.0f, startAngle, startAngle + sweepAngle, true);
            g.setColour(OpenWavLookAndFeel::accentCyan);
            g.strokePath(arc, juce::PathStrokeType(2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            juce::String centerTxt;
            if (snapshot.isExtracting)
                centerTxt = "LOADING...";
            else if (snapshot.totalBytes > 0)
                centerTxt = juce::String(juce::roundToInt(snapshot.progress * 100.0)) + "%";
            else
                centerTxt = "DOWNLOADING";

            g.setFont(OpenWavLookAndFeel::getSectionHeaderFont(9.5f));
            g.setColour(OpenWavLookAndFeel::textPrimary);
            g.drawText(centerTxt,
                       juce::Rectangle<float>(coverOverlay.getX(), cy + spinnerR + 5.0f, coverOverlay.getWidth(), 16.0f).toNearestInt(),
                       juce::Justification::centred, false);

            // Footer progress bar
            auto barArea = footerArea.withTrimmedRight(snapshot.isDownloading ? 32.0f : 0.0f).reduced(0.0f, 2.0f);
            g.setColour(OpenWavLookAndFeel::bgDark);
            g.fillRoundedRectangle(barArea, 5.0f);

            const bool indeterminate = snapshot.isExtracting || (snapshot.totalBytes <= 0 && snapshot.progress <= 0.005);
            if (indeterminate)
            {
                // Animated sliding pill for connecting / unknown size / extracting
                juce::Graphics::ScopedSaveState ss(g);
                juce::Path clip;
                clip.addRoundedRectangle(barArea, 5.0f);
                g.reduceClipRegion(clip);

                const float segW = std::max(38.0f, barArea.getWidth() * 0.34f);
                const float t = 0.5f + 0.5f * std::sin(animPhase * 0.85f);
                const float segX = barArea.getX() - segW * 0.25f + t * (barArea.getWidth() - segW * 0.5f);
                auto seg = juce::Rectangle<float>(segX, barArea.getY(), segW, barArea.getHeight());
                juce::ColourGradient grad(OpenWavLookAndFeel::accentBlue.withAlpha(0.15f), seg.getTopLeft(),
                                          OpenWavLookAndFeel::accentCyan, seg.getCentre(), false);
                g.setGradientFill(grad);
                g.fillRoundedRectangle(seg, 4.0f);
            }
            else
            {
                const float pct = juce::jlimit(0.0f, 1.0f, static_cast<float>(snapshot.progress));
                if (pct > 0.005f)
                {
                    auto fill = barArea.withWidth(barArea.getWidth() * pct);
                    juce::ColourGradient grad(OpenWavLookAndFeel::accentCyan, fill.getTopLeft(),
                                              OpenWavLookAndFeel::accentBlue, fill.getBottomRight(), false);
                    g.setGradientFill(grad);
                    g.fillRoundedRectangle(fill, 5.0f);

                    // Subtle moving highlight sheen
                    const float sheenX = fill.getX() + std::fmod(animPhase * 28.0f, std::max(1.0f, fill.getWidth() + 30.0f)) - 15.0f;
                    g.setColour(juce::Colours::white.withAlpha(0.18f));
                    g.fillRect(sheenX, fill.getY(), 14.0f, fill.getHeight());
                }
            }

            g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.75f));
            g.drawRoundedRectangle(barArea, 5.0f, 1.0f);

            juce::String progText;
            if (snapshot.isExtracting)
            {
                progText = "Extracting & loading...";
            }
            else if (snapshot.totalBytes > 0)
            {
                int p = juce::roundToInt(snapshot.progress * 100.0);
                progText = juce::String(p) + "%  (" + formatBytes(snapshot.bytesDownloaded) + " / " + formatBytes(snapshot.totalBytes) + ")";
            }
            else if (snapshot.bytesDownloaded > 0)
            {
                progText = "Downloading " + formatBytes(snapshot.bytesDownloaded) + "...";
            }
            else
            {
                progText = "Connecting...";
            }

            g.setFont(OpenWavLookAndFeel::getBodyFont(10.8f, true));
            g.setColour(juce::Colours::black.withAlpha(0.65f));
            g.drawFittedText(progText, barArea.translated(1.0f, 1.0f).reduced(6.0f, 0.0f).toNearestInt(), juce::Justification::centred, 1);
            g.setColour(juce::Colours::white);
            g.drawFittedText(progText, barArea.reduced(6.0f, 0.0f).toNearestInt(), juce::Justification::centred, 1);
        }

        // Card border (strong cyan highlight when selected)
        g.setColour(selected ? OpenWavLookAndFeel::accentCyan
                             : (hovered ? OpenWavLookAndFeel::accentCyan.withAlpha(0.45f)
                                        : OpenWavLookAndFeel::borderColour));
        g.drawRoundedRectangle(bounds, radius, selected ? 1.6f : 1.0f);
    }

    void resized() override
    {
        auto bounds = getLocalBounds().reduced(1);

        // Preview button pinned bottom-right of cover image
        previewBtn.setBounds(bounds.getRight() - 66, bounds.getY() + 82, 58, 25);

        // Footer action button (single Load to Rack primary button)
        auto footer = bounds.withTrimmedTop(bounds.getHeight() - 42).reduced(11, 5);
        if (snapshot.isDownloading)
        {
            cancelBtn.setBounds(footer.removeFromRight(26).reduced(0, 1));
        }
        else if (!snapshot.isExtracting)
        {
            primaryBtn.setBounds(footer);
        }
    }

private:
    void timerCallback() override
    {
        animPhase += 0.14f;
        if (animPhase > juce::MathConstants<float>::twoPi * 100.0f)
            animPhase = 0.0f;
        repaint();
    }

    CommunityLibrariesComponent& owner;
    juce::String slug;
    CommunityLibraryItem snapshot;
    bool selected { false };
    bool hovered { false };
    float animPhase { 0.0f };

    juce::TextButton primaryBtn { "Download & Rack" };
    juce::TextButton rackBtn { "Sampler" };
    juce::TextButton cancelBtn { "X" };
    juce::TextButton previewBtn { "Play" };
};

// =============================================================================
//  CardGridContainer
// =============================================================================
class CommunityLibrariesComponent::CardGridContainer : public juce::Component
{
public:
    explicit CardGridContainer(CommunityLibrariesComponent& ownerComp)
        : owner(ownerComp)
    {
    }

    void setCards(const std::vector<juce::String>& slugs)
    {
        cards.clear();
        removeAllChildren();

        for (const auto& s : slugs)
        {
            auto card = std::make_unique<LibraryCardComponent>(owner, s);
            if (const auto* item = owner.findItemBySlug(s))
                card->syncFromItem(*item, s == owner.selectedSlug);
            addAndMakeVisible(card.get());
            cards.push_back(std::move(card));
        }

        layoutForWidth(getWidth());
    }

    void refreshCard(const juce::String& slug)
    {
        for (auto& c : cards)
        {
            if (c->getSlug() == slug)
            {
                if (const auto* item = owner.findItemBySlug(slug))
                    c->syncFromItem(*item, slug == owner.selectedSlug);
                break;
            }
        }
    }

    void refreshSelection()
    {
        for (auto& c : cards)
        {
            if (const auto* item = owner.findItemBySlug(c->getSlug()))
                c->syncFromItem(*item, c->getSlug() == owner.selectedSlug);
        }
    }

    void setCompactListMode(bool compact) { isCompactList = compact; }

    void layoutForWidth(int availableWidth)
    {
        const int pad = 14;
        const int gap = 10;
        const int w = std::max(280, availableWidth);
        const int usableW = std::max(220, w - pad * 2);

        const int cols = isCompactList ? 1 : std::min(4, std::max(1, (usableW + gap) / (260 + gap)));
        const int cardH = isCompactList ? 156 : 282;
        const int cardW = (usableW - gap * (cols - 1)) / cols;

        for (size_t i = 0; i < cards.size(); ++i)
        {
            int col = static_cast<int>(i) % cols;
            int row = static_cast<int>(i) / cols;
            int x = pad + col * (cardW + gap);
            int y = pad + row * (cardH + gap);
            cards[i]->setBounds(x, y, cardW, cardH);
        }

        int numRows = cards.empty() ? 0 : (static_cast<int>(cards.size()) + cols - 1) / cols;
        int totalH = std::max(240, pad * 2 + numRows * cardH + std::max(0, numRows - 1) * gap);
        setSize(w, totalH);
    }

private:
    CommunityLibrariesComponent& owner;
    std::vector<std::unique_ptr<LibraryCardComponent>> cards;
    bool isCompactList { false };
};

// =============================================================================
//  DetailInspectorPanel
// =============================================================================
class CommunityLibrariesComponent::DetailInspectorPanel : public juce::Component
{
public:
    explicit DetailInspectorPanel(CommunityLibrariesComponent& ownerComp)
        : owner(ownerComp)
    {
        descEditor.setMultiLine(true, true);
        descEditor.setReadOnly(true);
        descEditor.setScrollbarsShown(true);
        descEditor.setCaretVisible(false);
        descEditor.setPopupMenuEnabled(true);
        descEditor.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        descEditor.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        descEditor.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
        descEditor.setColour(juce::TextEditor::textColourId, OpenWavLookAndFeel::textSecondary);
        descEditor.setFont(OpenWavLookAndFeel::getBodyFont(12.0f, false));
        addAndMakeVisible(descEditor);

        loadPrimaryBtn.onClick = [this] {
            if (hasItem) owner.downloadOrLoadLibrary(currentItem.slug, true, false);
        };
        addAndMakeVisible(loadPrimaryBtn);

        addRackBtn.setButtonText("Replace Current Sampler");
        addRackBtn.setTooltip("Load into the currently active Sampler slot instead of adding a new Rack slot");
        addRackBtn.onClick = [this] {
            if (hasItem) owner.downloadOrLoadLibrary(currentItem.slug, false, false);
        };
        addAndMakeVisible(addRackBtn);

        previewBtn.setButtonText("Preview Audio");
        previewBtn.onClick = [this] {
            if (hasItem) owner.togglePreview(currentItem.slug);
        };
        addChildComponent(previewBtn);

        scanToLibBtn.setButtonText("Add to Local Library");
        scanToLibBtn.setTooltip("Add extracted samples folder to OWMB's local sample browser");
        scanToLibBtn.onClick = [this] {
            if (hasItem) owner.addInstalledLibraryToLocalScanner(currentItem.slug);
        };
        addChildComponent(scanToLibBtn);

        revealBtn.setButtonText("Open Folder");
        revealBtn.onClick = [this] {
            if (hasItem && currentItem.localDir.isDirectory())
                currentItem.localDir.revealToUser();
        };
        addChildComponent(revealBtn);

        redownloadBtn.setButtonText("Re-download");
        redownloadBtn.setTooltip("Re-download fresh copy from owmbaudio.com");
        redownloadBtn.onClick = [this] {
            if (hasItem) owner.downloadOrLoadLibrary(currentItem.slug, false, true);
        };
        addChildComponent(redownloadBtn);

        openPageBtn.setButtonText("View on owmbaudio.com");
        openPageBtn.onClick = [this] {
            if (hasItem && currentItem.pageUrl.isNotEmpty())
                juce::URL(currentItem.pageUrl).launchInDefaultBrowser();
        };
        addAndMakeVisible(openPageBtn);

        authorBtn.setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
        authorBtn.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
        authorBtn.onClick = [this] {
            if (hasItem && currentItem.authorProfileUrl.isNotEmpty())
                juce::URL(currentItem.authorProfileUrl).launchInDefaultBrowser();
        };
        addAndMakeVisible(authorBtn);
    }

    void setItem(const CommunityLibraryItem* item)
    {
        tagButtons.clear();

        if (item == nullptr)
        {
            hasItem = false;
            descEditor.setVisible(false);
            loadPrimaryBtn.setVisible(false);
            addRackBtn.setVisible(false);
            previewBtn.setVisible(false);
            scanToLibBtn.setVisible(false);
            revealBtn.setVisible(false);
            redownloadBtn.setVisible(false);
            openPageBtn.setVisible(false);
            authorBtn.setVisible(false);
            repaint();
            return;
        }

        hasItem = true;
        currentItem = *item;

        descEditor.setVisible(true);
        descEditor.setText(currentItem.description.isNotEmpty()
                               ? currentItem.description
                               : "No description provided by the creator.",
                           false);

        authorBtn.setVisible(true);
        const juce::String handle = currentItem.authorDisplayName.isNotEmpty()
                                        ? currentItem.authorDisplayName
                                        : currentItem.authorUsername;
        authorBtn.setButtonText("by @" + handle);

        const bool busy = currentItem.isDownloading || currentItem.isExtracting;
        loadPrimaryBtn.setVisible(true);
        loadPrimaryBtn.setEnabled(!busy);
        if (currentItem.isDownloading)
            loadPrimaryBtn.setButtonText("Downloading " + juce::String(juce::roundToInt(currentItem.progress * 100.0)) + "%...");
        else if (currentItem.isExtracting)
            loadPrimaryBtn.setButtonText("Extracting...");
        else if (currentItem.isInstalled)
            loadPrimaryBtn.setButtonText("Load to Rack");
        else
            loadPrimaryBtn.setButtonText("Download & Load to Rack");

        loadPrimaryBtn.setColour(juce::TextButton::buttonColourId,
                                 (currentItem.isInstalled ? OpenWavLookAndFeel::accentCyan : OpenWavLookAndFeel::accentBlue).withAlpha(0.32f));
        loadPrimaryBtn.setColour(juce::TextButton::textColourOffId,
                                 currentItem.isInstalled ? OpenWavLookAndFeel::accentCyan.brighter(0.25f) : OpenWavLookAndFeel::textPrimary);

        addRackBtn.setVisible(true);
        addRackBtn.setEnabled(!busy);
        addRackBtn.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::bgDark.withAlpha(0.65f));
        addRackBtn.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::textSecondary);

        const bool hasPreview = currentItem.previewUrl.isNotEmpty();
        previewBtn.setVisible(hasPreview);
        if (hasPreview)
        {
            previewBtn.setButtonText(currentItem.isPreviewLoading ? "Loading Preview..."
                                                                  : (currentItem.isPreviewPlaying ? "Stop Preview" : "Preview Audio"));
            previewBtn.setToggleState(currentItem.isPreviewPlaying, juce::dontSendNotification);
        }

        scanToLibBtn.setVisible(currentItem.isInstalled);
        revealBtn.setVisible(currentItem.isInstalled);
        redownloadBtn.setVisible(currentItem.isInstalled && !busy);
        openPageBtn.setVisible(currentItem.pageUrl.isNotEmpty());

        for (const auto& tag : currentItem.tags)
        {
            if (tag.trim().isEmpty())
                continue;
            auto btn = std::make_unique<juce::TextButton>("#" + tag.trim());
            btn->setComponentID("tagButton");
            btn->setTooltip("Filter libraries by tag: " + tag);
            btn->onClick = [this, t = tag.trim()] { owner.filterByTag(t); };
            addAndMakeVisible(btn.get());
            tagButtons.push_back(std::move(btn));
        }

        resized();
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        auto bounds = getLocalBounds();
        g.fillAll(OpenWavLookAndFeel::bgHeader.withAlpha(0.55f));
        g.setColour(OpenWavLookAndFeel::borderColour);
        g.drawLine(0.5f, 0.0f, 0.5f, static_cast<float>(getHeight()), 1.0f);

        if (!hasItem)
        {
            OpenWavLookAndFeel::drawEmptyState(g, bounds.reduced(16),
                                               "Select a Library",
                                               "Click any owmbaudio.com card to inspect tags, license, formats, and load into the sampler.");
            return;
        }

        auto area = bounds.reduced(14, 14).toFloat();

        // Cover art preview
        auto coverRect = area.removeFromTop(148.0f);
        {
            juce::Graphics::ScopedSaveState ss(g);
            juce::Path p;
            p.addRoundedRectangle(coverRect, 8.0f);
            g.reduceClipRegion(p);

            const auto catAccent = accentForCategory(currentItem.category);
            if (currentItem.coverImage.isValid())
            {
                g.drawImage(currentItem.coverImage, coverRect,
                            juce::RectanglePlacement::fillDestination | juce::RectanglePlacement::centred);
            }
            else
            {
                juce::ColourGradient grad(catAccent.withAlpha(0.35f), coverRect.getTopLeft(),
                                          OpenWavLookAndFeel::bgDark, coverRect.getBottomRight(), false);
                g.setGradientFill(grad);
                g.fillRect(coverRect);
            }
        }
        g.setColour(OpenWavLookAndFeel::borderColour);
        g.drawRoundedRectangle(coverRect, 8.0f, 1.0f);

        area.removeFromTop(10.0f);

        // Title
        auto titleArea = area.removeFromTop(24.0f);
        g.setColour(OpenWavLookAndFeel::textPrimary);
        g.setFont(OpenWavLookAndFeel::getTitleFont(15.5f));
        g.drawFittedText(currentItem.title, titleArea.toNearestInt(), juce::Justification::centredLeft, 1);

        // Leave space for author button row (22px)
        area.removeFromTop(26.0f);

        // Metadata badges grid
        auto metaBox = area.removeFromTop(84.0f);
        g.setColour(OpenWavLookAndFeel::bgCard);
        g.fillRoundedRectangle(metaBox, 6.0f);
        g.setColour(OpenWavLookAndFeel::borderColour);
        g.drawRoundedRectangle(metaBox, 6.0f, 1.0f);

        auto mInner = metaBox.reduced(10.0f, 6.0f);
        auto drawRow = [&](const juce::String& label, const juce::String& value) {
            auto r = mInner.removeFromTop(18.0f);
            g.setColour(OpenWavLookAndFeel::textSecondary);
            g.setFont(OpenWavLookAndFeel::getCaptionFont(10.5f));
            g.drawText(label, r.toNearestInt(), juce::Justification::centredLeft, false);
            g.setColour(OpenWavLookAndFeel::textPrimary);
            g.setFont(OpenWavLookAndFeel::getBodyFont(11.0f, true));
            g.drawFittedText(value, r.toNearestInt(), juce::Justification::centredRight, 1);
        };

        juce::String sizeStr = currentItem.humanSize.isNotEmpty()
                                   ? currentItem.humanSize
                                   : (currentItem.fileSize > 0 ? formatBytes(currentItem.fileSize) : "External");
        if (currentItem.fileCount > 0)
            sizeStr = juce::String(currentItem.fileCount) + " files  (" + sizeStr + ")";

        const auto dotSep = juce::String::fromUTF8(" \xC2\xB7 ");
        juce::String activityStr = juce::String(currentItem.downloads) + " downloads";
        if (currentItem.likes > 0)
            activityStr += dotSep + juce::String(currentItem.likes) + " likes";
        if (currentItem.bpm > 0)
            activityStr += dotSep + juce::String(currentItem.bpm) + " BPM";
        if (currentItem.musicalKey.isNotEmpty())
            activityStr += dotSep + currentItem.musicalKey;

        drawRow("Category", currentItem.category.isNotEmpty() ? currentItem.category : "General");
        drawRow("Contents", sizeStr);
        drawRow("License", currentItem.license.isNotEmpty() ? currentItem.license : "Community");
        drawRow("Activity", activityStr);

        // Error banner if download failed
        if (currentItem.isFailed && currentItem.failReason.isNotEmpty())
        {
            area.removeFromTop(6.0f);
            auto errBox = area.removeFromTop(30.0f);
            g.setColour(OpenWavLookAndFeel::favoriteRed.withAlpha(0.16f));
            g.fillRoundedRectangle(errBox, 5.0f);
            g.setColour(OpenWavLookAndFeel::favoriteRed.withAlpha(0.75f));
            g.drawRoundedRectangle(errBox, 5.0f, 1.0f);
            g.setFont(OpenWavLookAndFeel::getCaptionFont(10.2f));
            g.drawFittedText(currentItem.failReason, errBox.reduced(6.0f, 2.0f).toNearestInt(),
                             juce::Justification::centredLeft, 2);
        }
    }

    void resized() override
    {
        if (!hasItem)
            return;

        auto area = getLocalBounds().reduced(14, 14);
        area.removeFromTop(148 + 10 + 24); // cover + gap + title

        // Author button
        authorBtn.setBounds(area.removeFromTop(22).withWidth(std::min(area.getWidth(), 180)));
        area.removeFromTop(4);

        // Metadata box
        area.removeFromTop(84);
        if (currentItem.isFailed && currentItem.failReason.isNotEmpty())
            area.removeFromTop(36);
        area.removeFromTop(8);

        // Compute exact height required for visible bottom action buttons so none clip
        int bottomH = 36 + 6 + 26; // loadPrimaryBtn (Rack) + gap + secondary Sampler btn
        if (previewBtn.isVisible())
            bottomH += 6 + 28;
        if (currentItem.isInstalled)
            bottomH += 6 + 26 + 6 + 26; // scanToLibBtn + reveal/redownload row
        if (openPageBtn.isVisible())
            bottomH += 6 + 26;

        // Bottom action stack (pin from bottom up)
        auto bottom = area.removeFromBottom(bottomH);
        if (openPageBtn.isVisible())
        {
            openPageBtn.setBounds(bottom.removeFromBottom(26));
            bottom.removeFromBottom(6);
        }

        if (currentItem.isInstalled)
        {
            auto utilRow = bottom.removeFromBottom(26);
            int halfW = (utilRow.getWidth() - 6) / 2;
            revealBtn.setBounds(utilRow.removeFromLeft(halfW));
            utilRow.removeFromLeft(6);
            redownloadBtn.setBounds(utilRow);
            bottom.removeFromBottom(6);

            scanToLibBtn.setBounds(bottom.removeFromBottom(26));
            bottom.removeFromBottom(6);
        }

        if (previewBtn.isVisible())
        {
            previewBtn.setBounds(bottom.removeFromBottom(28));
            bottom.removeFromBottom(6);
        }

        addRackBtn.setBounds(bottom.removeFromBottom(26));
        bottom.removeFromBottom(6);
        loadPrimaryBtn.setBounds(bottom.removeFromBottom(36));

        // Tag pills above bottom actions
        if (!tagButtons.empty())
        {
            const int tagAreaH = 54;
            auto tagArea = area.removeFromBottom(tagAreaH);
            area.removeFromBottom(6);

            int x = tagArea.getX();
            int y = tagArea.getY();
            auto font = OpenWavLookAndFeel::getBodyFont(11.0f, true);
            for (auto& tb : tagButtons)
            {
                int w = std::min(tagArea.getWidth(), static_cast<int>(font.getStringWidthFloat(tb->getButtonText())) + 18);
                if (x + w > tagArea.getRight() && x > tagArea.getX())
                {
                    x = tagArea.getX();
                    y += 24;
                }
                if (y + 22 <= tagArea.getBottom())
                {
                    tb->setVisible(true);
                    tb->setBounds(x, y, w, 21);
                    x += w + 5;
                }
                else
                {
                    tb->setVisible(false);
                }
            }
        }

        // Remaining middle space for scrollable description
        descEditor.setBounds(area);
    }

private:
    CommunityLibrariesComponent& owner;
    bool hasItem { false };
    CommunityLibraryItem currentItem;

    juce::TextButton authorBtn;
    juce::TextEditor descEditor;
    std::vector<std::unique_ptr<juce::TextButton>> tagButtons;

    juce::TextButton loadPrimaryBtn { "Download & Load to Rack" };
    juce::TextButton addRackBtn { "Replace Current Sampler" };
    juce::TextButton previewBtn { "Preview Audio" };
    juce::TextButton scanToLibBtn { "Add to Local Library" };
    juce::TextButton revealBtn { "Open Folder" };
    juce::TextButton redownloadBtn { "Re-download" };
    juce::TextButton openPageBtn { "View on owmbaudio.com" };
};

// =============================================================================
//  CommunityLibrariesComponent Implementation
// =============================================================================
CommunityLibrariesComponent::CommunityLibrariesComponent(TagDatabaseManager& db,
                                                         LibraryScanner& scanner,
                                                         AudioEngine& audio)
    : dbManager(db), libraryScanner(scanner), audioEngine(audio)
{
    audioEngine.addListener(this);

    // Header Title & Site Link
    titleLabel.setText("OWMB COMMUNITY", juce::dontSendNotification);
    titleLabel.setFont(OpenWavLookAndFeel::getTitleFont(15.0f));
    titleLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textPrimary);
    addAndMakeVisible(titleLabel);

    siteLinkButton.setTooltip("Open owmbaudio.com/libraries in your web browser");
    siteLinkButton.setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    siteLinkButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    siteLinkButton.onClick = [] { juce::URL(kCommunitySiteUrl).launchInDefaultBrowser(); };
    addAndMakeVisible(siteLinkButton);

    statusPillLabel.setText("Ready", juce::dontSendNotification);
    statusPillLabel.setFont(OpenWavLookAndFeel::getCaptionFont(11.0f));
    statusPillLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    statusPillLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(statusPillLabel);

    refreshButton.setTooltip("Refresh community library catalog from owmbaudio.com");
    refreshButton.onClick = [this] { fetchCatalog(true); };
    addAndMakeVisible(refreshButton);

    openFolderButton.setTooltip("Open local downloaded community libraries folder");
    openFolderButton.onClick = [] {
        auto dir = getCommunityLibrariesRootDir();
        dir.createDirectory();
        dir.revealToUser();
    };
    addAndMakeVisible(openFolderButton);

    submitPackButton.setTooltip("Submit your own sample pack or instrument map on owmbaudio.com");
    submitPackButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.16f));
    submitPackButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    submitPackButton.onClick = [] { juce::URL(kCommunityUploadUrl).launchInDefaultBrowser(); };
    addAndMakeVisible(submitPackButton);

    // Filter Row
    searchEditor.setJustification(juce::Justification::centredLeft);
    searchEditor.setIndents(8, 0);
    searchEditor.setTextToShowWhenEmpty("Search owmbaudio.com libraries, tags, creators...",
                                        OpenWavLookAndFeel::textSecondary.withAlpha(0.65f));
    searchEditor.addListener(this);
    addAndMakeVisible(searchEditor);

    clearSearchButton.setComponentID("iconOnlyBtn");
    clearSearchButton.setTooltip("Clear search");
    clearSearchButton.onClick = [this] {
        searchEditor.clear();
        clearSearchButton.setVisible(false);
        applyFiltersAndSort();
    };
    addChildComponent(clearSearchButton);

    categoryFilterBox.addItem("All Categories", 1);
    categoryFilterBox.setSelectedId(1, juce::dontSendNotification);
    categoryFilterBox.setTooltip("Filter community libraries by category");
    categoryFilterBox.onChange = [this] { applyFiltersAndSort(); };
    addAndMakeVisible(categoryFilterBox);

    formatFilterBox.addItem("All Formats", 1);
    formatFilterBox.setSelectedId(1, juce::dontSendNotification);
    formatFilterBox.setTooltip("Filter community libraries by format");
    formatFilterBox.onChange = [this] { applyFiltersAndSort(); };
    addAndMakeVisible(formatFilterBox);

    sortBox.addItem("Newest First", 1);
    sortBox.addItem("Most Downloaded", 2);
    sortBox.addItem("Most Liked", 3);
    sortBox.addItem("Title (A-Z)", 4);
    sortBox.addItem("Smallest First", 5);
    sortBox.addItem("Largest First", 6);
    sortBox.setSelectedId(1, juce::dontSendNotification);
    sortBox.setTooltip("Sort community libraries");
    sortBox.onChange = [this] { applyFiltersAndSort(); };
    addAndMakeVisible(sortBox);

    installedOnlyToggle.setTooltip("Show only libraries already downloaded locally");
    installedOnlyToggle.onClick = [this] { applyFiltersAndSort(); };
    addAndMakeVisible(installedOnlyToggle);

    viewModeButton.setComponentID("textOnlyMenuBtn");
    viewModeButton.setTooltip("Switch between Grid and Compact List layout");
    viewModeButton.onClick = [this] {
        compactListMode = !compactListMode;
        viewModeButton.setButtonText(compactListMode ? "Grid View" : "List View");
        if (cardsContainer != nullptr)
        {
            cardsContainer->setCompactListMode(compactListMode);
            cardsContainer->layoutForWidth(std::max(260, cardsViewport.getMaximumVisibleWidth()));
        }
        repaint();
    };
    addAndMakeVisible(viewModeButton);

    clearFiltersButton.setComponentID("textOnlyMenuBtn");
    clearFiltersButton.setTooltip("Reset search, category, format, and Installed filter");
    clearFiltersButton.onClick = [this] { clearAllFilters(); };
    addChildComponent(clearFiltersButton);

    moreMenuButton.setComponentID("textOnlyMenuBtn");
    moreMenuButton.setTooltip("More community library actions");
    moreMenuButton.onClick = [this] { showMoreMenu(); };
    addAndMakeVisible(moreMenuButton);

    // Viewport & Card Grid
    cardsContainer = std::make_unique<CardGridContainer>(*this);
    cardsViewport.setViewedComponent(cardsContainer.get(), false);
    cardsViewport.setScrollBarsShown(true, false);
    addAndMakeVisible(cardsViewport);

    // Right Inspector Panel
    inspectorPanel = std::make_unique<DetailInspectorPanel>(*this);
    addAndMakeVisible(inspectorPanel.get());

    // Offline / Error Retry CTA
    retryButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.20f));
    retryButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    retryButton.onClick = [this] { fetchCatalog(true); };
    addChildComponent(retryButton);
}

CommunityLibrariesComponent::~CommunityLibrariesComponent()
{
    aliveToken->store(false);
    {
        const juce::ScopedLock sl(cancelMapLock);
        for (auto& kv : downloadCancelFlags)
        {
            if (kv.second != nullptr)
                kv.second->store(true);
        }
    }

    audioEngine.removeListener(this);
    searchEditor.removeListener(this);

    downloadPool.removeAllJobs(true, 2000);
    metaPool.removeAllJobs(true, 2000);
}

juce::File CommunityLibrariesComponent::getCommunityLibrariesRootDir()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("OpenWav")
        .getChildFile("CommunityLibraries");
}

juce::File CommunityLibrariesComponent::getCommunityCacheDir()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("OpenWav")
        .getChildFile("CommunityCache");
}

void CommunityLibrariesComponent::lookAndFeelChanged()
{
    titleLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textPrimary);
    statusPillLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    siteLinkButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    submitPackButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.16f));
    submitPackButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    if (cardsContainer != nullptr)
        cardsContainer->refreshSelection();
    refreshInspector();
    repaint();
}

void CommunityLibrariesComponent::visibilityChanged()
{
    if (isVisible())
    {
        updateInstalledStatuses();
        if (!hasFetchedOnce)
            fetchCatalog(false);
    }
}

void CommunityLibrariesComponent::playbackStateChanged(bool isPlaying)
{
    if (!isPlaying && activePreviewSlug.isNotEmpty())
    {
        auto prevSlug = activePreviewSlug;
        activePreviewSlug.clear();
        if (auto* item = findItemBySlug(prevSlug))
            item->isPreviewPlaying = false;
        refreshCardForSlug(prevSlug);
        refreshInspector();
    }
}

void CommunityLibrariesComponent::paint(juce::Graphics& g)
{
    g.fillAll(OpenWavLookAndFeel::bgDark);

    // Top bar backdrop
    auto headerArea = getLocalBounds().removeFromTop(86);
    g.setColour(OpenWavLookAndFeel::bgHeader.withAlpha(0.85f));
    g.fillRect(headerArea);
    g.setColour(OpenWavLookAndFeel::borderColour);
    g.drawRect(headerArea.removeFromBottom(1));

    // Empty / Loading / Error states inside grid viewport region
    auto gridArea = cardsViewport.getBounds();
    if (isFetchingCatalog.load() && allLibraries.empty())
    {
        OpenWavLookAndFeel::drawEmptyState(g, gridArea,
                                           "Connecting to owmbaudio.com...",
                                           "Fetching community submitted sample libraries & instrument maps.");
    }
    else if (catalogLoadFailed && allLibraries.empty())
    {
        OpenWavLookAndFeel::drawEmptyState(g, gridArea.withTrimmedBottom(44),
                                           "Unable to reach owmbaudio.com",
                                           catalogErrorText.isNotEmpty()
                                               ? catalogErrorText
                                               : "Check your internet connection and try refreshing.");
    }
    else if (!isFetchingCatalog.load() && displayedSlugs.empty() && !allLibraries.empty())
    {
        OpenWavLookAndFeel::drawEmptyState(g, gridArea,
                                           "No matching libraries",
                                           "Try clearing your search filter, category, format, or Installed toggle.");
    }
}

void CommunityLibrariesComponent::resized()
{
    auto area = getLocalBounds();
    auto topBar = area.removeFromTop(90).reduced(16, 10);

    // Row 1: Title, owmbaudio.com link, status, right actions
    auto row1 = topBar.removeFromTop(30);
    moreMenuButton.setBounds(row1.removeFromRight(62).reduced(0, 1));
    row1.removeFromRight(6);
    submitPackButton.setBounds(row1.removeFromRight(102).reduced(0, 1));
    row1.removeFromRight(6);
    openFolderButton.setBounds(row1.removeFromRight(72).reduced(0, 1));
    row1.removeFromRight(6);
    refreshButton.setBounds(row1.removeFromRight(76).reduced(0, 1));
    row1.removeFromRight(10);

    titleLabel.setBounds(row1.removeFromLeft(152));
    siteLinkButton.setBounds(row1.removeFromLeft(116).reduced(0, 2));
    row1.removeFromLeft(8);
    statusPillLabel.setBounds(row1);

    topBar.removeFromTop(8);

    // Row 2: Search + Filters + View Mode + Sort
    auto row2 = topBar.removeFromTop(30);
    viewModeButton.setBounds(row2.removeFromRight(76));
    row2.removeFromRight(6);
    sortBox.setBounds(row2.removeFromRight(132));
    row2.removeFromRight(8);

    installedOnlyToggle.setBounds(row2.removeFromRight(82));
    row2.removeFromRight(6);

    const bool hasActiveFilter = searchEditor.getText().trim().isNotEmpty()
                              || categoryFilterBox.getSelectedId() > 1
                              || formatFilterBox.getSelectedId() > 1
                              || installedOnlyToggle.getToggleState();
    clearFiltersButton.setVisible(hasActiveFilter);
    if (hasActiveFilter && row2.getWidth() > 440)
    {
        clearFiltersButton.setBounds(row2.removeFromRight(90));
        row2.removeFromRight(6);
    }

    if (row2.getWidth() > 360)
    {
        formatFilterBox.setVisible(true);
        formatFilterBox.setBounds(row2.removeFromRight(114));
        row2.removeFromRight(8);
    }
    else
    {
        formatFilterBox.setVisible(false);
    }

    if (row2.getWidth() > 260)
    {
        categoryFilterBox.setVisible(true);
        categoryFilterBox.setBounds(row2.removeFromRight(156));
        row2.removeFromRight(8);
    }
    else
    {
        categoryFilterBox.setVisible(false);
    }

    searchEditor.setBounds(row2);
    clearSearchButton.setBounds(searchEditor.getRight() - 25, searchEditor.getY() + 3, 22, 24);
    clearSearchButton.toFront(false);

    // Full-width responsive card grid (right inspector preview removed)
    if (inspectorPanel != nullptr)
        inspectorPanel->setVisible(false);

    cardsViewport.setBounds(area);
    if (cardsContainer != nullptr)
    {
        int contentW = std::max(260, cardsViewport.getMaximumVisibleWidth());
        cardsContainer->layoutForWidth(contentW);
    }

    // Center retry button under offline error state
    const bool showRetry = (catalogLoadFailed && allLibraries.empty() && !isFetchingCatalog.load());
    retryButton.setVisible(showRetry);
    if (showRetry)
    {
        retryButton.setBounds(cardsViewport.getBounds().withSizeKeepingCentre(156, 32).translated(0, 44));
        retryButton.toFront(false);
    }
}

void CommunityLibrariesComponent::textEditorTextChanged(juce::TextEditor& editor)
{
    if (&editor == &searchEditor)
    {
        clearSearchButton.setVisible(!searchEditor.isEmpty());
        applyFiltersAndSort();
    }
}

void CommunityLibrariesComponent::fetchCatalog(bool forceRefresh)
{
    if (isFetchingCatalog.load())
        return;

    if (hasFetchedOnce && !forceRefresh && !allLibraries.empty())
        return;

    hasFetchedOnce = true;
    isFetchingCatalog.store(true);
    catalogLoadFailed = false;
    catalogErrorText.clear();
    refreshButton.setEnabled(false);
    statusPillLabel.setText("Syncing with owmbaudio.com...", juce::dontSendNotification);
    retryButton.setVisible(false);
    repaint();

    juce::Component::SafePointer<CommunityLibrariesComponent> safeThis(this);
    auto token = aliveToken;

    metaPool.addJob([safeThis, token]() {
        if (!token->load())
            return;

        juce::String responseBody;
        juce::String errMsg;

        juce::URL apiUrl(kCommunityApiUrl);
        if (auto stream = apiUrl.createInputStream(makeCommunityHttpOptions(15000, true)))
        {
            responseBody = stream->readEntireStreamAsString();
        }
        else
        {
            errMsg = "Could not connect to https://www.owmbaudio.com/api/libraries";
        }

        if (!token->load())
            return;

        auto cacheFile = getCommunityCacheDir().getChildFile("catalog.json");

        if (responseBody.isNotEmpty() && responseBody.trimStart().startsWithChar('{'))
        {
            getCommunityCacheDir().createDirectory();
            cacheFile.replaceWithText(responseBody);

            juce::MessageManager::callAsync([safeThis, responseBody]() {
                if (safeThis == nullptr) return;
                std::vector<CommunityLibraryItem> parsed;
                if (safeThis->parseCatalogJson(responseBody, parsed))
                {
                    safeThis->applyFetchedCatalog(std::move(parsed), false);
                }
                else
                {
                    safeThis->applyFetchedCatalog({}, false, "Unexpected JSON format from owmbaudio.com.");
                }
            });
            return;
        }

        // Fallback to cached catalog if offline so users can still load downloaded packs
        if (cacheFile.existsAsFile())
        {
            const auto cachedText = cacheFile.loadFileAsString();
            juce::MessageManager::callAsync([safeThis, cachedText, errMsg]() {
                if (safeThis == nullptr) return;
                std::vector<CommunityLibraryItem> parsed;
                if (safeThis->parseCatalogJson(cachedText, parsed) && !parsed.empty())
                {
                    safeThis->applyFetchedCatalog(std::move(parsed), true, errMsg);
                }
                else
                {
                    safeThis->applyFetchedCatalog({}, false, errMsg);
                }
            });
            return;
        }

        juce::MessageManager::callAsync([safeThis, errMsg]() {
            if (safeThis == nullptr) return;
            safeThis->applyFetchedCatalog({}, false, errMsg);
        });
    });
}

bool CommunityLibrariesComponent::parseCatalogJson(const juce::String& jsonText,
                                                   std::vector<CommunityLibraryItem>& outItems) const
{
    auto parsed = juce::JSON::parse(jsonText);
    if (!parsed.isObject())
        return false;

    auto* root = parsed.getDynamicObject();
    if (root == nullptr)
        return false;

    auto libsVar = root->getProperty("libraries");
    if (!libsVar.isArray())
        return false;

    auto* arr = libsVar.getArray();
    if (arr == nullptr)
        return false;

    outItems.clear();
    outItems.reserve(static_cast<size_t>(arr->size()));

    for (const auto& entry : *arr)
    {
        auto* obj = entry.getDynamicObject();
        if (obj == nullptr)
            continue;

        CommunityLibraryItem item;
        item.id = static_cast<int>(obj->getProperty("id"));
        item.slug = obj->getProperty("slug").toString().trim();
        item.title = obj->getProperty("title").toString().trim();
        item.description = obj->getProperty("description").toString().trim();
        item.category = obj->getProperty("category").toString().trim();
        item.license = obj->getProperty("license").toString().trim();
        if (!obj->getProperty("bpm").isVoid())
            item.bpm = static_cast<int>(obj->getProperty("bpm"));
        item.musicalKey = obj->getProperty("musical_key").toString().trim();
        item.fileCount = static_cast<int>(obj->getProperty("file_count"));
        item.fileSize = static_cast<int64_t>(static_cast<juce::int64>(obj->getProperty("file_size")));
        item.humanSize = obj->getProperty("human_size").toString().trim();
        item.downloads = static_cast<int>(obj->getProperty("downloads"));
        item.likes = static_cast<int>(obj->getProperty("likes"));
        item.createdAt = obj->getProperty("created_at").toString().trim();
        item.storageBackend = obj->getProperty("storage_backend").toString().trim();

        item.coverUrl = obj->getProperty("cover_url").toString().trim();
        item.previewUrl = obj->getProperty("preview_url").toString().trim();
        item.downloadUrl = obj->getProperty("download_url").toString().trim();
        item.externalDownloadUrl = obj->getProperty("external_download_url").toString().trim();
        item.pixeldrainDownloadUrl = obj->getProperty("pixeldrain_download_url").toString().trim();
        item.pageUrl = obj->getProperty("page_url").toString().trim();

        if (auto* formatsArr = obj->getProperty("formats").getArray())
        {
            for (const auto& f : *formatsArr)
            {
                const auto s = f.toString().trim();
                if (s.isNotEmpty())
                    item.formats.addIfNotAlreadyThere(s);
            }
        }

        if (auto* tagsArr = obj->getProperty("tags").getArray())
        {
            for (const auto& t : *tagsArr)
            {
                const auto s = t.toString().trim();
                if (s.isNotEmpty())
                    item.tags.addIfNotAlreadyThere(s);
            }
        }

        if (auto* authorObj = obj->getProperty("author").getDynamicObject())
        {
            item.authorUsername = authorObj->getProperty("username").toString().trim();
            item.authorDisplayName = authorObj->getProperty("display_name").toString().trim();
            item.authorProfileUrl = authorObj->getProperty("profile_url").toString().trim();
        }

        if (item.slug.isEmpty())
            item.slug = juce::File::createLegalFileName(item.title.toLowerCase()).replaceCharacter(' ', '-');

        if (item.title.isNotEmpty() && item.slug.isNotEmpty())
            outItems.push_back(std::move(item));
    }

    return true;
}

void CommunityLibrariesComponent::applyFetchedCatalog(std::vector<CommunityLibraryItem> fetched,
                                                      bool fromCache,
                                                      const juce::String& errorMsg)
{
    isFetchingCatalog.store(false);
    refreshButton.setEnabled(true);
    showingCachedCatalog = fromCache;

    if (fetched.empty() && errorMsg.isNotEmpty())
    {
        catalogLoadFailed = true;
        catalogErrorText = errorMsg;
        statusPillLabel.setText("Offline", juce::dontSendNotification);
        resized();
        repaint();
        return;
    }

    catalogLoadFailed = false;
    catalogErrorText.clear();

    // Preserve active download state and already-decoded cover images across refresh
    std::map<juce::String, CommunityLibraryItem> prevState;
    for (const auto& existing : allLibraries)
        prevState[existing.slug] = existing;

    for (auto& item : fetched)
    {
        auto it = prevState.find(item.slug);
        if (it != prevState.end())
        {
            item.isDownloading = it->second.isDownloading;
            item.isExtracting = it->second.isExtracting;
            item.progress = it->second.progress;
            item.bytesDownloaded = it->second.bytesDownloaded;
            item.totalBytes = it->second.totalBytes;
            item.isPreviewLoading = it->second.isPreviewLoading;
            item.isPreviewPlaying = it->second.isPreviewPlaying;
            if (it->second.coverImage.isValid())
            {
                item.coverImage = it->second.coverImage;
                item.coverRequested = true;
            }
        }
    }

    allLibraries = std::move(fetched);
    updateInstalledStatuses();
    rebuildFilterOptions();

    if (selectedSlug.isEmpty() && !allLibraries.empty())
        selectedSlug = allLibraries.front().slug;
    else if (findItemBySlug(selectedSlug) == nullptr && !allLibraries.empty())
        selectedSlug = allLibraries.front().slug;

    juce::String status = juce::String(allLibraries.size())
                        + (allLibraries.size() == 1 ? " community library" : " community libraries");
    if (fromCache)
        status += "  (cached offline)";
    statusPillLabel.setText(status, juce::dontSendNotification);

    applyFiltersAndSort();
    refreshInspector();
    resized();
    repaint();

    for (const auto& item : allLibraries)
        requestCoverImageIfNeeded(item.slug);
}

void CommunityLibrariesComponent::updateInstalledStatuses()
{
    const auto rootDir = getCommunityLibrariesRootDir();
    for (auto& item : allLibraries)
    {
        auto dir = rootDir.getChildFile(juce::File::createLegalFileName(item.slug));
        item.localDir = dir;
        item.isInstalled = directoryHasLoadableContent(dir);
    }
}

void CommunityLibrariesComponent::rebuildFilterOptions()
{
    const juce::String prevCat = categoryFilterBox.getSelectedId() > 1 ? categoryFilterBox.getText() : juce::String();
    const juce::String prevFmt = formatFilterBox.getSelectedId() > 1 ? formatFilterBox.getText() : juce::String();

    std::set<juce::String> cats;
    std::set<juce::String> fmts;
    for (const auto& item : allLibraries)
    {
        if (item.category.isNotEmpty())
            cats.insert(item.category);
        for (const auto& f : item.formats)
            fmts.insert(f.toUpperCase());
    }

    categoryFilterBox.clear(juce::dontSendNotification);
    categoryFilterBox.addItem("All Categories", 1);
    int idx = 2;
    int restoreCatId = 1;
    for (const auto& c : cats)
    {
        categoryFilterBox.addItem(c, idx);
        if (c == prevCat)
            restoreCatId = idx;
        ++idx;
    }
    categoryFilterBox.setSelectedId(restoreCatId, juce::dontSendNotification);

    formatFilterBox.clear(juce::dontSendNotification);
    formatFilterBox.addItem("All Formats", 1);
    idx = 2;
    int restoreFmtId = 1;
    for (const auto& f : fmts)
    {
        formatFilterBox.addItem(f, idx);
        if (f == prevFmt)
            restoreFmtId = idx;
        ++idx;
    }
    formatFilterBox.setSelectedId(restoreFmtId, juce::dontSendNotification);
}

void CommunityLibrariesComponent::applyFiltersAndSort()
{
    const juce::String query = searchEditor.getText().trim().toLowerCase();
    const juce::String catFilter = (categoryFilterBox.getSelectedId() > 1) ? categoryFilterBox.getText() : juce::String();
    const juce::String fmtFilter = (formatFilterBox.getSelectedId() > 1) ? formatFilterBox.getText() : juce::String();
    const bool onlyInstalled = installedOnlyToggle.getToggleState();

    std::vector<const CommunityLibraryItem*> filtered;
    filtered.reserve(allLibraries.size());

    for (const auto& item : allLibraries)
    {
        if (onlyInstalled && !item.isInstalled)
            continue;

        if (catFilter.isNotEmpty() && !item.category.equalsIgnoreCase(catFilter))
            continue;

        if (fmtFilter.isNotEmpty())
        {
            bool fmtMatch = false;
            for (const auto& f : item.formats)
            {
                if (f.equalsIgnoreCase(fmtFilter))
                {
                    fmtMatch = true;
                    break;
                }
            }
            if (!fmtMatch)
                continue;
        }

        if (query.isNotEmpty())
        {
            bool matched = item.title.toLowerCase().contains(query)
                        || item.description.toLowerCase().contains(query)
                        || item.category.toLowerCase().contains(query)
                        || item.authorUsername.toLowerCase().contains(query)
                        || item.authorDisplayName.toLowerCase().contains(query)
                        || item.license.toLowerCase().contains(query);

            if (!matched)
            {
                for (const auto& t : item.tags)
                {
                    if (t.toLowerCase().contains(query))
                    {
                        matched = true;
                        break;
                    }
                }
            }
            if (!matched)
            {
                for (const auto& f : item.formats)
                {
                    if (f.toLowerCase().contains(query))
                    {
                        matched = true;
                        break;
                    }
                }
            }
            if (!matched)
                continue;
        }

        filtered.push_back(&item);
    }

    const int sortId = sortBox.getSelectedId();
    std::sort(filtered.begin(), filtered.end(), [sortId](const CommunityLibraryItem* a, const CommunityLibraryItem* b) {
        if (sortId == 2) // Most Downloaded
        {
            if (a->downloads != b->downloads) return a->downloads > b->downloads;
        }
        else if (sortId == 3) // Most Liked
        {
            if (a->likes != b->likes) return a->likes > b->likes;
        }
        else if (sortId == 4) // Alphabetical
        {
            return a->title.compareIgnoreCase(b->title) < 0;
        }
        else if (sortId == 5) // Smallest First
        {
            const int64_t sa = a->fileSize > 0 ? a->fileSize : std::numeric_limits<int64_t>::max();
            const int64_t sb = b->fileSize > 0 ? b->fileSize : std::numeric_limits<int64_t>::max();
            if (sa != sb) return sa < sb;
        }
        else if (sortId == 6) // Largest First
        {
            if (a->fileSize != b->fileSize) return a->fileSize > b->fileSize;
        }
        else // Newest First (ISO date descending)
        {
            if (a->createdAt != b->createdAt) return a->createdAt > b->createdAt;
        }
        return a->title.compareIgnoreCase(b->title) < 0;
    });

    displayedSlugs.clear();
    displayedSlugs.reserve(filtered.size());
    for (const auto* item : filtered)
        displayedSlugs.push_back(item->slug);

    rebuildCards();
    updateStatusSummary();
    resized();
    repaint();
}

void CommunityLibrariesComponent::updateStatusSummary()
{
    if (isFetchingCatalog.load() && allLibraries.empty())
    {
        statusPillLabel.setText("Connecting...", juce::dontSendNotification);
        return;
    }

    int installedCount = 0;
    int64_t localBytes = 0;
    for (const auto& item : allLibraries)
    {
        if (item.isInstalled)
        {
            ++installedCount;
            localBytes += item.fileSize;
        }
    }

    juce::String summary;
    if (showingCachedCatalog)
        summary << "Offline cache | ";

    summary << juce::String(static_cast<int>(displayedSlugs.size()))
            << " / "
            << juce::String(static_cast<int>(allLibraries.size()))
            << " packs | "
            << juce::String(installedCount)
            << " installed";

    if (localBytes > 0)
        summary << " (" << formatBytes(localBytes) << ")";

    statusPillLabel.setText(summary, juce::dontSendNotification);
}

void CommunityLibrariesComponent::clearAllFilters()
{
    searchEditor.clear();
    clearSearchButton.setVisible(false);
    categoryFilterBox.setSelectedId(1, juce::dontSendNotification);
    formatFilterBox.setSelectedId(1, juce::dontSendNotification);
    installedOnlyToggle.setToggleState(false, juce::dontSendNotification);
    applyFiltersAndSort();
}

void CommunityLibrariesComponent::scanAllInstalledLibraries()
{
    int count = 0;
    for (const auto& item : allLibraries)
    {
        if (item.isInstalled && item.localDir.isDirectory())
        {
            dbManager.addScanFolder(item.localDir.getFullPathName());
            if (onLibraryFolderAdded)
                onLibraryFolderAdded(item.localDir);
            ++count;
        }
    }

    if (count > 0)
    {
        libraryScanner.startScan(dbManager.getScanFolders());
        ToastOverlay::show("Scanning " + juce::String(count) + " installed community " + (count == 1 ? "pack" : "packs"));
    }
    else
    {
        ToastOverlay::show("No installed community packs found yet", true);
    }
}

void CommunityLibrariesComponent::showMoreMenu()
{
    const bool hasFilter = searchEditor.getText().trim().isNotEmpty()
                        || categoryFilterBox.getSelectedId() > 1
                        || formatFilterBox.getSelectedId() > 1
                        || installedOnlyToggle.getToggleState();

    juce::PopupMenu menu;
    menu.addItem(1, "Refresh Catalog");
    menu.addItem(2, "Scan All Installed into Library");
    menu.addItem(3, "Clear Active Filters", hasFilter);
    menu.addSeparator();
    menu.addItem(4, "Open Community Folder");
    menu.addItem(5, "Submit Pack on owmbaudio.com...");

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&moreMenuButton),
        [this](int result)
        {
            switch (result)
            {
                case 1: fetchCatalog(true); break;
                case 2: scanAllInstalledLibraries(); break;
                case 3: clearAllFilters(); break;
                case 4:
                {
                    auto root = getCommunityLibrariesRootDir();
                    root.createDirectory();
                    root.revealToUser();
                    break;
                }
                case 5: juce::URL(kCommunityUploadUrl).launchInDefaultBrowser(); break;
                default: break;
            }
        });
}

void CommunityLibrariesComponent::rebuildCards()
{
    if (cardsContainer != nullptr)
    {
        cardsContainer->setCards(displayedSlugs);
        int contentW = std::max(260, cardsViewport.getMaximumVisibleWidth());
        cardsContainer->layoutForWidth(contentW);
    }
}

void CommunityLibrariesComponent::refreshCardForSlug(const juce::String& slug)
{
    if (cardsContainer != nullptr)
        cardsContainer->refreshCard(slug);
}

void CommunityLibrariesComponent::refreshInspector()
{
    if (inspectorPanel != nullptr)
        inspectorPanel->setItem(findItemBySlug(selectedSlug));
}

void CommunityLibrariesComponent::selectLibrary(const juce::String& slug)
{
    if (selectedSlug == slug)
        return;

    selectedSlug = slug;
    if (cardsContainer != nullptr)
        cardsContainer->refreshSelection();
    refreshInspector();
}

void CommunityLibrariesComponent::filterByTag(const juce::String& tag)
{
    searchEditor.setText(tag, false);
    clearSearchButton.setVisible(tag.isNotEmpty());
    applyFiltersAndSort();
}

CommunityLibraryItem* CommunityLibrariesComponent::findItemBySlug(const juce::String& slug)
{
    for (auto& item : allLibraries)
        if (item.slug == slug)
            return &item;
    return nullptr;
}

const CommunityLibraryItem* CommunityLibrariesComponent::findItemBySlug(const juce::String& slug) const
{
    for (const auto& item : allLibraries)
        if (item.slug == slug)
            return &item;
    return nullptr;
}

void CommunityLibrariesComponent::requestCoverImageIfNeeded(const juce::String& slug)
{
    auto* item = findItemBySlug(slug);
    if (item == nullptr || item->coverRequested || item->coverImage.isValid() || item->coverUrl.isEmpty())
        return;

    item->coverRequested = true;
    const juce::String urlStr = item->coverUrl;
    const juce::String safeSlug = juce::File::createLegalFileName(slug);

    juce::Component::SafePointer<CommunityLibrariesComponent> safeThis(this);
    auto token = aliveToken;

    metaPool.addJob([safeThis, token, slug, safeSlug, urlStr]() {
        if (!token->load())
            return;

        auto coversDir = getCommunityCacheDir().getChildFile("covers");
        coversDir.createDirectory();
        auto cachedCover = coversDir.getChildFile(safeSlug + ".img");

        juce::Image img;
        if (cachedCover.existsAsFile() && cachedCover.getSize() > 100)
        {
            img = juce::ImageFileFormat::loadFrom(cachedCover);
        }

        if (!img.isValid())
        {
            juce::URL url(urlStr);
            if (auto stream = url.createInputStream(makeCommunityHttpOptions(12000, false)))
            {
                juce::MemoryBlock mb;
                stream->readIntoMemoryBlock(mb);
                if (mb.getSize() > 64)
                {
                    img = juce::ImageFileFormat::loadFrom(mb.getData(), mb.getSize());
                    if (img.isValid())
                        cachedCover.replaceWithData(mb.getData(), mb.getSize());
                }
            }
        }

        if (!token->load() || !img.isValid())
            return;

        juce::MessageManager::callAsync([safeThis, slug, img]() {
            if (safeThis == nullptr) return;
            if (auto* target = safeThis->findItemBySlug(slug))
            {
                target->coverImage = img;
                safeThis->refreshCardForSlug(slug);
                if (safeThis->selectedSlug == slug)
                    safeThis->refreshInspector();
            }
        });
    });
}

void CommunityLibrariesComponent::togglePreview(const juce::String& slug)
{
    auto* item = findItemBySlug(slug);
    if (item == nullptr || item->previewUrl.isEmpty())
        return;

    // Stop if currently playing this library's preview
    if (item->isPreviewPlaying)
    {
        audioEngine.stop();
        item->isPreviewPlaying = false;
        activePreviewSlug.clear();
        refreshCardForSlug(slug);
        refreshInspector();
        return;
    }

    if (item->isPreviewLoading)
        return;

    // Clear previous active preview indicator
    if (activePreviewSlug.isNotEmpty() && activePreviewSlug != slug)
    {
        if (auto* prev = findItemBySlug(activePreviewSlug))
            prev->isPreviewPlaying = false;
        refreshCardForSlug(activePreviewSlug);
    }

    item->isPreviewLoading = true;
    refreshCardForSlug(slug);
    refreshInspector();

    const juce::String urlStr = item->previewUrl;
    const juce::String safeSlug = juce::File::createLegalFileName(slug);
    const juce::String title = item->title;

    juce::Component::SafePointer<CommunityLibrariesComponent> safeThis(this);
    auto token = aliveToken;

    metaPool.addJob([safeThis, token, slug, safeSlug, urlStr, title]() {
        if (!token->load())
            return;

        auto previewsDir = getCommunityCacheDir().getChildFile("previews");
        previewsDir.createDirectory();

        // Check existing cached preview with any supported extension
        juce::File cachedFile;
        for (const auto& ext : { ".wav", ".mp3", ".flac", ".ogg", ".aiff" })
        {
            auto candidate = previewsDir.getChildFile(safeSlug + ext);
            if (candidate.existsAsFile() && candidate.getSize() > 128)
            {
                cachedFile = candidate;
                break;
            }
        }

        if (!cachedFile.existsAsFile())
        {
            juce::URL url(urlStr);
            if (auto stream = url.createInputStream(makeCommunityHttpOptions(15000, false)))
            {
                juce::MemoryBlock mb;
                stream->readIntoMemoryBlock(mb);
                if (mb.getSize() > 128)
                {
                    const auto ext = detectAudioExtensionFromHeader(
                        static_cast<const unsigned char*>(mb.getData()), mb.getSize());
                    cachedFile = previewsDir.getChildFile(safeSlug + ext);
                    cachedFile.replaceWithData(mb.getData(), mb.getSize());
                }
            }
        }

        if (!token->load())
            return;

        juce::MessageManager::callAsync([safeThis, slug, cachedFile, title]() {
            if (safeThis == nullptr) return;
            auto* target = safeThis->findItemBySlug(slug);
            if (target == nullptr) return;

            target->isPreviewLoading = false;

            if (cachedFile.existsAsFile())
            {
                auto reader = AudioEngine::createAudioReaderForFile(cachedFile);
                if (reader != nullptr && reader->lengthInSamples > 0)
                {
                    safeThis->activePreviewSlug = slug;
                    safeThis->activePreviewFile = cachedFile;
                    target->isPreviewPlaying = true;
                    safeThis->audioEngine.auditionFile(cachedFile);
                    ToastOverlay::show("Previewing: " + title);
                }
                else
                {
                    cachedFile.deleteFile();
                    ToastOverlay::show("Could not decode preview audio for " + title, true);
                }
            }
            else
            {
                ToastOverlay::show("Failed to stream preview for " + title, true);
            }

            safeThis->refreshCardForSlug(slug);
            safeThis->refreshInspector();
        });
    });
}

void CommunityLibrariesComponent::cancelDownload(const juce::String& slug)
{
    const juce::ScopedLock sl(cancelMapLock);
    auto it = downloadCancelFlags.find(slug);
    if (it != downloadCancelFlags.end() && it->second != nullptr)
        it->second->store(true);
}

void CommunityLibrariesComponent::addInstalledLibraryToLocalScanner(const juce::String& slug)
{
    auto* item = findItemBySlug(slug);
    if (item == nullptr || !item->isInstalled || !item->localDir.isDirectory())
        return;

    dbManager.addScanFolder(item->localDir.getFullPathName());
    libraryScanner.startScan({ item->localDir.getFullPathName() });
    if (onLibraryFolderAdded)
        onLibraryFolderAdded(item->localDir);
    ToastOverlay::show("Added '" + item->title + "' to local sample library");
}

void CommunityLibrariesComponent::downloadOrLoadLibrary(const juce::String& slug,
                                                        bool createNewRackSlot,
                                                        bool forceRedownload)
{
    auto* item = findItemBySlug(slug);
    if (item == nullptr)
        return;

    if (item->isDownloading || item->isExtracting)
        return;

    const auto targetDir = getCommunityLibrariesRootDir().getChildFile(juce::File::createLegalFileName(item->slug));
    item->localDir = targetDir;
    item->isInstalled = directoryHasLoadableContent(targetDir);

    // Already downloaded locally -> load directly into the Sampler immediately!
    if (item->isInstalled && !forceRedownload)
    {
        repairMisnamedSoundFontFilesInDirectory(targetDir);
        if (onLoadIntoSamplerRequested)
            onLoadIntoSamplerRequested(targetDir, *item, createNewRackSlot);
        return;
    }

    // Build ordered candidate download URLs:
    // 1. owmbaudio.com/libraries/<slug>/download (tracks download count and redirects to actual asset)
    // 2. pixeldrain_download_url (direct fallback)
    // 3. external_download_url (direct fallback)
    juce::StringArray candidateUrls;
    if (item->downloadUrl.isNotEmpty())
        candidateUrls.add(normalizeDownloadUrl(item->downloadUrl));
    if (item->pixeldrainDownloadUrl.isNotEmpty())
        candidateUrls.addIfNotAlreadyThere(normalizeDownloadUrl(item->pixeldrainDownloadUrl));
    if (item->externalDownloadUrl.isNotEmpty())
        candidateUrls.addIfNotAlreadyThere(normalizeDownloadUrl(item->externalDownloadUrl));

    if (candidateUrls.isEmpty())
    {
        ToastOverlay::show("No download URL available for " + item->title, true);
        return;
    }

    item->isDownloading = true;
    item->isExtracting = false;
    item->isFailed = false;
    item->failReason.clear();
    item->progress = 0.0;
    item->bytesDownloaded = 0;
    item->totalBytes = item->fileSize;
    refreshCardForSlug(slug);
    refreshInspector();

    ToastOverlay::show("Downloading " + item->title + " from owmbaudio.com...");

    auto cancelFlag = std::make_shared<std::atomic<bool>>(false);
    {
        const juce::ScopedLock sl(cancelMapLock);
        downloadCancelFlags[slug] = cancelFlag;
    }

    const CommunityLibraryItem itemCopy = *item;
    juce::Component::SafePointer<CommunityLibrariesComponent> safeThis(this);
    auto token = aliveToken;

    downloadPool.addJob([safeThis, token, cancelFlag, itemCopy, candidateUrls, targetDir, createNewRackSlot]() {
        auto isCancelled = [&]() { return !token->load() || cancelFlag->load(); };

        auto downloadsTempDir = getCommunityCacheDir().getChildFile("downloads");
        downloadsTempDir.createDirectory();

        // Guess preferred extension from externalDownloadUrl if available
        juce::String guessedExt = ".download";
        if (itemCopy.externalDownloadUrl.isNotEmpty())
        {
            juce::String cleanUrl = itemCopy.externalDownloadUrl.upToFirstOccurrenceOf("?", false, false);
            juce::String lastSeg = cleanUrl.fromLastOccurrenceOf("/", false, false);
            if (lastSeg.containsChar('.'))
            {
                juce::String ext = "." + lastSeg.fromLastOccurrenceOf(".", false, false).toLowerCase();
                if (ext.length() <= 10)
                    guessedExt = ext;
            }
        }

        const juce::String safeSlug = juce::File::createLegalFileName(itemCopy.slug);
        juce::File tempFile = downloadsTempDir.getChildFile(safeSlug + "_" + juce::String(juce::Time::currentTimeMillis()) + guessedExt);

        bool downloadedOk = false;
        juce::String lastError = "Failed to download library archive.";

        for (const auto& urlStr : candidateUrls)
        {
            if (isCancelled())
                break;

            juce::URL url(urlStr);
            auto stream = url.createInputStream(makeCommunityHttpOptions(30000, false));
            if (stream == nullptr)
            {
                lastError = "Connection failed for " + urlStr;
                continue;
            }

            int64_t streamLen = stream->getTotalLength();
            if (streamLen <= 0)
            {
                if (auto* web = dynamic_cast<juce::WebInputStream*>(stream.get()))
                {
                    const auto headers = web->getResponseHeaders();
                    for (const auto& k : headers.getAllKeys())
                    {
                        if (k.equalsIgnoreCase("content-length"))
                        {
                            const int64_t parsed = headers[k].trim().getLargeIntValue();
                            if (parsed > 0)
                            {
                                streamLen = parsed;
                                break;
                            }
                        }
                    }
                }
            }
            const int64_t totalExpected = (streamLen > 0) ? streamLen : itemCopy.fileSize;

            // Push resolved totalBytes immediately so the progress bar shows exact size right away
            if (totalExpected > 0)
            {
                juce::MessageManager::callAsync([safeThis, slug = itemCopy.slug, totalExpected]() {
                    if (safeThis == nullptr) return;
                    if (auto* target = safeThis->findItemBySlug(slug))
                    {
                        target->totalBytes = totalExpected;
                        safeThis->refreshCardForSlug(slug);
                        if (safeThis->selectedSlug == slug)
                            safeThis->refreshInspector();
                    }
                });
            }

            tempFile.deleteFile();
            {
                juce::FileOutputStream out(tempFile);
                if (!out.openedOk())
                {
                    lastError = "Could not create local temporary file.";
                    break;
                }

                constexpr int kChunkSize = 32768;
                juce::HeapBlock<char> buffer(kChunkSize);
                int64_t bytesReadTotal = 0;
                uint32_t lastUiNotifyMs = 0;

                while (!stream->isExhausted())
                {
                    if (isCancelled())
                        break;

                    const int bytesRead = stream->read(buffer.getData(), kChunkSize);
                    if (bytesRead <= 0)
                        break;

                    if (!out.write(buffer.getData(), static_cast<size_t>(bytesRead)))
                    {
                        lastError = "Disk write error while downloading.";
                        bytesReadTotal = 0;
                        break;
                    }

                    bytesReadTotal += bytesRead;

                    const uint32_t nowMs = juce::Time::getMillisecondCounter();
                    if (lastUiNotifyMs == 0 || nowMs - lastUiNotifyMs >= 60)
                    {
                        lastUiNotifyMs = nowMs;
                        const double prog = (totalExpected > 0)
                                                ? juce::jlimit(0.0, 0.99, static_cast<double>(bytesReadTotal) / static_cast<double>(totalExpected))
                                                : 0.0;
                        juce::MessageManager::callAsync([safeThis, slug = itemCopy.slug, prog, bytesReadTotal, totalExpected]() {
                            if (safeThis == nullptr) return;
                            if (auto* target = safeThis->findItemBySlug(slug))
                            {
                                target->progress = prog;
                                target->bytesDownloaded = bytesReadTotal;
                                if (totalExpected > 0)
                                    target->totalBytes = totalExpected;
                                else if (target->totalBytes < bytesReadTotal)
                                    target->totalBytes = 0;
                                safeThis->refreshCardForSlug(slug);
                                if (safeThis->selectedSlug == slug)
                                    safeThis->refreshInspector();
                            }
                        });
                    }
                }

                out.flush();
                if (!isCancelled() && bytesReadTotal > 0)
                {
                    downloadedOk = true;
                    break;
                }
            }
        }

        if (isCancelled())
        {
            tempFile.deleteFile();
            juce::MessageManager::callAsync([safeThis, slug = itemCopy.slug]() {
                if (safeThis == nullptr) return;
                if (auto* target = safeThis->findItemBySlug(slug))
                {
                    target->isDownloading = false;
                    target->isExtracting = false;
                    target->progress = 0.0;
                    safeThis->refreshCardForSlug(slug);
                    if (safeThis->selectedSlug == slug)
                        safeThis->refreshInspector();
                }
            });
            return;
        }

        if (!downloadedOk || !tempFile.existsAsFile() || tempFile.getSize() <= 0)
        {
            tempFile.deleteFile();
            juce::MessageManager::callAsync([safeThis, slug = itemCopy.slug, title = itemCopy.title, lastError]() {
                if (safeThis == nullptr) return;
                if (auto* target = safeThis->findItemBySlug(slug))
                {
                    target->isDownloading = false;
                    target->isExtracting = false;
                    target->isFailed = true;
                    target->failReason = lastError;
                    safeThis->refreshCardForSlug(slug);
                    if (safeThis->selectedSlug == slug)
                        safeThis->refreshInspector();
                }
                ToastOverlay::show("Download failed for " + title + ": " + lastError, true);
            });
            return;
        }

        // Transition UI to Extracting state
        juce::MessageManager::callAsync([safeThis, slug = itemCopy.slug]() {
            if (safeThis == nullptr) return;
            if (auto* target = safeThis->findItemBySlug(slug))
            {
                target->isDownloading = false;
                target->isExtracting = true;
                target->progress = 1.0;
                safeThis->refreshCardForSlug(slug);
                if (safeThis->selectedSlug == slug)
                    safeThis->refreshInspector();
            }
        });

        // Verify downloaded payload is not an HTML error page
        unsigned char magic[16] = {};
        int magicRead = 0;
        {
            juce::FileInputStream fin(tempFile);
            if (fin.openedOk())
                magicRead = fin.read(magic, sizeof(magic));
        }

        const bool looksLikeHtml = (magicRead >= 5 && (std::memcmp(magic, "<!DOC", 5) == 0
                                                    || std::memcmp(magic, "<!doc", 5) == 0
                                                    || std::memcmp(magic, "<html", 5) == 0
                                                    || std::memcmp(magic, "<HTML", 5) == 0));
        if (looksLikeHtml)
        {
            tempFile.deleteFile();
            const juce::String htmlErr = "Download host returned a web page instead of a direct archive file.";
            juce::MessageManager::callAsync([safeThis, slug = itemCopy.slug, title = itemCopy.title, htmlErr]() {
                if (safeThis == nullptr) return;
                if (auto* target = safeThis->findItemBySlug(slug))
                {
                    target->isDownloading = false;
                    target->isExtracting = false;
                    target->isFailed = true;
                    target->failReason = htmlErr;
                    safeThis->refreshCardForSlug(slug);
                    if (safeThis->selectedSlug == slug)
                        safeThis->refreshInspector();
                }
                ToastOverlay::show(title + ": " + htmlErr, true);
            });
            return;
        }

        const bool isZipMagic = (magicRead >= 4 && magic[0] == 'P' && magic[1] == 'K' && magic[2] == 3 && magic[3] == 4);
        const bool is7zMagic  = (magicRead >= 6 && magic[0] == '7' && magic[1] == 'z'
                                 && magic[2] == 0xBC && magic[3] == 0xAF && magic[4] == 0x27 && magic[5] == 0x1C);
        const bool isMultisample = tempFile.hasFileExtension("multisample");
        const bool isArchive  = !isMultisample && (isZipMagic || is7zMagic
                             || tempFile.hasFileExtension("zip;7z;dslibrary;tar;gz;tgz;xz;bz2"));

        getCommunityLibrariesRootDir().createDirectory();
        juce::File stagingDir = getCommunityLibrariesRootDir().getChildFile(safeSlug + ".staging");
        stagingDir.deleteRecursively();
        stagingDir.createDirectory();

        bool preparedOk = false;
        juce::String extractError;

        if (isArchive)
        {
            preparedOk = SampleMapComponent::extractArchiveToDirectory(tempFile, stagingDir, extractError);
        }
        else
        {
            // Direct single instrument or audio file
            const bool isSf2Magic = (magicRead >= 12
                && magic[0] == 'R' && magic[1] == 'I' && magic[2] == 'F' && magic[3] == 'F'
                && magic[8] == 's' && magic[9] == 'f' && magic[10] == 'b' && magic[11] == 'k');

            juce::String targetFileName = safeSlug;
            if (isSf2Magic)
                targetFileName += ".sf2";
            else if (tempFile.hasFileExtension("sfz;sf2;exs;adv;adg;xpm;multisample;dspreset;owmap;samplemap;xml;wav;flac;aif;aiff;mp3;ogg"))
                targetFileName += tempFile.getFileExtension();
            else
                targetFileName += detectAudioExtensionFromHeader(magic, static_cast<size_t>(std::max(0, magicRead)));

            preparedOk = tempFile.moveFileTo(stagingDir.getChildFile(targetFileName));
            if (!preparedOk)
                extractError = "Could not move downloaded file into local library directory.";
        }

        tempFile.deleteFile();

        if (!preparedOk || !directoryHasLoadableContent(stagingDir))
        {
            stagingDir.deleteRecursively();
            if (extractError.isEmpty())
                extractError = "Downloaded archive did not contain any supported presets or audio samples.";

            juce::MessageManager::callAsync([safeThis, slug = itemCopy.slug, title = itemCopy.title, extractError]() {
                if (safeThis == nullptr) return;
                if (auto* target = safeThis->findItemBySlug(slug))
                {
                    target->isDownloading = false;
                    target->isExtracting = false;
                    target->isFailed = true;
                    target->failReason = extractError;
                    safeThis->refreshCardForSlug(slug);
                    if (safeThis->selectedSlug == slug)
                        safeThis->refreshInspector();
                }
                ToastOverlay::show(title + ": " + extractError, true);
            });
            return;
        }

        // Atomically replace target directory with verified staging directory
        targetDir.deleteRecursively();
        if (!stagingDir.moveFileTo(targetDir))
        {
            stagingDir.copyDirectoryTo(targetDir);
            stagingDir.deleteRecursively();
        }

        if (!token->load())
            return;

        juce::MessageManager::callAsync([safeThis, slug = itemCopy.slug, targetDir, createNewRackSlot]() {
            if (safeThis == nullptr) return;
            auto* target = safeThis->findItemBySlug(slug);
            if (target == nullptr) return;

            target->isDownloading = false;
            target->isExtracting = false;
            target->isFailed = false;
            target->failReason.clear();
            target->isInstalled = true;
            target->localDir = targetDir;
            target->downloads += 1;

            safeThis->refreshCardForSlug(slug);
            if (safeThis->selectedSlug == slug)
                safeThis->refreshInspector();

            if (safeThis->onLoadIntoSamplerRequested)
                safeThis->onLoadIntoSamplerRequested(targetDir, *target, createNewRackSlot);
        });
    });
}

juce::String CommunityLibrariesComponent::normalizeDownloadUrl(const juce::String& rawUrl)
{
    juce::String url = rawUrl.trim();
    if (url.isEmpty())
        return url;

    if (url.containsIgnoreCase("dropbox.com/"))
    {
        if (url.contains("dl=0"))
            url = url.replace("dl=0", "dl=1");
        else if (!url.contains("dl=1"))
            url += (url.containsChar('?') ? "&dl=1" : "?dl=1");
    }

    if (url.containsIgnoreCase("drive.google.com/file/d/"))
    {
        juce::String id = url.fromFirstOccurrenceOf("/file/d/", false, true)
                             .upToFirstOccurrenceOf("/", false, false);
        if (id.isNotEmpty())
            url = "https://drive.google.com/uc?export=download&id=" + id;
    }

    return url;
}

juce::String CommunityLibrariesComponent::formatRelativeDate(const juce::String& isoDate)
{
    if (isoDate.length() < 10)
        return {};

    // Parse "YYYY-MM-DDTHH:MM:SS"
    const int year  = isoDate.substring(0, 4).getIntValue();
    const int month = isoDate.substring(5, 7).getIntValue();
    const int day   = isoDate.substring(8, 10).getIntValue();
    const int hour  = (isoDate.length() >= 13) ? isoDate.substring(11, 13).getIntValue() : 0;
    const int min   = (isoDate.length() >= 16) ? isoDate.substring(14, 16).getIntValue() : 0;

    if (year < 2000 || month < 1 || month > 12 || day < 1 || day > 31)
        return isoDate.substring(0, 10);

    juce::Time created(year, month - 1, day, hour, min, 0, 0, false);
    const auto diff = juce::Time::getCurrentTime() - created;
    const double hours = diff.inHours();
    if (hours >= 0.0 && hours < 1.0)
        return "just now";
    if (hours >= 1.0 && hours < 24.0)
        return juce::String(static_cast<int>(hours)) + "h ago";
    const double days = diff.inDays();
    if (days >= 1.0 && days < 30.0)
        return juce::String(static_cast<int>(days)) + "d ago";

    return isoDate.substring(0, 10);
}

juce::String CommunityLibrariesComponent::formatBytes(int64_t bytes)
{
    if (bytes <= 0)
        return "0 B";
    if (bytes < 1024)
        return juce::String(static_cast<juce::int64>(bytes)) + " B";
    if (bytes < 1024 * 1024)
        return juce::String(bytes / 1024.0, 1) + " KB";
    if (bytes < 1024LL * 1024LL * 1024LL)
        return juce::String(bytes / (1024.0 * 1024.0), 1) + " MB";
    return juce::String(bytes / (1024.0 * 1024.0 * 1024.0), 2) + " GB";
}

} // namespace openwav
