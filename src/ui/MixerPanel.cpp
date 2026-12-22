#include "ui/MixerPanel.h"

#include "ui/DAWTrackControls.h"
#include "ui/PluginPickerPopover.h"
#include "ui/TramiLookAndFeel.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace trami
{

namespace
{

juce::String formatDb(float gain)
{
    if (gain <= 0.0005f)
        return "-inf";
    const float db = 20.0f * std::log10(gain);
    if (std::abs(db) < 0.05f)
        return "0.0dB";
    return juce::String::formatted("%+.1fdB", db);
}

juce::String formatPan(float pan)
{
    if (std::abs(pan) < 0.02f)
        return "C";
    const int pct = juce::roundToInt(std::abs(pan) * 100.0f);
    return (pan < 0.0f ? "L" : "R") + juce::String(pct);
}

float parseDbText(const juce::String& text, float fallback)
{
    const juce::String raw = text.trim().toLowerCase();
    if (raw == "-inf" || raw == "inf" || raw == "mute" || raw == "off")
        return 0.0f;
    if (raw.endsWith("%"))
        return std::clamp(static_cast<float>(raw.dropLastCharacters(1).trim().getDoubleValue() / 100.0), 0.0f, 2.0f);
    if (raw.isNotEmpty())
    {
        juce::String cleaned = raw.endsWith("db") ? raw.dropLastCharacters(2).trim() : raw;
        const double db = cleaned.getDoubleValue();
        return (db <= -60.0) ? 0.0f : std::clamp(static_cast<float>(std::pow(10.0, db / 20.0)), 0.0f, 2.0f);
    }
    return fallback;
}

juce::Colour trackAccentColour(const PatternTrack& trk)
{
    if (trk.colorArgb != 0)
        return juce::Colour(trk.colorArgb);

    static constexpr std::uint32_t kModernPalette[] = {
        0xff63d988, 0xffb4a2f0, 0xff72c4fa, 0xfff2bf66, 0xfff294ab,
        0xff6ad8cc, 0xff9d94f2, 0xffa2dc6d, 0xffefa274, 0xff85b8f8
    };
    constexpr std::size_t kPaletteCount = sizeof(kModernPalette) / sizeof(kModernPalette[0]);

    SampleId sid = trk.sampleId;
    if (!sid.isValid() && !trk.clips.empty())
        sid = trk.clips.front().sampleId;
    if (sid.isValid())
        return juce::Colour(kModernPalette[(sid.value - 1) % kPaletteCount]);
    return Palette::accent;
}

class MixerFxButton final : public juce::TextButton
{
public:
    std::function<void()> onBypassToggle;
    void mouseDown(const juce::MouseEvent& e) override
    {
        if ((e.mods.isPopupMenu() || e.mods.isAltDown()) && onBypassToggle)
        {
            onBypassToggle();
            return;
        }
        juce::TextButton::mouseDown(e);
    }
};

void drawVerticalStereoMeter(juce::Graphics& g, juce::Rectangle<float> area, float peakL, float peakR,
                             bool armed = false, bool monoInput = false)
{
    g.setColour(Palette::tone(0xff111115));
    g.fillRoundedRectangle(area, 2.0f);
    if (armed)
    {
        g.setColour(Palette::danger.withAlpha(0.45f));
        g.drawRoundedRectangle(area, 2.0f, 1.0f);
    }

    const float pad = 1.5f;
    const float gap = 1.5f;
    const float chW = std::max(2.0f, (area.getWidth() - pad * 2.0f - gap) * 0.5f);
    const float innerH = std::max(1.0f, area.getHeight() - pad * 2.0f);
    const float bottomY = area.getBottom() - pad;

    auto drawChan = [&](float cx, float w, float level)
    {
        if (level <= 0.001f)
            return;
        const float db = 20.0f * std::log10(std::max(1e-5f, level));
        const float norm = std::clamp((db + 48.0f) / 51.0f, 0.0f, 1.0f);
        const float fillH = innerH * norm;
        if (fillH < 1.0f)
            return;

        juce::ColourGradient grad(juce::Colour(0xff22c55e), cx, bottomY,
                                  juce::Colour(0xffef4444), cx, area.getY() + pad, false);
        grad.addColour(0.68, juce::Colour(0xff84cc16));
        grad.addColour(0.84, juce::Colour(0xfff59e0b));
        g.setGradientFill(grad);
        g.fillRect(cx, bottomY - fillH, w, fillH);
    };

    if (armed && monoInput)
    {
        drawChan(area.getX() + pad, std::max(4.0f, area.getWidth() - pad * 2.0f), std::max(peakL, peakR));
    }
    else
    {
        drawChan(area.getX() + pad, chW, peakL);
        drawChan(area.getX() + pad + chW + gap, chW, peakR);
    }
}

} // namespace

// ============================================================================
// Inline Console Insert Rack (Track / Bus / Master FX + MIDI Instrument slot)
// ============================================================================
class MixerPanel::InsertRackView final : public juce::Component, public juce::TooltipClient
{
public:
    InsertRackView(MixerPanel& owner, PluginHost::TargetKind kind, int targetIndex)
        : owner_(owner), kind_(kind), targetIndex_(targetIndex)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    int preferredHeight(int maxHeight) const
    {
        const int rows = totalRowCount();
        const int ideal = rows * kRowH + 4;
        return std::clamp(ideal, kRowH + 4, std::max(kRowH + 4, maxHeight));
    }

    juce::String getTooltip() override { return currentTooltip_; }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds();
        g.setColour(Palette::tone(0xff14161c));
        g.fillRoundedRectangle(bounds.toFloat(), 4.0f);
        g.setColour(Palette::ink().withAlpha(0.10f));
        g.drawRoundedRectangle(bounds.toFloat().reduced(0.5f), 4.0f, 0.8f);

        const int w = bounds.getWidth() - 4;
        int y = 2;
        int rowIdx = 0;

        // Optional MIDI Instrument row at top
        if (isMidiTrack())
        {
            const auto r = juce::Rectangle<int>(2, y, w, kRowH - 1);
            const auto [instLabel, hasInst, isShared] = midiInstrumentInfo();
            const bool hovered = (hoveredRow_ == rowIdx);

            const juce::Colour baseCol = isShared ? juce::Colour(0xff14b8a6) : juce::Colour(0xff8b5cf6);
            g.setColour(hasInst ? baseCol.withAlpha(hovered ? 0.36f : 0.24f)
                                : Palette::ink().withAlpha(hovered ? 0.10f : 0.04f));
            g.fillRoundedRectangle(r.toFloat(), 3.0f);
            g.setColour(hasInst ? baseCol.withAlpha(0.65f) : Palette::ink().withAlpha(0.14f));
            g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 3.0f, 0.8f);

            g.setFont(Typography::bold(9.5f));
            g.setColour(hasInst ? Palette::ink() : Palette::textDim);
            if (hasInst)
            {
                g.drawText(instLabel, r.withTrimmedLeft(4).withTrimmedRight(15), juce::Justification::centredLeft, true);
                const int sepX = r.getRight() - 14;
                g.setColour(baseCol.withAlpha(0.40f));
                g.drawVerticalLine(sepX, static_cast<float>(r.getY() + 2), static_cast<float>(r.getBottom() - 2));
                g.setColour(Palette::ink().withAlpha(0.85f));
                g.drawText(juce::String::fromUTF8("\xe2\x96\xbe"), sepX, r.getY(), 14, r.getHeight(),
                           juce::Justification::centred, false);
            }
            else
            {
                g.drawText(instLabel, r.reduced(4, 0), juce::Justification::centredLeft, true);
            }

            y += kRowH;
            ++rowIdx;
        }

        // FX chain plugin slots
        const auto* chain = fxChain();
        const int maxVisible = std::max(0, (bounds.getHeight() - y - kRowH - 2) / kRowH);
        const int numSlots = chain != nullptr ? static_cast<int>(chain->size()) : 0;
        const int shownSlots = std::min(numSlots, maxVisible);

        for (int s = 0; s < shownSlots; ++s)
        {
            const auto& slot = (*chain)[static_cast<std::size_t>(s)];
            const auto r = juce::Rectangle<int>(2, y, w, kRowH - 1);
            const bool hovered = (hoveredRow_ == rowIdx);

            const juce::Colour pillBg = slot.bypassed
                                            ? juce::Colour(0xffb45309).withAlpha(hovered ? 0.32f : 0.20f)
                                            : Palette::accent.withAlpha(hovered ? 0.30f : 0.18f);
            g.setColour(pillBg);
            g.fillRoundedRectangle(r.toFloat(), 3.0f);

            // Power dot on left
            const juce::Colour dotCol = slot.bypassed ? juce::Colour(0xfff59e0b) : juce::Colour(0xff22d3ee);
            g.setColour(dotCol);
            g.fillEllipse(static_cast<float>(r.getX() + 4), static_cast<float>(r.getCentreY()) - 2.5f, 5.0f, 5.0f);

            g.setFont(Typography::regular(9.5f));
            g.setColour(slot.bypassed ? Palette::textDim : Palette::ink());
            g.drawText(juce::String::fromUTF8(slot.name.c_str()),
                       r.withTrimmedLeft(12).withTrimmedRight(3),
                       juce::Justification::centredLeft, true);

            y += kRowH;
            ++rowIdx;
        }

        // "+ FX" row at bottom
        if (y + kRowH - 2 <= bounds.getHeight())
        {
            const auto r = juce::Rectangle<int>(2, y, w, kRowH - 1);
            const bool hovered = (hoveredRow_ == rowIdx);
            g.setColour(Palette::ink().withAlpha(hovered ? 0.11f : 0.03f));
            g.fillRoundedRectangle(r.toFloat(), 3.0f);
            g.setFont(Typography::micro(true));
            g.setColour(hovered ? Palette::accent : Palette::textDim.withAlpha(0.75f));
            const juce::String addLabel = (numSlots > shownSlots)
                                              ? ("+" + juce::String(numSlots - shownSlots) + " / + FX")
                                              : "+ FX";
            g.drawText(addLabel, r, juce::Justification::centred, false);
        }
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        const int r = rowAtY(e.y);
        if (r != hoveredRow_)
        {
            hoveredRow_ = r;
            updateTooltipForRow(r);
            repaint();
        }
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        if (hoveredRow_ != -1)
        {
            hoveredRow_ = -1;
            currentTooltip_.clear();
            repaint();
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const int row = rowAtY(e.y);
        if (row < 0)
            return;

        int cursor = 0;
        if (isMidiTrack())
        {
            if (row == cursor)
            {
                const auto [instLabel, hasInst, isShared] = midiInstrumentInfo();
                juce::ignoreUnused(instLabel, isShared);
                const bool clickedChevron = hasInst && (e.x >= getWidth() - 16);
                if (owner_.onTrackInstrumentClicked)
                    owner_.onTrackInstrumentClicked(targetIndex_, clickedChevron || e.mods.isPopupMenu() || e.mods.isShiftDown());
                return;
            }
            ++cursor;
        }

        auto* chain = mutableFxChain();
        const int maxVisible = std::max(0, (getHeight() - (cursor * kRowH + 2) - kRowH - 2) / kRowH);
        const int numSlots = chain != nullptr ? static_cast<int>(chain->size()) : 0;
        const int shownSlots = std::min(numSlots, maxVisible);

        const int slotIdx = row - cursor;
        if (slotIdx >= 0 && slotIdx < shownSlots && chain != nullptr)
        {
            if (e.mods.isPopupMenu())
            {
                showSlotContextMenu(slotIdx, localPointToGlobal(e.getPosition()));
                return;
            }
            // Click left power dot or Alt+click -> toggle bypass
            if (e.x <= 14 || e.mods.isAltDown())
            {
                toggleSlotBypass(slotIdx);
                return;
            }
            // Left-click -> open/toggle native plugin UI directly
            owner_.engine_.pluginHost().openPluginEditor(
                kind_, static_cast<std::uint32_t>(targetIndex_), slotIdx, true);
            return;
        }

        // "+ FX" / "+N / + FX" row: if overflow slots are hidden, offer quick access to them + Insert FX
        if (slotIdx == shownSlots)
        {
            const auto anchor = localAreaToGlobal(juce::Rectangle<int>(2, row * kRowH + 2, getWidth() - 4, kRowH));
            if (chain != nullptr && numSlots > shownSlots)
            {
                juce::PopupMenu m;
                m.addSectionHeader("Hidden FX Slots");
                for (int s = shownSlots; s < numSlots; ++s)
                {
                    const auto& sl = (*chain)[static_cast<std::size_t>(s)];
                    const juce::String lbl = juce::String::fromUTF8(sl.name.c_str()) + (sl.bypassed ? " (Bypassed)" : "");
                    m.addItem(100 + s, lbl);
                }
                m.addSeparator();
                m.addItem(1, "+ Insert FX...");
                juce::Component::SafePointer<InsertRackView> safeThis(this);
                m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(anchor),
                                [safeThis, anchor](int res) {
                                    if (safeThis == nullptr)
                                        return;
                                    if (res == 1)
                                        safeThis->openAddFxPopover(anchor);
                                    else if (res >= 100)
                                        safeThis->owner_.engine_.pluginHost().openPluginEditor(
                                            safeThis->kind_, static_cast<std::uint32_t>(safeThis->targetIndex_),
                                            res - 100, true);
                                });
            }
            else
            {
                openAddFxPopover(anchor);
            }
        }
    }

private:
    static constexpr int kRowH = 17;

    bool isMidiTrack() const
    {
        if (kind_ != PluginHost::TargetKind::Track)
            return false;
        const auto* pat = owner_.song_.findPattern(owner_.patternId_);
        return pat != nullptr && targetIndex_ >= 0 && targetIndex_ < static_cast<int>(pat->tracks.size()) &&
               pat->tracks[static_cast<std::size_t>(targetIndex_)].isMidi();
    }

    struct MidiInstInfo { juce::String label; bool hasInst = false; bool isShared = false; };
    MidiInstInfo midiInstrumentInfo() const
    {
        const auto* pat = owner_.song_.findPattern(owner_.patternId_);
        if (pat == nullptr || targetIndex_ < 0 || targetIndex_ >= static_cast<int>(pat->tracks.size()))
            return {"+ Inst", false, false};
        const auto& trk = pat->tracks[static_cast<std::size_t>(targetIndex_)];
        if (trk.instrumentTargetTrack >= 0 &&
            trk.instrumentTargetTrack < static_cast<int>(pat->tracks.size()) &&
            trk.instrumentTargetTrack != targetIndex_)
        {
            const auto& host = pat->tracks[static_cast<std::size_t>(trk.instrumentTargetTrack)];
            if (host.instrument.has_value())
                return {"-> " + juce::String::fromUTF8(host.instrument->name.c_str()), true, true};
        }
        if (trk.instrument.has_value())
            return {juce::String::fromUTF8(trk.instrument->name.c_str()), true, false};
        return {"+ Inst", false, false};
    }

    const std::vector<PluginSlot>* fxChain() const
    {
        const auto* pat = owner_.song_.findPattern(owner_.patternId_);
        if (pat == nullptr)
            return nullptr;
        if (kind_ == PluginHost::TargetKind::Track && targetIndex_ >= 0 &&
            targetIndex_ < static_cast<int>(pat->tracks.size()))
            return &pat->tracks[static_cast<std::size_t>(targetIndex_)].fxChain;
        if (kind_ == PluginHost::TargetKind::Bus && targetIndex_ >= 0 &&
            targetIndex_ < static_cast<int>(pat->buses.size()))
            return &pat->buses[static_cast<std::size_t>(targetIndex_)].fxChain;
        if (kind_ == PluginHost::TargetKind::Master)
            return &pat->masterFxChain;
        return nullptr;
    }

    std::vector<PluginSlot>* mutableFxChain()
    {
        auto* pat = owner_.song_.findPattern(owner_.patternId_);
        if (pat == nullptr)
            return nullptr;
        if (kind_ == PluginHost::TargetKind::Track && targetIndex_ >= 0 &&
            targetIndex_ < static_cast<int>(pat->tracks.size()))
            return &pat->tracks[static_cast<std::size_t>(targetIndex_)].fxChain;
        if (kind_ == PluginHost::TargetKind::Bus && targetIndex_ >= 0 &&
            targetIndex_ < static_cast<int>(pat->buses.size()))
            return &pat->buses[static_cast<std::size_t>(targetIndex_)].fxChain;
        if (kind_ == PluginHost::TargetKind::Master)
            return &pat->masterFxChain;
        return nullptr;
    }

    int totalRowCount() const
    {
        const auto* chain = fxChain();
        const int slots = chain != nullptr ? static_cast<int>(chain->size()) : 0;
        return (isMidiTrack() ? 1 : 0) + slots + 1;
    }

    int rowAtY(int y) const
    {
        if (y < 2 || y >= getHeight() - 2)
            return -1;
        return (y - 2) / kRowH;
    }

    void updateTooltipForRow(int row)
    {
        currentTooltip_.clear();
        if (row < 0)
            return;
        int cursor = 0;
        if (isMidiTrack())
        {
            if (row == cursor)
            {
                currentTooltip_ = "Click name: Open Instrument UI | Click " + juce::String::fromUTF8("\xe2\x96\xbe") + " or right-click: Change Instrument";
                return;
            }
            ++cursor;
        }
        const auto* chain = fxChain();
        const int maxVisible = std::max(0, (getHeight() - (cursor * kRowH + 2) - kRowH - 2) / kRowH);
        const int numSlots = chain != nullptr ? static_cast<int>(chain->size()) : 0;
        const int shownSlots = std::min(numSlots, maxVisible);
        const int slotIdx = row - cursor;
        if (slotIdx >= 0 && slotIdx < shownSlots && chain != nullptr)
        {
            const auto& slot = (*chain)[static_cast<std::size_t>(slotIdx)];
            currentTooltip_ = juce::String::fromUTF8(slot.name.c_str()) +
                              " - Click: Open UI | Dot / Alt+click: Bypass | Right-click: Options";
        }
        else if (slotIdx == shownSlots)
        {
            currentTooltip_ = "Insert a VST3 / AU effect plugin on this channel";
        }
    }

    void commitChainChange()
    {
        if (auto* pat = owner_.song_.findPattern(owner_.patternId_))
        {
            owner_.engine_.pluginHost().syncFromPattern(*pat);
            owner_.engine_.pluginHost().syncLatenciesIntoPattern(*pat);
        }
        if (owner_.onFxChainModified)
            owner_.onFxChainModified();
        owner_.refreshFromModel();
    }

    void toggleSlotBypass(int slotIdx)
    {
        auto* chain = mutableFxChain();
        if (chain == nullptr || slotIdx < 0 || slotIdx >= static_cast<int>(chain->size()))
            return;
        (*chain)[static_cast<std::size_t>(slotIdx)].bypassed = !(*chain)[static_cast<std::size_t>(slotIdx)].bypassed;
        commitChainChange();
    }

    void showSlotContextMenu(int slotIdx, juce::Point<int> screenPt)
    {
        auto* chain = mutableFxChain();
        if (chain == nullptr || slotIdx < 0 || slotIdx >= static_cast<int>(chain->size()))
            return;
        const bool bypassed = (*chain)[static_cast<std::size_t>(slotIdx)].bypassed;
        const int count = static_cast<int>(chain->size());

        juce::PopupMenu m;
        m.addItem(1, "Open Plugin UI");
        m.addItem(2, bypassed ? "Enable Plugin" : "Bypass Plugin");
        m.addSeparator();
        m.addItem(3, "Move Up", slotIdx > 0);
        m.addItem(4, "Move Down", slotIdx + 1 < count);
        m.addSeparator();
        m.addItem(5, "Open in FX Rack");
        m.addItem(6, "Remove Plugin");

        juce::Component::SafePointer<InsertRackView> safeThis(this);
        m.showMenuAsync(
            juce::PopupMenu::Options().withTargetScreenArea(juce::Rectangle<int>(screenPt.x, screenPt.y, 1, 1)),
            [safeThis, slotIdx](int res)
            {
                if (safeThis == nullptr || res == 0)
                    return;
                auto* ch = safeThis->mutableFxChain();
                if (ch == nullptr || slotIdx < 0 || slotIdx >= static_cast<int>(ch->size()))
                    return;
                if (res == 1)
                {
                    safeThis->owner_.engine_.pluginHost().openPluginEditor(
                        safeThis->kind_, static_cast<std::uint32_t>(safeThis->targetIndex_), slotIdx, false);
                }
                else if (res == 2)
                {
                    safeThis->toggleSlotBypass(slotIdx);
                }
                else if (res == 3 && slotIdx > 0)
                {
                    std::swap((*ch)[static_cast<std::size_t>(slotIdx)], (*ch)[static_cast<std::size_t>(slotIdx - 1)]);
                    safeThis->commitChainChange();
                }
                else if (res == 4 && slotIdx + 1 < static_cast<int>(ch->size()))
                {
                    std::swap((*ch)[static_cast<std::size_t>(slotIdx)], (*ch)[static_cast<std::size_t>(slotIdx + 1)]);
                    safeThis->commitChainChange();
                }
                else if (res == 5)
                {
                    if (safeThis->kind_ == PluginHost::TargetKind::Track && safeThis->owner_.onTrackFxClicked)
                        safeThis->owner_.onTrackFxClicked(safeThis->targetIndex_);
                    else if (safeThis->kind_ == PluginHost::TargetKind::Bus && safeThis->owner_.onBusFxClicked)
                        safeThis->owner_.onBusFxClicked(safeThis->targetIndex_);
                    else if (safeThis->kind_ == PluginHost::TargetKind::Master && safeThis->owner_.onMasterFxClicked)
                        safeThis->owner_.onMasterFxClicked();
                }
                else if (res == 6)
                {
                    ch->erase(ch->begin() + slotIdx);
                    safeThis->commitChainChange();
                }
            });
    }

    void openAddFxPopover(juce::Rectangle<int> anchorScreenRect)
    {
        juce::Component::SafePointer<InsertRackView> safeThis(this);
        PluginPickerPopover::Callbacks cbs;
        cbs.onPluginChosen = [safeThis](const juce::PluginDescription& desc)
        {
            if (safeThis == nullptr)
                return;
            auto* ch = safeThis->mutableFxChain();
            if (ch == nullptr)
                return;
            PluginSlot slot;
            slot.name = desc.name.toStdString();
            slot.format = desc.pluginFormatName.toStdString();
            slot.fileOrIdentifier = desc.fileOrIdentifier.toStdString();
            slot.identifierString = desc.createIdentifierString().toStdString();
            const int newSlotIdx = static_cast<int>(ch->size());
            ch->push_back(std::move(slot));
            safeThis->commitChainChange();
            safeThis->owner_.engine_.pluginHost().openPluginEditor(
                safeThis->kind_, static_cast<std::uint32_t>(safeThis->targetIndex_), newSlotIdx, false);
        };
        cbs.onScanRequested = [safeThis]()
        {
            if (safeThis != nullptr)
                safeThis->owner_.engine_.pluginHost().scanDefaultPluginPaths();
        };

        juce::String title = "Insert FX";
        if (kind_ == PluginHost::TargetKind::Track)
            title = "Insert FX - Track " + juce::String(targetIndex_ + 1);
        else if (kind_ == PluginHost::TargetKind::Bus)
            title = "Insert FX - Bus " + juce::String(targetIndex_ + 1);
        else if (kind_ == PluginHost::TargetKind::Master)
            title = "Insert FX - Master";

        auto picker = std::make_unique<PluginPickerPopover>(
            owner_.engine_.pluginHost(), PluginPickerPopover::Mode::Effects,
            title, std::string{}, false, std::vector<PluginPickerPopover::SharedHostOption>{}, std::move(cbs));
        juce::CallOutBox::launchAsynchronously(std::move(picker), anchorScreenRect, nullptr);
    }

    MixerPanel& owner_;
    PluginHost::TargetKind kind_;
    int targetIndex_ = 0;
    int hoveredRow_ = -1;
    juce::String currentTooltip_;
};

// ============================================================================
// Track Channel Strip
// ============================================================================
class MixerPanel::ChannelStrip final : public juce::Component
{
public:
    ChannelStrip(MixerPanel& owner, int trackIndex)
        : owner_(owner), trackIndex_(trackIndex),
          inserts_(owner, PluginHost::TargetKind::Track, trackIndex)
    {
        fxButton_.setButtonText("FX");
        fxButton_.onClick = [this]()
        {
            if (owner_.onTrackFxClicked)
                owner_.onTrackFxClicked(trackIndex_);
        };
        fxButton_.onBypassToggle = [this]()
        {
            if (owner_.onTrackFxBypass)
                owner_.onTrackFxBypass(trackIndex_);
        };
        addAndMakeVisible(fxButton_);
        addAndMakeVisible(inserts_);

        muteButton_.setTooltip("Mute Track (applies to all selected tracks)");
        muteButton_.onClick = [this]()
        {
            if (auto* pat = owner_.song_.findPattern(owner_.patternId_))
            {
                const bool muted = muteButton_.getToggleState();
                for (int idx : owner_.targetTracksFor(trackIndex_))
                {
                    pat->tracks[static_cast<std::size_t>(idx)].muted = muted;
                    if (owner_.onTrackMixChanged)
                        owner_.onTrackMixChanged(idx);
                }
                owner_.refreshFromModel();
            }
        };
        addAndMakeVisible(muteButton_);

        soloButton_.setTooltip("Solo Track (applies to all selected tracks)");
        soloButton_.onClick = [this]()
        {
            if (auto* pat = owner_.song_.findPattern(owner_.patternId_))
            {
                const bool solo = soloButton_.getToggleState();
                for (int idx : owner_.targetTracksFor(trackIndex_))
                {
                    pat->tracks[static_cast<std::size_t>(idx)].solo = solo;
                    if (owner_.onTrackMixChanged)
                        owner_.onTrackMixChanged(idx);
                }
                owner_.refreshFromModel();
            }
        };
        addAndMakeVisible(soloButton_);

        armButton_.setTooltip("Arm Track for Recording (applies to all selected tracks)");
        armButton_.onClick = [this]()
        {
            if (auto* pat = owner_.song_.findPattern(owner_.patternId_))
            {
                const bool armed = armButton_.getToggleState();
                for (int idx : owner_.targetTracksFor(trackIndex_))
                {
                    pat->tracks[static_cast<std::size_t>(idx)].armed = armed;
                    if (owner_.onTrackMixChanged)
                        owner_.onTrackMixChanged(idx);
                }
                owner_.refreshFromModel();
            }
        };
        addAndMakeVisible(armButton_);

        inputButton_.onSelectInputChannel = [this]() { showInputMenu(); };
        addAndMakeVisible(inputButton_);

        outputButton_.setButtonText("Master");
        outputButton_.setTooltip("Track Output Routing (Master or Bus channel)");
        outputButton_.onClick = [this]() { showOutputMenu(); };
        addAndMakeVisible(outputButton_);

        panSlider_.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        panSlider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        panSlider_.setRange(-1.0, 1.0, 0.01);
        panSlider_.setDoubleClickReturnValue(true, 0.0);
        panSlider_.setScrollWheelEnabled(false);
        panSlider_.setTooltip("Track Pan (Drag up/down or left/right; double-click to center)");
        panSlider_.onDragStart = [this]()
        {
            dragStartPans_.clear();
            if (const auto* pat = owner_.song_.findPattern(owner_.patternId_))
            {
                if (trackIndex_ >= 0 && trackIndex_ < static_cast<int>(pat->tracks.size()))
                {
                    const int anchorMixIdx = pat->resolveMixTrack(trackIndex_);
                    dragAnchorPan_ = pat->tracks[static_cast<std::size_t>(anchorMixIdx)].mix.pan;
                    for (int idx : owner_.targetTracksFor(trackIndex_))
                    {
                        const int mixIdx = pat->resolveMixTrack(idx);
                        dragStartPans_[mixIdx] = pat->tracks[static_cast<std::size_t>(mixIdx)].mix.pan;
                    }
                }
            }
        };
        panSlider_.onDragEnd = [this]() { dragStartPans_.clear(); };
        panSlider_.onValueChange = [this]()
        {
            const float pan = static_cast<float>(panSlider_.getValue());
            if (auto* pat = owner_.song_.findPattern(owner_.patternId_))
            {
                std::vector<int> mixTargets;
                for (int idx : owner_.targetTracksFor(trackIndex_))
                {
                    const int mixIdx = pat->resolveMixTrack(idx);
                    if (std::find(mixTargets.begin(), mixTargets.end(), mixIdx) == mixTargets.end())
                        mixTargets.push_back(mixIdx);
                }
                if (mixTargets.size() > 1 && !dragStartPans_.empty())
                {
                    const float delta = pan - dragAnchorPan_;
                    for (int mixIdx : mixTargets)
                    {
                        const float base = dragStartPans_.count(mixIdx)
                            ? dragStartPans_[mixIdx]
                            : pat->tracks[static_cast<std::size_t>(mixIdx)].mix.pan;
                        pat->tracks[static_cast<std::size_t>(mixIdx)].mix.pan = std::clamp(base + delta, -1.0f, 1.0f);
                        if (owner_.onTrackMixChanged)
                            owner_.onTrackMixChanged(mixIdx);
                    }
                    owner_.refreshFromModel();
                    return;
                }
                for (int mixIdx : mixTargets)
                {
                    pat->tracks[static_cast<std::size_t>(mixIdx)].mix.pan = pan;
                    if (owner_.onTrackMixChanged)
                        owner_.onTrackMixChanged(mixIdx);
                }
            }
            panLabel_.setText(formatPan(pan), juce::dontSendNotification);
            owner_.refreshFromModel();
        };
        addAndMakeVisible(panSlider_);

        panLabel_.setFont(Typography::bold(9.5f));
        panLabel_.setBorderSize(juce::BorderSize<int>(1, 2, 1, 2));
        panLabel_.setColour(juce::Label::backgroundColourId, Palette::tone(0xff16161b));
        panLabel_.setColour(juce::Label::outlineColourId, Palette::tone(0xff32323c));
        panLabel_.setColour(juce::Label::textColourId, Palette::tone(0xffd8d8e4));
        panLabel_.setColour(juce::Label::backgroundWhenEditingColourId, Palette::tone(0xff101015));
        panLabel_.setColour(juce::Label::textWhenEditingColourId, Palette::ink());
        panLabel_.setJustificationType(juce::Justification::centred);
        panLabel_.setEditable(true, true, false);
        panLabel_.setMouseCursor(juce::MouseCursor::IBeamCursor);
        panLabel_.setTooltip("Track Pan (Click to type C, L50, R100, -50, +50)");
        panLabel_.onEditorShow = [this]()
        {
            if (auto* ed = panLabel_.getCurrentTextEditor())
            {
                ed->setFont(Typography::bold(9.5f));
                ed->setJustification(juce::Justification::centred);
                ed->selectAll();
            }
        };
        panLabel_.onTextChange = [this]()
        {
            auto* pat = owner_.song_.findPattern(owner_.patternId_);
            if (pat == nullptr || trackIndex_ < 0 || trackIndex_ >= static_cast<int>(pat->tracks.size()))
                return;
            const juce::String raw = panLabel_.getText().trim().toUpperCase();
            std::optional<float> parsed;
            if (raw == "C" || raw == "CENTER" || raw == "0")
                parsed = 0.0f;
            else if (raw.startsWith("L"))
                parsed = std::clamp(-static_cast<float>(raw.substring(1).trim().getDoubleValue() / 100.0), -1.0f, 1.0f);
            else if (raw.startsWith("R"))
                parsed = std::clamp(static_cast<float>(raw.substring(1).trim().getDoubleValue() / 100.0), -1.0f, 1.0f);
            else if (raw.isNotEmpty())
            {
                double v = raw.getDoubleValue();
                if (std::abs(v) > 1.0)
                    v /= 100.0;
                parsed = std::clamp(static_cast<float>(v), -1.0f, 1.0f);
            }
            const int mixIdx = pat->resolveMixTrack(trackIndex_);
            if (parsed.has_value())
            {
                pat->tracks[static_cast<std::size_t>(mixIdx)].mix.pan = *parsed;
                panSlider_.setValue(*parsed, juce::dontSendNotification);
                if (owner_.onTrackMixChanged)
                    owner_.onTrackMixChanged(mixIdx);
                owner_.refreshFromModel();
            }
            panLabel_.setText(formatPan(pat->tracks[static_cast<std::size_t>(mixIdx)].mix.pan),
                              juce::dontSendNotification);
        };
        addAndMakeVisible(panLabel_);

        fader_.setSliderStyle(juce::Slider::LinearVertical);
        fader_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        fader_.setRange(0.0, 2.0, 0.01);
        fader_.setDoubleClickReturnValue(true, 1.0);
        fader_.setScrollWheelEnabled(false);
        fader_.setTooltip("Track Volume (Double-click to reset to 0.0 dB; adjusts selected tracks relatively)");
        fader_.onDragStart = [this]()
        {
            dragStartVols_.clear();
            if (const auto* pat = owner_.song_.findPattern(owner_.patternId_))
            {
                if (trackIndex_ >= 0 && trackIndex_ < static_cast<int>(pat->tracks.size()))
                {
                    const int anchorMixIdx = pat->resolveMixTrack(trackIndex_);
                    dragAnchorVol_ = pat->tracks[static_cast<std::size_t>(anchorMixIdx)].mix.volume;
                    for (int idx : owner_.targetTracksFor(trackIndex_))
                    {
                        const int mixIdx = pat->resolveMixTrack(idx);
                        dragStartVols_[mixIdx] = pat->tracks[static_cast<std::size_t>(mixIdx)].mix.volume;
                    }
                }
            }
        };
        fader_.onDragEnd = [this]() { dragStartVols_.clear(); };
        fader_.onValueChange = [this]()
        {
            const float vol = static_cast<float>(fader_.getValue());
            if (auto* pat = owner_.song_.findPattern(owner_.patternId_))
            {
                std::vector<int> mixTargets;
                for (int idx : owner_.targetTracksFor(trackIndex_))
                {
                    const int mixIdx = pat->resolveMixTrack(idx);
                    if (std::find(mixTargets.begin(), mixTargets.end(), mixIdx) == mixTargets.end())
                        mixTargets.push_back(mixIdx);
                }
                if (mixTargets.size() > 1 && !dragStartVols_.empty())
                {
                    const float delta = vol - dragAnchorVol_;
                    for (int mixIdx : mixTargets)
                    {
                        const float base = dragStartVols_.count(mixIdx)
                            ? dragStartVols_[mixIdx]
                            : pat->tracks[static_cast<std::size_t>(mixIdx)].mix.volume;
                        pat->tracks[static_cast<std::size_t>(mixIdx)].mix.volume = std::clamp(base + delta, 0.0f, 2.0f);
                        if (owner_.onTrackMixChanged)
                            owner_.onTrackMixChanged(mixIdx);
                    }
                    owner_.refreshFromModel();
                    return;
                }
                for (int mixIdx : mixTargets)
                {
                    pat->tracks[static_cast<std::size_t>(mixIdx)].mix.volume = vol;
                    if (owner_.onTrackMixChanged)
                        owner_.onTrackMixChanged(mixIdx);
                }
            }
            volLabel_.setText(formatDb(vol), juce::dontSendNotification);
            owner_.refreshFromModel();
        };
        addAndMakeVisible(fader_);

        volLabel_.setFont(Typography::bold(9.5f));
        volLabel_.setBorderSize(juce::BorderSize<int>(1, 2, 1, 2));
        volLabel_.setColour(juce::Label::backgroundColourId, Palette::tone(0xff16161b));
        volLabel_.setColour(juce::Label::outlineColourId, Palette::tone(0xff32323c));
        volLabel_.setColour(juce::Label::textColourId, Palette::tone(0xffd8d8e4));
        volLabel_.setJustificationType(juce::Justification::centred);
        volLabel_.setEditable(true, true, false);
        volLabel_.setTooltip("Track Volume (Click to type dB)");
        volLabel_.onTextChange = [this]()
        {
            auto* pat = owner_.song_.findPattern(owner_.patternId_);
            if (pat == nullptr || trackIndex_ < 0 || trackIndex_ >= static_cast<int>(pat->tracks.size()))
                return;
            const int primaryMixIdx = pat->resolveMixTrack(trackIndex_);
            auto& trk = pat->tracks[static_cast<std::size_t>(primaryMixIdx)];
            const float vol = parseDbText(volLabel_.getText(), trk.mix.volume);
            std::vector<int> mixTargets;
            for (int idx : owner_.targetTracksFor(trackIndex_))
            {
                const int mixIdx = pat->resolveMixTrack(idx);
                if (std::find(mixTargets.begin(), mixTargets.end(), mixIdx) == mixTargets.end())
                    mixTargets.push_back(mixIdx);
            }
            for (int mixIdx : mixTargets)
            {
                pat->tracks[static_cast<std::size_t>(mixIdx)].mix.volume = vol;
                if (owner_.onTrackMixChanged)
                    owner_.onTrackMixChanged(mixIdx);
            }
            fader_.setValue(vol, juce::dontSendNotification);
            volLabel_.setText(formatDb(vol), juce::dontSendNotification);
            owner_.refreshFromModel();
        };
        addAndMakeVisible(volLabel_);

        syncFromModel();
        addMouseListener(this, true);
    }

    ~ChannelStrip() override
    {
        removeMouseListener(this);
    }

    int trackIndex() const noexcept { return trackIndex_; }

    void setSelected(bool sel)
    {
        if (selected_ != sel)
        {
            selected_ = sel;
            repaint();
        }
    }

    void setMeterLevels(float l, float r)
    {
        float nextL = std::max(l, peakL_ * 0.80f);
        float nextR = std::max(r, peakR_ * 0.80f);
        if (nextL < 0.001f) nextL = 0.0f;
        if (nextR < 0.001f) nextR = 0.0f;
        if (std::abs(nextL - peakL_) > 1e-5f || std::abs(nextR - peakR_) > 1e-5f)
        {
            peakL_ = nextL;
            peakR_ = nextR;
            repaint(meterRect_.toNearestInt().expanded(2));
        }
    }

    void syncFromModel()
    {
        const auto* pat = owner_.song_.findPattern(owner_.patternId_);
        if (pat == nullptr || trackIndex_ < 0 || trackIndex_ >= static_cast<int>(pat->tracks.size()))
            return;

        const auto& trk = pat->tracks[static_cast<std::size_t>(trackIndex_)];
        accent_ = trackAccentColour(trk);

        trackName_ = trk.name.empty() ? juce::String() : juce::String::fromUTF8(trk.name.c_str());
        if (trackName_.isEmpty())
        {
            SampleId sid = trk.sampleId;
            if (!sid.isValid() && !trk.clips.empty())
                sid = trk.clips.front().sampleId;
            if (const Sample* s = owner_.song_.findSample(sid))
                trackName_ = juce::String::fromUTF8(s->name.c_str());
            else
                trackName_ = "Track " + juce::String(trackIndex_ + 1);
        }

        muteButton_.setToggleState(trk.muted, juce::dontSendNotification);
        soloButton_.setToggleState(trk.solo, juce::dontSendNotification);
        armButton_.setToggleState(trk.armed, juce::dontSendNotification);
        armed_ = trk.armed;
        const int availCh = owner_.engine_.numInputChannels();
        const bool effStereo = trk.inputStereo && (availCh != 1);
        const int effCh = (availCh == 1) ? 0 : trk.inputChannel;
        monoInput_ = !effStereo;

        inputButton_.setInputState(effCh, effStereo, trk.armed);
        inputButton_.setTooltip(
            "Track " + juce::String(trackIndex_ + 1) + " Recording Source: " +
            (effStereo
                 ? ("Inputs " + juce::String(effCh + 1) + "+" + juce::String(effCh + 2) + " (Stereo)")
                 : ("Input " + juce::String(effCh + 1) + " (Mono)")) +
            " - click to choose a different source (does not arm the track)");

        const int mixIdx = pat->resolveMixTrack(trackIndex_);
        const bool isLinkedMix = (mixIdx != trackIndex_);
        const auto& mixTrk = pat->tracks[static_cast<std::size_t>(mixIdx)];

        if (!panSlider_.isMouseButtonDown())
            panSlider_.setValue(mixTrk.mix.pan, juce::dontSendNotification);
        panLabel_.setText(formatPan(mixTrk.mix.pan), juce::dontSendNotification);

        if (!fader_.isMouseButtonDown())
            fader_.setValue(mixTrk.mix.volume, juce::dontSendNotification);
        if (!volLabel_.isBeingEdited())
            volLabel_.setText(formatDb(mixTrk.mix.volume), juce::dontSendNotification);

        if (isLinkedMix)
        {
            const juce::Colour linkOutline = juce::Colour(0xff14b8a6).withAlpha(0.75f);
            const juce::Colour linkText = juce::Colour(0xff5eead4);
            volLabel_.setColour(juce::Label::outlineColourId, linkOutline);
            volLabel_.setColour(juce::Label::textColourId, linkText);
            panLabel_.setColour(juce::Label::outlineColourId, linkOutline);
            panLabel_.setColour(juce::Label::textColourId, linkText);
            const juce::String hostLabel = "Track " + juce::String(mixIdx + 1);
            fader_.setTooltip("Volume linked to " + hostLabel + " (shared instrument main channel)");
            volLabel_.setTooltip("Volume linked to " + hostLabel + " (click to type dB for " + hostLabel + ")");
            panSlider_.setTooltip("Pan linked to " + hostLabel + " (shared instrument main channel)");
            panLabel_.setTooltip("Pan linked to " + hostLabel + " (click to type pan for " + hostLabel + ")");
        }
        else
        {
            volLabel_.setColour(juce::Label::outlineColourId, Palette::tone(0xff32323c));
            volLabel_.setColour(juce::Label::textColourId, Palette::tone(0xffd8d8e4));
            panLabel_.setColour(juce::Label::outlineColourId, Palette::tone(0xff32323c));
            panLabel_.setColour(juce::Label::textColourId, Palette::tone(0xffd8d8e4));
            fader_.setTooltip("Track Volume (Double-click to reset to 0.0 dB; adjusts selected tracks relatively)");
            volLabel_.setTooltip("Track Volume (Click to type dB)");
            panSlider_.setTooltip("Track Pan (Drag left/right or up/down; double-click to center)");
            panLabel_.setTooltip("Track Pan (Click to type C, L50, R100, -50, +50)");
        }

        const bool hasFx = !trk.fxChain.empty();
        const bool allBypassed = hasFx && std::all_of(trk.fxChain.begin(), trk.fxChain.end(),
                                                      [](const PluginSlot& s) { return s.bypassed; });
        fxButton_.setButtonText(hasFx ? ("FX (" + juce::String(trk.fxChain.size()) + ")") : "FX");
        if (hasFx && !allBypassed)
        {
            fxButton_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff06b6d4).withAlpha(0.32f));
            fxButton_.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff22d3ee));
        }
        else if (allBypassed)
        {
            fxButton_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffb45309).withAlpha(0.45f));
            fxButton_.setColour(juce::TextButton::textColourOffId, juce::Colour(0xfffbbf24));
        }
        else
        {
            fxButton_.setColour(juce::TextButton::buttonColourId, Palette::surface.brighter(0.08f));
            fxButton_.setColour(juce::TextButton::textColourOffId, Palette::textDim);
        }
        const int chLat = owner_.song_.channelLatencySamples(owner_.patternId_, trackIndex_);
        const int chComp = owner_.song_.channelCompensationSamples(owner_.patternId_, trackIndex_);
        juce::String tip = "Track " + juce::String(trackIndex_ + 1) + " FX Chain (" +
                           juce::String(trk.fxChain.size()) + " plugins";
        if (chLat > 0 || chComp > 0)
            tip += ", Latency: " + juce::String(chLat) + " smp, PDC Comp: +" + juce::String(chComp) + " smp";
        tip += ") - Right-click to bypass";
        fxButton_.setTooltip(tip);

        const int outBus = (trk.outputBus >= 0 && trk.outputBus < static_cast<int>(pat->buses.size())) ? trk.outputBus : -1;
        outputBus_ = outBus;
        if (outBus >= 0)
        {
            const auto& bus = pat->buses[static_cast<std::size_t>(outBus)];
            const juce::String bName = bus.name.empty() ? ("Bus " + juce::String(outBus + 1))
                                                        : juce::String::fromUTF8(bus.name.c_str());
            outputButton_.setButtonText(bName);
            const juce::Colour bCol(bus.colorArgb != 0 ? bus.colorArgb : 0xff14b8a6);
            outputButton_.setColour(juce::TextButton::buttonColourId, bCol.withAlpha(0.28f));
            outputButton_.setColour(juce::TextButton::textColourOffId, Palette::text);
            outputButton_.setTooltip("Output routed to " + bName + " (click to change)");
        }
        else
        {
            outputButton_.setButtonText("Master");
            outputButton_.setColour(juce::TextButton::buttonColourId, Palette::surface.brighter(0.05f));
            outputButton_.setColour(juce::TextButton::textColourOffId, Palette::textDim);
            outputButton_.setTooltip("Output routed to Master (click to route to a Bus)");
        }
        repaint();
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        // The strip listens to its own events as well as nested children, so the same click can be delivered twice
        // (which would toggle a Cmd/Ctrl+click selection on and straight back off).
        if (e.eventTime == lastHandledMouseTime_)
            return;
        lastHandledMouseTime_ = e.eventTime;

        const bool isChildClick = (e.eventComponent != this);
        if (e.mods.isPopupMenu())
        {
            if (isChildClick && (e.eventComponent == &fxButton_ || e.eventComponent == &inserts_ ||
                                 inserts_.isParentOf(e.eventComponent)))
                return;

            // Preserve multi-selection when right-clicking an already-selected strip; otherwise select this strip
            if (owner_.selectedTracks_.count(trackIndex_) == 0)
            {
                owner_.selectedTracks_.clear();
                owner_.selectedTracks_.insert(trackIndex_);
                owner_.lastClickedTrack_ = trackIndex_;
                owner_.selectedTrack_ = trackIndex_;
                for (auto& s : owner_.strips_)
                    s->setSelected(owner_.selectedTracks_.count(s->trackIndex()) > 0);
                if (owner_.onTracksSelected)
                    owner_.onTracksSelected(owner_.selectedTracks_, trackIndex_);
                if (owner_.onTrackSelected)
                    owner_.onTrackSelected(trackIndex_);
            }

            const auto* pat = owner_.song_.findPattern(owner_.patternId_);
            if (pat == nullptr)
                return;

            const auto targets = owner_.targetTracksFor(trackIndex_);
            const bool multiSelected = targets.size() > 1;
            const int selCount = static_cast<int>(targets.size());
            const bool canAddBus = static_cast<int>(pat->buses.size()) < kMaxBuses;

            juce::PopupMenu m;
            m.addItem(1, multiSelected ? ("Add Bus for Selected Tracks (" + juce::String(selCount) + ")")
                                       : "Add Bus for Track",
                      canAddBus);

            juce::PopupMenu routeMenu;
            bool allMaster = !targets.empty();
            for (int ti : targets)
                if (ti >= 0 && ti < static_cast<int>(pat->tracks.size()) && pat->tracks[static_cast<std::size_t>(ti)].outputBus >= 0)
                    allMaster = false;
            routeMenu.addItem(100, "Master", true, allMaster);
            for (int b = 0; b < static_cast<int>(pat->buses.size()); ++b)
            {
                const auto& bus = pat->buses[static_cast<std::size_t>(b)];
                const juce::String bName = bus.name.empty() ? ("Bus " + juce::String(b + 1))
                                                            : juce::String::fromUTF8(bus.name.c_str());
                bool allThisBus = !targets.empty();
                for (int ti : targets)
                    if (ti >= 0 && ti < static_cast<int>(pat->tracks.size()) && pat->tracks[static_cast<std::size_t>(ti)].outputBus != b)
                        allThisBus = false;
                routeMenu.addItem(101 + b, bName, true, allThisBus);
            }
            m.addSubMenu(multiSelected ? ("Route " + juce::String(selCount) + " Tracks Output to")
                                       : "Route Output to",
                         routeMenu);

            m.addSeparator();
            m.addItem(2, "Open Track FX");
            m.addItem(3, "Rename Track...");

            m.showMenuAsync(
                juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(
                    juce::Rectangle<int>(e.getScreenX(), e.getScreenY(), 1, 1)),
                [this, targets](int res)
                {
                    if (res == 1 && owner_.onCreateBusForTracks)
                        owner_.onCreateBusForTracks(targets);
                    else if (res == 100 && owner_.onRouteTracksToBus)
                        owner_.onRouteTracksToBus(targets, -1);
                    else if (res >= 101 && res < 101 + kMaxBuses && owner_.onRouteTracksToBus)
                        owner_.onRouteTracksToBus(targets, res - 101);
                    else if (res == 2 && owner_.onTrackFxClicked)
                        owner_.onTrackFxClicked(trackIndex_);
                    else if (res == 3)
                    {
                        auto* aw = new juce::AlertWindow("Rename Track", "Enter new track name:",
                                                         juce::MessageBoxIconType::NoIcon);
                        aw->addTextEditor("name", trackName_, "Name:");
                        aw->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
                        aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
                        juce::Component::SafePointer<ChannelStrip> safeThis(this);
                        aw->enterModalState(true, juce::ModalCallbackFunction::create([safeThis, aw](int r) {
                            if (r == 1 && safeThis != nullptr)
                            {
                                const juce::String newName = aw->getTextEditorContents("name").trim();
                                if (newName.isNotEmpty())
                                {
                                    safeThis->owner_.song_.renamePatternTrack(
                                        safeThis->owner_.patternId_, safeThis->trackIndex_, newName.toStdString());
                                    safeThis->syncFromModel();
                                    if (safeThis->owner_.onTrackMixChanged)
                                        safeThis->owner_.onTrackMixChanged(safeThis->trackIndex_);
                                }
                            }
                            delete aw;
                        }), true);
                    }
                });
            return;
        }
        const bool hasMod = e.mods.isCommandDown() || e.mods.isCtrlDown() || e.mods.isShiftDown();
        if (isChildClick && !hasMod && owner_.selectedTracks_.count(trackIndex_) > 0)
            return;

        if (owner_.selectedBus_ >= 0)
            owner_.setSelectedBus(-1);

        if (e.mods.isCommandDown() || e.mods.isCtrlDown())
        {
            if (owner_.selectedTracks_.count(trackIndex_) > 0)
                owner_.selectedTracks_.erase(trackIndex_);
            else
                owner_.selectedTracks_.insert(trackIndex_);
            owner_.lastClickedTrack_ = trackIndex_;
        }
        else if (e.mods.isShiftDown() && owner_.lastClickedTrack_ >= 0)
        {
            const int lo = std::min(owner_.lastClickedTrack_, trackIndex_);
            const int hi = std::max(owner_.lastClickedTrack_, trackIndex_);
            owner_.selectedTracks_.clear();
            for (int i = lo; i <= hi; ++i)
                owner_.selectedTracks_.insert(i);
        }
        else
        {
            owner_.selectedTracks_.clear();
            owner_.selectedTracks_.insert(trackIndex_);
            owner_.lastClickedTrack_ = trackIndex_;
        }
        owner_.selectedTrack_ = trackIndex_;

        for (auto& s : owner_.strips_)
            s->setSelected(owner_.selectedTracks_.count(s->trackIndex()) > 0);

        if (owner_.onTracksSelected)
            owner_.onTracksSelected(owner_.selectedTracks_, trackIndex_);
        if (owner_.onTrackSelected)
            owner_.onTrackSelected(trackIndex_);
    }

    void paint(juce::Graphics& g) override
    {
        const auto b = getLocalBounds();
        g.setColour(selected_ ? Palette::surface.brighter(0.10f) : Palette::panelBackground);
        g.fillRect(b);
        const bool busHighlightMode = (owner_.selectedBus_ >= 0);
        const bool belongsToSelectedBus = busHighlightMode && (outputBus_ == owner_.selectedBus_);
        juce::Colour selectedBusCol(0xff14b8a6);
        if (belongsToSelectedBus)
        {
            if (const auto* pat = owner_.song_.findPattern(owner_.patternId_))
            {
                if (owner_.selectedBus_ < static_cast<int>(pat->buses.size()) &&
                    pat->buses[static_cast<std::size_t>(owner_.selectedBus_)].colorArgb != 0)
                    selectedBusCol = juce::Colour(pat->buses[static_cast<std::size_t>(owner_.selectedBus_)].colorArgb);
            }
        }

        if (selected_)
        {
            g.setColour(accent_.withAlpha(0.14f));
            g.fillRect(b);
        }
        if (belongsToSelectedBus)
        {
            g.setColour(selectedBusCol.withAlpha(0.16f));
            g.fillRect(b);
        }

        // Top color bar
        g.setColour(accent_);
        g.fillRect(0, 0, b.getWidth(), 4);

        // Right strip divider
        g.setColour(Palette::gridLine);
        g.drawVerticalLine(b.getWidth() - 1, 0.0f, static_cast<float>(b.getHeight()));

        if (belongsToSelectedBus)
        {
            g.setColour(selectedBusCol.withAlpha(0.95f));
            g.drawRect(b.reduced(0, 0), 2);
            g.fillRect(0, b.getHeight() - 3, b.getWidth(), 3);
        }
        else if (selected_)
        {
            g.setColour(accent_.withAlpha(0.85f));
            g.drawRect(b.reduced(0, 0), 2);
        }

        // Track number + name header
        g.setColour(Palette::text);
        g.setFont(Typography::small(true));
        g.drawText(juce::String(trackIndex_ + 1) + "  " + trackName_,
                   5, 6, b.getWidth() - 10, 16, juce::Justification::centredLeft, true);

        // Meter
        if (!meterRect_.isEmpty())
            drawVerticalStereoMeter(g, meterRect_, peakL_, peakR_, armed_, monoInput_);
    }

    void paintOverChildren(juce::Graphics& g) override
    {
        if (owner_.selectedBus_ >= 0 && outputBus_ != owner_.selectedBus_)
        {
            g.setColour(juce::Colours::black.withAlpha(0.32f));
            g.fillRect(getLocalBounds());
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(5, 4);
        area.removeFromTop(20); // color bar + title

        // FX button + inline console insert slots (plus MIDI instrument slot on MIDI tracks)
        fxButton_.setBounds(area.removeFromTop(18));
        area.removeFromTop(3);
        const int maxInsertH = std::max(21, area.getHeight() - 155);
        inserts_.setBounds(area.removeFromTop(inserts_.preferredHeight(maxInsertH)));
        area.removeFromTop(3);

        // M & S side by side
        auto msRow = area.removeFromTop(18);
        const int halfW = (msRow.getWidth() - 3) / 2;
        muteButton_.setBounds(msRow.removeFromLeft(halfW));
        msRow.removeFromLeft(3);
        soloButton_.setBounds(msRow);
        area.removeFromTop(3);

        // Arm & Input/Mono-Stereo selector row
        auto inRow = area.removeFromTop(18);
        armButton_.setBounds(inRow.removeFromLeft(19));
        inRow.removeFromLeft(3);
        inputButton_.setBounds(inRow);
        area.removeFromTop(2);

        // Output routing selector (Master / Bus)
        outputButton_.setBounds(area.removeFromTop(17));
        area.removeFromTop(3);

        // Pan rotary knob + editable readout
        auto panRow = area.removeFromTop(24);
        panSlider_.setBounds(panRow.removeFromLeft(24));
        panRow.removeFromLeft(4);
        panLabel_.setBounds(panRow.reduced(0, 2));
        area.removeFromTop(3);

        // Bottom dB readout
        volLabel_.setBounds(area.removeFromBottom(17));
        area.removeFromBottom(3);

        // Middle: Volume fader + vertical stereo meter
        const int meterW = 14;
        meterRect_ = area.removeFromRight(meterW).toFloat().reduced(0.0f, 2.0f);
        area.removeFromRight(4);
        fader_.setBounds(area);
    }

private:
    void showInputMenu()
    {
        const auto* pat = owner_.song_.findPattern(owner_.patternId_);
        if (pat == nullptr || trackIndex_ < 0 || trackIndex_ >= static_cast<int>(pat->tracks.size()))
            return;

        const auto& trk = pat->tracks[static_cast<std::size_t>(trackIndex_)];
        const juce::StringArray chNames = owner_.engine_.inputChannelNames();
        const juce::String devName = owner_.engine_.inputDeviceName();

        juce::PopupMenu m;
        DAWInputSources::populateMenu(m, chNames, trk.inputChannel, trk.inputStereo, devName,
                                      static_cast<bool>(owner_.onOpenAudioSettings));

        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&inputButton_),
                        [this](int res)
                        {
                            if (res == DAWInputSources::kAudioSettingsId)
                            {
                                if (owner_.onOpenAudioSettings)
                                    owner_.onOpenAudioSettings();
                                return;
                            }
                            int newCh = 0;
                            bool newStereo = true;
                            if (!DAWInputSources::decode(res, newCh, newStereo))
                                return;
                            if (owner_.song_.findPattern(owner_.patternId_) == nullptr)
                                return;

                            // Only change the source; never touch the arm state.
                            for (int idx : owner_.targetTracksFor(trackIndex_))
                            {
                                owner_.song_.setPatternTrackInput(owner_.patternId_, idx, newCh, newStereo);
                                if (owner_.onTrackMixChanged)
                                    owner_.onTrackMixChanged(idx);
                            }
                            owner_.refreshFromModel();
                        });
    }

    void showOutputMenu()
    {
        const auto* pat = owner_.song_.findPattern(owner_.patternId_);
        if (pat == nullptr || trackIndex_ < 0 || trackIndex_ >= static_cast<int>(pat->tracks.size()))
            return;

        const int curBus = pat->tracks[static_cast<std::size_t>(trackIndex_)].outputBus;
        juce::PopupMenu m;
        m.addItem(1, "Master", true, curBus < 0);
        if (!pat->buses.empty())
            m.addSeparator();
        for (int b = 0; b < static_cast<int>(pat->buses.size()); ++b)
        {
            const auto& bus = pat->buses[static_cast<std::size_t>(b)];
            const juce::String bName = bus.name.empty() ? ("Bus " + juce::String(b + 1))
                                                        : juce::String::fromUTF8(bus.name.c_str());
            m.addItem(100 + b, bName, true, curBus == b);
        }
        if (static_cast<int>(pat->buses.size()) < kMaxBuses)
        {
            m.addSeparator();
            m.addItem(999, "+ New Bus & Route Here");
        }

        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&outputButton_),
                        [this](int res)
                        {
                            if (res == 0)
                                return;
                            int targetBus = -1;
                            if (res == 999)
                            {
                                if (owner_.onAddBus)
                                    owner_.onAddBus();
                                const auto* pNow = owner_.song_.findPattern(owner_.patternId_);
                                if (pNow == nullptr || pNow->buses.empty())
                                    return;
                                targetBus = static_cast<int>(pNow->buses.size()) - 1;
                            }
                            else if (res >= 100)
                            {
                                targetBus = res - 100;
                            }
                            for (int idx : owner_.targetTracksFor(trackIndex_))
                            {
                                if (owner_.onTrackOutputBusChanged)
                                    owner_.onTrackOutputBusChanged(idx, targetBus);
                            }
                            owner_.refreshFromModel();
                        });
    }

    MixerPanel& owner_;
    int trackIndex_ = 0;
    int outputBus_ = -1;
    bool selected_ = false;
    bool armed_ = false;
    bool monoInput_ = false;
    juce::Colour accent_{Palette::accent};
    juce::String trackName_;

    MixerFxButton fxButton_;
    InsertRackView inserts_;
    DAWMuteButton muteButton_;
    DAWSoloButton soloButton_;
    DAWArmButton armButton_;
    DAWInputButton inputButton_;
    juce::TextButton outputButton_;
    juce::Slider panSlider_;
    juce::Label panLabel_;
    DAWVolumeSlider fader_{juce::Slider::LinearVertical, juce::Slider::NoTextBox};
    juce::Label volLabel_;
    std::unordered_map<int, float> dragStartVols_;
    float dragAnchorVol_ = 1.0f;
    std::unordered_map<int, float> dragStartPans_;
    float dragAnchorPan_ = 0.0f;
    juce::Time lastHandledMouseTime_;

    juce::Rectangle<float> meterRect_;
    float peakL_ = 0.0f;
    float peakR_ = 0.0f;
};

// ============================================================================
// Submix / Group Bus Channel Strip
// ============================================================================
class MixerPanel::BusStrip final : public juce::Component
{
public:
    BusStrip(MixerPanel& owner, int busIndex)
        : owner_(owner), busIndex_(busIndex),
          inserts_(owner, PluginHost::TargetKind::Bus, busIndex)
    {
        nameLabel_.setFont(Typography::small(true));
        nameLabel_.setColour(juce::Label::textColourId, Palette::text);
        nameLabel_.setColour(juce::Label::backgroundWhenEditingColourId, Palette::tone(0xff101015));
        nameLabel_.setColour(juce::Label::textWhenEditingColourId, Palette::ink());
        nameLabel_.setJustificationType(juce::Justification::centredLeft);
        nameLabel_.setEditable(false, true, false);
        nameLabel_.setTooltip("Double-click to rename Bus; right-click strip for options");
        nameLabel_.onTextChange = [this]()
        {
            const auto text = nameLabel_.getText().trim();
            if (text.isNotEmpty())
            {
                owner_.song_.renameBus(owner_.patternId_, busIndex_, text.toStdString());
                if (owner_.onBusMixChanged)
                    owner_.onBusMixChanged(busIndex_);
                owner_.refreshFromModel();
            }
        };
        addAndMakeVisible(nameLabel_);

        fxButton_.setButtonText("FX");
        fxButton_.onClick = [this]()
        {
            if (owner_.onBusFxClicked)
                owner_.onBusFxClicked(busIndex_);
        };
        fxButton_.onBypassToggle = [this]()
        {
            if (owner_.onBusFxBypass)
                owner_.onBusFxBypass(busIndex_);
        };
        addAndMakeVisible(fxButton_);
        addAndMakeVisible(inserts_);

        muteButton_.setTooltip("Mute Bus");
        muteButton_.onClick = [this]()
        {
            owner_.song_.setBusMuted(owner_.patternId_, busIndex_, muteButton_.getToggleState());
            if (owner_.onBusMixChanged)
                owner_.onBusMixChanged(busIndex_);
            owner_.refreshFromModel();
        };
        addAndMakeVisible(muteButton_);

        soloButton_.setTooltip("Solo Bus (hears all tracks routed to this bus)");
        soloButton_.onClick = [this]()
        {
            owner_.song_.setBusSolo(owner_.patternId_, busIndex_, soloButton_.getToggleState());
            if (owner_.onBusMixChanged)
                owner_.onBusMixChanged(busIndex_);
            owner_.refreshFromModel();
        };
        addAndMakeVisible(soloButton_);

        panSlider_.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        panSlider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        panSlider_.setRange(-1.0, 1.0, 0.01);
        panSlider_.setDoubleClickReturnValue(true, 0.0);
        panSlider_.setScrollWheelEnabled(false);
        panSlider_.setTooltip("Bus Pan (double-click to center)");
        panSlider_.onValueChange = [this]()
        {
            const float pan = static_cast<float>(panSlider_.getValue());
            if (const auto* pat = owner_.song_.findPattern(owner_.patternId_))
            {
                if (busIndex_ >= 0 && busIndex_ < static_cast<int>(pat->buses.size()))
                {
                    owner_.song_.setBusMix(owner_.patternId_, busIndex_,
                                           pat->buses[static_cast<std::size_t>(busIndex_)].mix.volume, pan);
                    if (owner_.onBusMixChanged)
                        owner_.onBusMixChanged(busIndex_);
                }
            }
            panLabel_.setText(formatPan(pan), juce::dontSendNotification);
        };
        addAndMakeVisible(panSlider_);

        panLabel_.setFont(Typography::bold(9.5f));
        panLabel_.setBorderSize(juce::BorderSize<int>(1, 2, 1, 2));
        panLabel_.setColour(juce::Label::backgroundColourId, Palette::tone(0xff16161b));
        panLabel_.setColour(juce::Label::outlineColourId, Palette::tone(0xff32323c));
        panLabel_.setColour(juce::Label::textColourId, Palette::tone(0xffd8d8e4));
        panLabel_.setJustificationType(juce::Justification::centred);
        panLabel_.setEditable(true, true, false);
        panLabel_.setMouseCursor(juce::MouseCursor::IBeamCursor);
        panLabel_.setTooltip("Click to type bus pan (e.g. L50, C, R50, -0.5, 0.5)");
        panLabel_.onEditorShow = [this]()
        {
            if (auto* ed = panLabel_.getCurrentTextEditor())
                ed->selectAll();
        };
        panLabel_.onTextChange = [this]()
        {
            const juce::String t = panLabel_.getText().trim().toUpperCase();
            float pan = static_cast<float>(panSlider_.getValue());
            if (t == "C" || t == "CENTER" || t == "0")
                pan = 0.0f;
            else if (t.startsWith("L"))
                pan = -std::clamp(t.substring(1).getFloatValue() / 100.0f, 0.0f, 1.0f);
            else if (t.startsWith("R"))
                pan = std::clamp(t.substring(1).getFloatValue() / 100.0f, 0.0f, 1.0f);
            else
            {
                const float v = t.getFloatValue();
                pan = (std::abs(v) > 1.0f) ? std::clamp(v / 100.0f, -1.0f, 1.0f) : std::clamp(v, -1.0f, 1.0f);
            }
            panSlider_.setValue(pan, juce::sendNotificationSync);
        };
        addAndMakeVisible(panLabel_);

        fader_.setSliderStyle(juce::Slider::LinearVertical);
        fader_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        fader_.setRange(0.0, 2.0, 0.01);
        fader_.setDoubleClickReturnValue(true, 1.0);
        fader_.setScrollWheelEnabled(false);
        fader_.setTooltip("Bus Volume (double-click to reset to 0.0 dB)");
        fader_.onValueChange = [this]()
        {
            const float vol = static_cast<float>(fader_.getValue());
            if (const auto* pat = owner_.song_.findPattern(owner_.patternId_))
            {
                if (busIndex_ >= 0 && busIndex_ < static_cast<int>(pat->buses.size()))
                {
                    owner_.song_.setBusMix(owner_.patternId_, busIndex_,
                                           vol, pat->buses[static_cast<std::size_t>(busIndex_)].mix.pan);
                    if (owner_.onBusMixChanged)
                        owner_.onBusMixChanged(busIndex_);
                }
            }
            volLabel_.setText(formatDb(vol), juce::dontSendNotification);
        };
        addAndMakeVisible(fader_);

        volLabel_.setFont(Typography::bold(9.5f));
        volLabel_.setBorderSize(juce::BorderSize<int>(1, 2, 1, 2));
        volLabel_.setColour(juce::Label::backgroundColourId, Palette::tone(0xff16161b));
        volLabel_.setColour(juce::Label::outlineColourId, Palette::tone(0xff32323c));
        volLabel_.setColour(juce::Label::textColourId, Palette::tone(0xffd8d8e4));
        volLabel_.setJustificationType(juce::Justification::centred);
        volLabel_.setEditable(true, true, false);
        volLabel_.setMouseCursor(juce::MouseCursor::IBeamCursor);
        volLabel_.setTooltip("Click to type bus volume in dB (e.g. -6.0, 0, +3)");
        volLabel_.onEditorShow = [this]()
        {
            if (auto* ed = volLabel_.getCurrentTextEditor())
                ed->selectAll();
        };
        volLabel_.onTextChange = [this]()
        {
            const juce::String t = volLabel_.getText().trim().toLowerCase();
            float gain = 1.0f;
            if (t.contains("inf") || t == "mute")
                gain = 0.0f;
            else
            {
                const float db = t.replace("db", "").trim().getFloatValue();
                gain = std::clamp(std::pow(10.0f, db / 20.0f), 0.0f, 2.0f);
            }
            fader_.setValue(gain, juce::sendNotificationSync);
        };
        addAndMakeVisible(volLabel_);

        syncFromModel();
        addMouseListener(this, true);
    }

    int busIndex() const noexcept { return busIndex_; }
    void setSelected(bool sel)
    {
        if (selected_ != sel)
        {
            selected_ = sel;
            repaint();
        }
    }

    void setMeterLevels(float l, float r)
    {
        float nextL = std::max(l, peakL_ * 0.82f);
        float nextR = std::max(r, peakR_ * 0.82f);
        if (nextL < 0.001f) nextL = 0.0f;
        if (nextR < 0.001f) nextR = 0.0f;
        if (std::abs(nextL - peakL_) > 1e-5f || std::abs(nextR - peakR_) > 1e-5f)
        {
            peakL_ = nextL;
            peakR_ = nextR;
            repaint(meterRect_.toNearestInt().expanded(1));
        }
    }

    void syncFromModel()
    {
        const auto* pat = owner_.song_.findPattern(owner_.patternId_);
        if (pat == nullptr || busIndex_ < 0 || busIndex_ >= static_cast<int>(pat->buses.size()))
            return;
        const auto& bus = pat->buses[static_cast<std::size_t>(busIndex_)];
        accent_ = juce::Colour(bus.colorArgb != 0 ? bus.colorArgb : 0xff14b8a6);
        const juce::String bName = bus.name.empty() ? ("Bus " + juce::String(busIndex_ + 1))
                                                    : juce::String::fromUTF8(bus.name.c_str());
        if (!nameLabel_.isBeingEdited())
            nameLabel_.setText(bName, juce::dontSendNotification);

        muteButton_.setToggleState(bus.muted, juce::dontSendNotification);
        soloButton_.setToggleState(bus.solo, juce::dontSendNotification);

        if (!panSlider_.isMouseButtonDown())
            panSlider_.setValue(bus.mix.pan, juce::dontSendNotification);
        panLabel_.setText(formatPan(bus.mix.pan), juce::dontSendNotification);

        if (!fader_.isMouseButtonDown())
            fader_.setValue(bus.mix.volume, juce::dontSendNotification);
        volLabel_.setText(formatDb(bus.mix.volume), juce::dontSendNotification);

        const bool hasFx = !bus.fxChain.empty();
        const bool allBypassed = hasFx && std::all_of(bus.fxChain.begin(), bus.fxChain.end(),
                                                      [](const PluginSlot& s) { return s.bypassed; });
        fxButton_.setButtonText(hasFx ? ("FX (" + juce::String(bus.fxChain.size()) + ")") : "FX");
        if (hasFx && !allBypassed)
        {
            fxButton_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff14b8a6).withAlpha(0.36f));
            fxButton_.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff2dd4bf));
        }
        else if (allBypassed)
        {
            fxButton_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffb45309).withAlpha(0.45f));
            fxButton_.setColour(juce::TextButton::textColourOffId, juce::Colour(0xfffbbf24));
        }
        else
        {
            fxButton_.setColour(juce::TextButton::buttonColourId, Palette::surface.brighter(0.08f));
            fxButton_.setColour(juce::TextButton::textColourOffId, Palette::textDim);
        }
        fxButton_.setTooltip("Bus FX Chain (" + juce::String(bus.fxChain.size()) + " plugins) - Right-click to bypass");
        repaint();
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.eventTime == lastHandledMouseTime_)
            return;
        lastHandledMouseTime_ = e.eventTime;

        owner_.setSelectedBus(busIndex_);

        const bool isChildClick = (e.eventComponent != this);
        if (e.mods.isPopupMenu() &&
            (!isChildClick || (e.eventComponent != &fxButton_ && e.eventComponent != &inserts_ &&
                               !inserts_.isParentOf(e.eventComponent))))
        {
            juce::PopupMenu m;
            m.addItem(1, "Rename Bus");
            m.addItem(2, "Open Bus FX");
            m.addSeparator();
            m.addItem(3, "Delete Bus");
            m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(
                                juce::Rectangle<int>(e.getScreenX(), e.getScreenY(), 1, 1)),
                            [this](int res)
                            {
                                if (res == 1)
                                    nameLabel_.showEditor();
                                else if (res == 2 && owner_.onBusFxClicked)
                                    owner_.onBusFxClicked(busIndex_);
                                else if (res == 3 && owner_.onDeleteBus)
                                    owner_.onDeleteBus(busIndex_);
                            });
        }
    }

    void paint(juce::Graphics& g) override
    {
        const auto b = getLocalBounds();
        g.setColour(selected_ ? Palette::tone(0xff263238) : Palette::tone(0xff20262a));
        g.fillRect(b);
        if (selected_)
        {
            g.setColour(accent_.withAlpha(0.18f));
            g.fillRect(b);
        }

        // Bus accent bar
        g.setColour(accent_);
        g.fillRect(0, 0, b.getWidth(), 4);

        // Subtle left divider on first bus strip
        if (busIndex_ == 0)
        {
            g.setColour(accent_.withAlpha(0.55f));
            g.drawVerticalLine(0, 0.0f, static_cast<float>(b.getHeight()));
        }

        // Right strip divider
        g.setColour(Palette::gridLine);
        g.drawVerticalLine(b.getWidth() - 1, 0.0f, static_cast<float>(b.getHeight()));

        if (selected_)
        {
            g.setColour(accent_.withAlpha(0.95f));
            g.drawRect(b.reduced(0, 0), 2);
            g.fillRect(0, b.getHeight() - 3, b.getWidth(), 3);
        }

        // "BUS" pill tag
        g.setColour(accent_.withAlpha(0.24f));
        g.fillRoundedRectangle(5.0f, 24.0f, static_cast<float>(b.getWidth() - 10), 14.0f, 3.0f);
        g.setColour(accent_);
        g.setFont(Typography::micro(true));
        g.drawText("BUS " + juce::String(busIndex_ + 1) + " -> MST",
                   5, 24, b.getWidth() - 10, 14, juce::Justification::centred, false);

        if (!meterRect_.isEmpty())
            drawVerticalStereoMeter(g, meterRect_, peakL_, peakR_);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(5, 4);
        nameLabel_.setBounds(area.removeFromTop(18).withTrimmedTop(2));
        area.removeFromTop(18); // BUS pill

        fxButton_.setBounds(area.removeFromTop(18));
        area.removeFromTop(3);
        const int maxInsertH = std::max(21, area.getHeight() - 125);
        inserts_.setBounds(area.removeFromTop(inserts_.preferredHeight(maxInsertH)));
        area.removeFromTop(3);

        auto msRow = area.removeFromTop(18);
        const int halfW = (msRow.getWidth() - 3) / 2;
        muteButton_.setBounds(msRow.removeFromLeft(halfW));
        msRow.removeFromLeft(3);
        soloButton_.setBounds(msRow);
        area.removeFromTop(4);

        auto panRow = area.removeFromTop(24);
        panSlider_.setBounds(panRow.removeFromLeft(24));
        panRow.removeFromLeft(4);
        panLabel_.setBounds(panRow.reduced(0, 2));
        area.removeFromTop(3);

        volLabel_.setBounds(area.removeFromBottom(17));
        area.removeFromBottom(3);

        const int meterW = 14;
        meterRect_ = area.removeFromRight(meterW).toFloat().reduced(0.0f, 2.0f);
        area.removeFromRight(4);
        fader_.setBounds(area);
    }

private:
    MixerPanel& owner_;
    int busIndex_ = 0;
    bool selected_ = false;
    juce::Time lastHandledMouseTime_;
    juce::Colour accent_{0xff14b8a6};
    juce::Label nameLabel_;
    MixerFxButton fxButton_;
    InsertRackView inserts_;
    DAWMuteButton muteButton_;
    DAWSoloButton soloButton_;
    juce::Slider panSlider_;
    juce::Label panLabel_;
    DAWVolumeSlider fader_{juce::Slider::LinearVertical, juce::Slider::NoTextBox};
    juce::Label volLabel_;
    juce::Rectangle<float> meterRect_;
    float peakL_ = 0.0f;
    float peakR_ = 0.0f;
};

// ============================================================================
// Pinned Master Channel Strip
// ============================================================================
class MixerPanel::MasterStrip final : public juce::Component
{
public:
    explicit MasterStrip(MixerPanel& owner)
        : owner_(owner), inserts_(owner, PluginHost::TargetKind::Master, 0)
    {
        fxButton_.setButtonText("FX");
        fxButton_.onClick = [this]()
        {
            if (owner_.onMasterFxClicked)
                owner_.onMasterFxClicked();
        };
        fxButton_.onBypassToggle = [this]()
        {
            if (owner_.onMasterFxBypass)
                owner_.onMasterFxBypass();
        };
        addAndMakeVisible(fxButton_);
        addAndMakeVisible(inserts_);

        muteAllButton_.setTooltip("Mute / Unmute All Tracks");
        muteAllButton_.onClick = [this]()
        {
            if (owner_.onMuteAll)
                owner_.onMuteAll(muteAllButton_.getToggleState());
        };
        addAndMakeVisible(muteAllButton_);

        soloAllButton_.setTooltip("Solo / Unsolo All Tracks");
        soloAllButton_.onClick = [this]()
        {
            if (owner_.onSoloAll)
                owner_.onSoloAll(soloAllButton_.getToggleState());
        };
        addAndMakeVisible(soloAllButton_);

        fader_.setSliderStyle(juce::Slider::LinearVertical);
        fader_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        fader_.setRange(0.0, 2.0, 0.01);
        fader_.setDoubleClickReturnValue(true, 1.0);
        fader_.setScrollWheelEnabled(false);
        fader_.setTooltip("Master Volume (Double-click to reset to 0.0 dB)");
        fader_.onValueChange = [this]()
        {
            const float vol = static_cast<float>(fader_.getValue());
            owner_.song_.setMasterVolume(vol);
            owner_.engine_.sequencer().setMasterVolume(vol);
            volLabel_.setText(formatDb(vol), juce::dontSendNotification);
            if (owner_.onMasterMixChanged)
                owner_.onMasterMixChanged();
        };
        addAndMakeVisible(fader_);

        volLabel_.setFont(Typography::bold(9.5f));
        volLabel_.setBorderSize(juce::BorderSize<int>(1, 2, 1, 2));
        volLabel_.setColour(juce::Label::backgroundColourId, Palette::tone(0xff16161b));
        volLabel_.setColour(juce::Label::outlineColourId, Palette::tone(0xff32323c));
        volLabel_.setColour(juce::Label::textColourId, Palette::tone(0xffd8d8e4));
        volLabel_.setJustificationType(juce::Justification::centred);
        volLabel_.setEditable(true, true, false);
        volLabel_.setTooltip("Master Volume (Click to type dB)");
        volLabel_.onTextChange = [this]()
        {
            const float vol = parseDbText(volLabel_.getText(), owner_.song_.masterVolume());
            owner_.song_.setMasterVolume(vol);
            owner_.engine_.sequencer().setMasterVolume(vol);
            fader_.setValue(vol, juce::dontSendNotification);
            volLabel_.setText(formatDb(vol), juce::dontSendNotification);
            if (owner_.onMasterMixChanged)
                owner_.onMasterMixChanged();
        };
        addAndMakeVisible(volLabel_);

        syncFromModel();
    }

    void setMeterLevels(float l, float r, bool clipped)
    {
        float nextL = std::max(l, peakL_ * 0.82f);
        float nextR = std::max(r, peakR_ * 0.82f);
        if (nextL < 0.001f) nextL = 0.0f;
        if (nextR < 0.001f) nextR = 0.0f;
        const bool nextClip = clipped;
        const float nextLufs = owner_.engine_.sequencer().outputLevels().lufs;
        if (std::abs(nextL - peakL_) > 1e-5f || std::abs(nextR - peakR_) > 1e-5f ||
            std::abs(nextLufs - lufs_) > 0.15f || nextClip != clipped_)
        {
            peakL_ = nextL;
            peakR_ = nextR;
            lufs_ = nextLufs;
            clipped_ = nextClip;
            repaint();
        }
    }

    void syncFromModel()
    {
        const auto* pat = owner_.song_.findPattern(owner_.patternId_);
        const bool hasFx = (pat != nullptr && !pat->masterFxChain.empty());
        const bool allBypassed = hasFx && std::all_of(pat->masterFxChain.begin(), pat->masterFxChain.end(),
                                                      [](const PluginSlot& s) { return s.bypassed; });
        fxButton_.setButtonText(hasFx ? ("FX (" + juce::String(pat->masterFxChain.size()) + ")") : "FX");
        if (hasFx && !allBypassed)
        {
            fxButton_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff06b6d4).withAlpha(0.32f));
            fxButton_.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff22d3ee));
        }
        else if (allBypassed)
        {
            fxButton_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffb45309).withAlpha(0.45f));
            fxButton_.setColour(juce::TextButton::textColourOffId, juce::Colour(0xfffbbf24));
        }
        else
        {
            fxButton_.setColour(juce::TextButton::buttonColourId, Palette::surface.brighter(0.08f));
            fxButton_.setColour(juce::TextButton::textColourOffId, Palette::textDim);
        }
        const int projLat = owner_.song_.totalProjectLatencySamples(owner_.patternId_);
        fxButton_.setTooltip("Master Bus FX Chain (" +
                             juce::String(pat != nullptr ? pat->masterFxChain.size() : 0) +
                             " plugins, Project PDC: " + juce::String(projLat) + " smp) - Right-click to bypass");

        bool allMuted = false;
        bool allSoloed = false;
        if (pat != nullptr && !pat->tracks.empty())
        {
            allMuted = std::all_of(pat->tracks.begin(), pat->tracks.end(), [](const PatternTrack& t) { return t.muted; });
            allSoloed = std::all_of(pat->tracks.begin(), pat->tracks.end(), [](const PatternTrack& t) { return t.solo; });
        }
        muteAllButton_.setToggleState(allMuted, juce::dontSendNotification);
        soloAllButton_.setToggleState(allSoloed, juce::dontSendNotification);

        if (!fader_.isMouseButtonDown())
            fader_.setValue(owner_.song_.masterVolume(), juce::dontSendNotification);
        if (!volLabel_.isBeingEdited())
            volLabel_.setText(formatDb(owner_.song_.masterVolume()), juce::dontSendNotification);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (clipRect_.toNearestInt().contains(e.getPosition()))
        {
            owner_.engine_.sequencer().resetClipped();
            clipped_ = false;
            repaint();
        }
    }

    void paint(juce::Graphics& g) override
    {
        const auto b = getLocalBounds();
        g.setColour(Palette::tone(0xff272329));
        g.fillRect(b);

        // Coral/red Master accent bar
        g.setColour(juce::Colour(0xffef4444));
        g.fillRect(0, 0, b.getWidth(), 4);

        // Left divider separating Master from tracks
        g.setColour(Palette::tone(0xff52525b));
        g.drawVerticalLine(0, 0.0f, static_cast<float>(b.getHeight()));

        g.setColour(Palette::tone(0xfff4f4f8));
        g.setFont(Typography::bold(11.0f));
        g.drawText("MASTER", 6, 6, b.getWidth() - 12, 16, juce::Justification::centred, false);

        // CLIP pill
        if (!clipRect_.isEmpty())
        {
            if (clipped_)
            {
                g.setColour(juce::Colour(0xffef4444));
                g.fillRoundedRectangle(clipRect_, 2.0f);
                g.setColour(Palette::onColour(juce::Colour(0xffef4444)));
            }
            else
            {
                g.setColour(Palette::tone(0xff18181d));
                g.fillRoundedRectangle(clipRect_, 2.0f);
                g.setColour(Palette::tone(0xff32323c));
                g.drawRoundedRectangle(clipRect_, 2.0f, 0.8f);
                g.setColour(Palette::tone(0xff52525e));
            }
            g.setFont(Typography::micro(true));
            g.drawText("CLIP", clipRect_.toNearestInt(), juce::Justification::centred, false);
        }

        // Momentary LUFS loudness readout (streaming/podcast target reference)
        if (!lufsRect_.isEmpty())
        {
            g.setColour(Palette::tone(0xff141418));
            g.fillRoundedRectangle(lufsRect_, 2.0f);
            g.setColour(Palette::tone(0xff2d2d36));
            g.drawRoundedRectangle(lufsRect_, 2.0f, 0.8f);

            const bool silent = (lufs_ <= -69.0f);
            const juce::Colour txtCol = silent
                                            ? Palette::textDim.withAlpha(0.6f)
                                            : (lufs_ > -9.0f ? juce::Colour(0xffef4444)
                                                             : (lufs_ > -13.5f ? juce::Colour(0xfff59e0b)
                                                                               : juce::Colour(0xff34d399)));
            g.setColour(txtCol);
            g.setFont(Typography::micro(true));
            const juce::String txt = silent ? "--.- LUFS" : (juce::String(lufs_, 1) + " LUFS");
            g.drawText(txt, lufsRect_.toNearestInt(), juce::Justification::centred, false);
        }

        if (!meterRect_.isEmpty())
            drawVerticalStereoMeter(g, meterRect_, peakL_, peakR_);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(6, 4);
        area.removeFromTop(20);

        fxButton_.setBounds(area.removeFromTop(18));
        area.removeFromTop(3);
        const int maxInsertH = std::max(21, area.getHeight() - 115);
        inserts_.setBounds(area.removeFromTop(inserts_.preferredHeight(maxInsertH)));
        area.removeFromTop(4);

        auto msRow = area.removeFromTop(19);
        const int halfW = (msRow.getWidth() - 3) / 2;
        muteAllButton_.setBounds(msRow.removeFromLeft(halfW));
        msRow.removeFromLeft(3);
        soloAllButton_.setBounds(msRow);
        area.removeFromTop(4);

        clipRect_ = area.removeFromTop(14).toFloat();
        area.removeFromTop(3);
        lufsRect_ = area.removeFromTop(14).toFloat();
        area.removeFromTop(4);

        volLabel_.setBounds(area.removeFromBottom(17));
        area.removeFromBottom(3);

        const int meterW = 18;
        meterRect_ = area.removeFromRight(meterW).toFloat().reduced(0.0f, 2.0f);
        area.removeFromRight(4);
        fader_.setBounds(area);
    }

private:
    MixerPanel& owner_;
    MixerFxButton fxButton_;
    InsertRackView inserts_;
    DAWMuteButton muteAllButton_;
    DAWSoloButton soloAllButton_;
    DAWVolumeSlider fader_{juce::Slider::LinearVertical, juce::Slider::NoTextBox};
    juce::Label volLabel_;

    juce::Rectangle<float> clipRect_;
    juce::Rectangle<float> lufsRect_;
    juce::Rectangle<float> meterRect_;
    float peakL_ = 0.0f;
    float peakR_ = 0.0f;
    float lufs_ = -70.0f;
    bool clipped_ = false;
};

// ============================================================================
// MixerPanel
// ============================================================================
MixerPanel::MixerPanel(Song& song, AudioEngine& engine, PatternId patternId)
    : song_(song), engine_(engine), patternId_(patternId)
{
    stripViewport_.setViewedComponent(&stripContainer_, false);
    stripViewport_.setScrollBarsShown(false, true, false, true);
    addAndMakeVisible(stripViewport_);

    addBusButton_.setTooltip("Add a new Bus channel (Group / Submix Bus)");
    addBusButton_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff14b8a6).withAlpha(0.22f));
    addBusButton_.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff2dd4bf));
    addBusButton_.onClick = [this]()
    {
        if (onAddBus)
            onAddBus();
    };

    masterStrip_ = std::make_unique<MasterStrip>(*this);
    addAndMakeVisible(masterStrip_.get());

    rebuildStrips();
    startTimerHz(30);
}

MixerPanel::~MixerPanel()
{
    stopTimer();
}

void MixerPanel::setPattern(PatternId patternId)
{
    patternId_ = patternId;
    selectedTracks_.clear();
    selectedTrack_ = -1;
    selectedBus_ = -1;
    lastClickedTrack_ = -1;
    rebuildStrips();
}

void MixerPanel::refreshFromModel()
{
    const auto* pat = song_.findPattern(patternId_);
    const int numTracks = (pat != nullptr) ? static_cast<int>(pat->tracks.size()) : 0;
    const int numBuses = (pat != nullptr) ? static_cast<int>(pat->buses.size()) : 0;

    if (numTracks != static_cast<int>(strips_.size()) || numBuses != static_cast<int>(busStrips_.size()))
    {
        rebuildStrips();
        return;
    }

    for (auto& s : strips_)
    {
        s->setSelected(selectedTracks_.count(s->trackIndex()) > 0);
        s->syncFromModel();
        s->resized();
    }
    for (auto& b : busStrips_)
    {
        b->syncFromModel();
        b->resized();
    }
    if (masterStrip_ != nullptr)
    {
        masterStrip_->syncFromModel();
        masterStrip_->resized();
    }
}

std::vector<int> MixerPanel::targetTracksFor(int primaryTrack) const
{
    const auto* pat = song_.findPattern(patternId_);
    const int numTracks = pat != nullptr ? static_cast<int>(pat->tracks.size()) : 0;
    if (selectedTracks_.size() > 1 && selectedTracks_.count(primaryTrack) > 0)
    {
        std::vector<int> result;
        result.reserve(selectedTracks_.size());
        for (int idx : selectedTracks_)
            if (idx >= 0 && idx < numTracks)
                result.push_back(idx);
        if (!result.empty())
            return result;
    }
    if (primaryTrack >= 0 && primaryTrack < numTracks)
        return {primaryTrack};
    return {};
}

void MixerPanel::setSelectedTrack(int trackIndex)
{
    std::unordered_set<int> sel;
    if (trackIndex >= 0)
        sel.insert(trackIndex);
    setSelectedTracks(sel, trackIndex);
}

void MixerPanel::setSelectedTracks(const std::unordered_set<int>& tracks, int primaryTrack)
{
    const bool selectionChanged = (selectedTracks_ != tracks);
    selectedTracks_ = tracks;
    if (primaryTrack >= 0)
    {
        selectedTrack_ = primaryTrack;
        if (selectionChanged || lastClickedTrack_ < 0 || selectedTracks_.count(lastClickedTrack_) == 0)
            lastClickedTrack_ = primaryTrack;
    }
    else if (!selectedTracks_.empty())
    {
        selectedTrack_ = *selectedTracks_.begin();
        if (selectionChanged || lastClickedTrack_ < 0 || selectedTracks_.count(lastClickedTrack_) == 0)
            lastClickedTrack_ = selectedTrack_;
    }
    else
    {
        selectedTrack_ = -1;
        lastClickedTrack_ = -1;
    }

    for (auto& s : strips_)
        s->setSelected(selectedTracks_.count(s->trackIndex()) > 0);

    if (selectedTrack_ >= 0 && selectedTrack_ < static_cast<int>(strips_.size()))
    {
        const int xL = selectedTrack_ * kStripWidth;
        const int xR = xL + kStripWidth;
        const int curX = stripViewport_.getViewPositionX();
        const int visW = stripViewport_.getViewWidth();
        if (xL < curX)
            stripViewport_.setViewPosition(xL, 0);
        else if (xR > curX + visW)
            stripViewport_.setViewPosition(std::max(0, xR - visW), 0);
    }
}

void MixerPanel::setSelectedBus(int busIndex)
{
    if (busIndex < 0 || busIndex >= static_cast<int>(busStrips_.size()))
        busIndex = -1;

    selectedBus_ = busIndex;
    for (auto& b : busStrips_)
        b->setSelected(b->busIndex() == selectedBus_);
    for (auto& s : strips_)
        s->repaint();

    if (selectedBus_ >= 0)
    {
        const int xL = static_cast<int>(strips_.size()) * kStripWidth + selectedBus_ * kBusStripWidth;
        const int xR = xL + kBusStripWidth;
        const int curX = stripViewport_.getViewPositionX();
        const int visW = stripViewport_.getViewWidth();
        if (xL < curX)
            stripViewport_.setViewPosition(xL, 0);
        else if (xR > curX + visW)
            stripViewport_.setViewPosition(std::max(0, xR - visW), 0);
    }
}

void MixerPanel::setMasterMeterLevels(float l, float r, bool clipped)
{
    if (masterStrip_ != nullptr && isVisible())
        masterStrip_->setMeterLevels(l, r, clipped);
}

void MixerPanel::rebuildStrips()
{
    strips_.clear();
    busStrips_.clear();
    stripContainer_.removeAllChildren();

    const auto* pat = song_.findPattern(patternId_);
    const int numTracks = (pat != nullptr) ? static_cast<int>(pat->tracks.size()) : 0;
    const int numBuses = (pat != nullptr) ? static_cast<int>(pat->buses.size()) : 0;

    for (int i = 0; i < numTracks; ++i)
    {
        auto strip = std::make_unique<ChannelStrip>(*this, i);
        strip->setSelected(selectedTracks_.count(i) > 0 || (selectedTracks_.empty() && i == selectedTrack_));
        stripContainer_.addAndMakeVisible(strip.get());
        strips_.push_back(std::move(strip));
    }

    if (selectedBus_ >= numBuses)
        selectedBus_ = -1;

    for (int b = 0; b < numBuses; ++b)
    {
        auto bStrip = std::make_unique<BusStrip>(*this, b);
        bStrip->setSelected(b == selectedBus_);
        stripContainer_.addAndMakeVisible(bStrip.get());
        busStrips_.push_back(std::move(bStrip));
    }

    if (numBuses < kMaxBuses)
        stripContainer_.addAndMakeVisible(addBusButton_);

    if (masterStrip_ != nullptr)
        masterStrip_->syncFromModel();

    layoutStrips();
    repaint();
}

void MixerPanel::layoutStrips()
{
    const int viewH = std::max(100, stripViewport_.getMaximumVisibleHeight());
    const int tracksW = static_cast<int>(strips_.size()) * kStripWidth;
    const int busesW = static_cast<int>(busStrips_.size()) * kBusStripWidth;
    const int addW = (static_cast<int>(busStrips_.size()) < kMaxBuses) ? (kAddBusWidth + 8) : 0;
    const int totalW = std::max(stripViewport_.getWidth(), tracksW + busesW + addW);
    stripContainer_.setSize(totalW, viewH);

    int x = 0;
    for (int i = 0; i < static_cast<int>(strips_.size()); ++i)
    {
        strips_[static_cast<std::size_t>(i)]->setBounds(x, 0, kStripWidth, viewH);
        x += kStripWidth;
    }
    for (int b = 0; b < static_cast<int>(busStrips_.size()); ++b)
    {
        busStrips_[static_cast<std::size_t>(b)]->setBounds(x, 0, kBusStripWidth, viewH);
        x += kBusStripWidth;
    }
    if (addBusButton_.getParentComponent() == &stripContainer_)
        addBusButton_.setBounds(x + 4, 6, kAddBusWidth, 26);
}

void MixerPanel::timerCallback()
{
    if (!isVisible())
        return;

    const auto* pat = song_.findPattern(patternId_);
    for (auto& s : strips_)
    {
        const int idx = s->trackIndex();
        if (pat != nullptr && idx >= 0 && idx < static_cast<int>(pat->tracks.size()))
        {
            const auto [l, r] = engine_.trackMeterLevels(pat->tracks[static_cast<std::size_t>(idx)], idx);
            s->setMeterLevels(l, r);
        }
        else
        {
            const auto [l, r] = engine_.sequencer().trackPeakLevels(idx);
            s->setMeterLevels(l, r);
        }
    }
    for (auto& b : busStrips_)
    {
        const auto [l, r] = engine_.sequencer().busPeakLevels(b->busIndex());
        b->setMeterLevels(l, r);
    }
}

void MixerPanel::paint(juce::Graphics& g)
{
    g.fillAll(Palette::background);

    if (strips_.empty())
    {
        g.setColour(Palette::textDim.withAlpha(0.65f));
        g.setFont(Typography::label(false));
        g.drawText("No tracks yet. Add a track to view its mixer channel strip.",
                   stripViewport_.getBounds().reduced(12), juce::Justification::centred, false);
    }
}

void MixerPanel::resized()
{
    auto area = getLocalBounds();
    if (masterStrip_ != nullptr)
        masterStrip_->setBounds(area.removeFromRight(kMasterWidth));

    stripViewport_.setBounds(area);
    layoutStrips();
}

} // namespace trami
