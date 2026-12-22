#include "ui/PatternGrid.h"

#include "io/SampleImporter.h"

#include "model/Timing.h"
#include "ui/DAWTrackControls.h"
#include "ui/TramiLookAndFeel.h"
#include "ui/VirtualMidiKeyboardWindow.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <vector>

namespace trami
{

PatternGrid::PatternGrid(const Song& song, StretchCache& stretchCache, PatternId patternId, Listener& listener)
    : song_(song), stretchCache_(stretchCache), patternId_(patternId), listener_(listener)
{
    setOpaque(true);
    setWantsKeyboardFocus(true);
}

void PatternGrid::setPattern(PatternId patternId)
{
    const bool isSamePattern = (patternId_ == patternId);
    patternId_ = patternId;
    selectedClips_.clear();
    cursorTrack_ = -1;
    cursorStep_ = -1;
    const auto* pat = song_.findPattern(patternId_);
    const int total = pat != nullptr ? pat->lengthSteps() : 16;
    if (!isSamePattern || loopEndStep_ <= loopStartStep_)
    {
        loopStartStep_ = 0;
        loopEndStep_ = total;
    }
    else
    {
        loopStartStep_ = std::clamp(loopStartStep_, 0, std::max(0, total - 1));
        loopEndStep_ = std::clamp(loopEndStep_, loopStartStep_ + 1, std::max(1, total));
    }
    repaint();
}

void PatternGrid::setLoopRegion(int startStep, int endStep)
{
    loopStartStep_ = std::max(0, startStep);
    loopEndStep_ = std::max(loopStartStep_ + 1, endStep);
    repaint();
}

void PatternGrid::setLiveRecordingPreview(LiveRecordingPreview preview)
{
    liveRecording_ = std::move(preview);
    repaint();
}

void PatternGrid::clearLiveRecordingPreview()
{
    if (liveRecording_.active)
    {
        liveRecording_ = {};
        repaint();
    }
}

void PatternGrid::setSelectedClip(ClipId clipId)
{
    selectedClips_.clear();
    if (clipId.isValid())
    {
        selectedClips_.push_back(clipId);
        cursorTrack_ = -1;
        cursorStep_ = -1;
    }
    repaint();
}

void PatternGrid::setSelectedTracks(const std::unordered_set<int>& tracks)
{
    if (selectedTracks_ != tracks)
    {
        selectedTracks_ = tracks;
        repaint();
    }
}

void PatternGrid::setSelectedClips(const std::vector<ClipId>& clipIds)
{
    selectedClips_ = clipIds;
    if (!selectedClips_.empty())
    {
        cursorTrack_ = -1;
        cursorStep_ = -1;
    }
    repaint();
}

bool PatternGrid::isClipSelected(ClipId clipId) const noexcept
{
    if (!clipId.isValid())
        return false;
    return std::find(selectedClips_.begin(), selectedClips_.end(), clipId) != selectedClips_.end();
}

void PatternGrid::deselectClip(ClipId clipId)
{
    selectedClips_.erase(std::remove(selectedClips_.begin(), selectedClips_.end(), clipId), selectedClips_.end());
    repaint();
}

void PatternGrid::clearSelection()
{
    selectedClips_.clear();
    repaint();
}

void PatternGrid::startMarquee(juce::Point<int> pos, juce::ModifierKeys mods)
{
    grabKeyboardFocus();
    const bool isShiftOrCmd = mods.isShiftDown() || mods.isCommandDown();
    if (!isShiftOrCmd)
    {
        selectedClips_.clear();
        cursorTrack_ = -1;
        cursorStep_ = -1;
    }

    isMarquee_ = true;
    marqueeStart_ = pos;
    marqueeEnd_ = pos;
    preMarqueeSelectedClips_ = selectedClips_;
    repaint();
}

void PatternGrid::updateMarquee(juce::Point<int> pos)
{
    if (!isMarquee_)
        return;

    marqueeEnd_ = pos;
    const auto mr = juce::Rectangle<int>::leftTopRightBottom(
        std::min(marqueeStart_.x, marqueeEnd_.x), std::min(marqueeStart_.y, marqueeEnd_.y),
        std::max(marqueeStart_.x, marqueeEnd_.x), std::max(marqueeStart_.y, marqueeEnd_.y));

    const auto* pat = song_.findPattern(patternId_);
    std::vector<ClipId> newSelection = preMarqueeSelectedClips_;
    if (pat != nullptr)
    {
        for (int t = 0; t < static_cast<int>(pat->tracks.size()); ++t)
        {
            const auto& tr = pat->tracks[static_cast<std::size_t>(t)];
            for (const auto& c : tr.clips)
            {
                const int span = clipSpan(c, t);
                const auto b = clipVisualBounds(t, c.startStep, span);
                if (mr.intersects(b))
                {
                    if (std::find(newSelection.begin(), newSelection.end(), c.id) == newSelection.end())
                        newSelection.push_back(c.id);
                }
            }
        }
    }
    selectedClips_ = newSelection;
    repaint();
}

void PatternGrid::finishMarquee()
{
    if (isMarquee_)
    {
        isMarquee_ = false;
        listener_.clipClicked(selectedClip());
        repaint();
    }
}

void PatternGrid::setCursorPosition(int track, int step)
{
    cursorTrack_ = track;
    cursorStep_ = step;
    repaint();
}

void PatternGrid::clearCursor()
{
    cursorTrack_ = -1;
    cursorStep_ = -1;
    repaint();
}

void PatternGrid::setPlayheadStep(double step)
{
    if (std::abs(playheadStep_ - step) > 1e-4)
        lastClickedStepOnClip_ = -1.0;
    playheadStep_ = step;
    repaint();
}

void PatternGrid::setRasterSteps(int steps)
{
    rasterSteps_ = std::max(0, steps);
    repaint();
}

void PatternGrid::setZoom(float zoomX, float zoomY)
{
    zoomX_ = zoomX;
    zoomY_ = zoomY;
    stepWidth_ = std::max(0.01, static_cast<double>(kDefaultStepWidth) * static_cast<double>(zoomX_));
    trackHeight_ = std::max(kMinTrackHeight, juce::roundToInt(static_cast<float>(kDefaultTrackHeight) * zoomY_));
    repaint();
}

void PatternGrid::resized() {}

juce::Colour PatternGrid::sampleColour(SampleId id) const
{
    // Curated modern luminous DAW clip palette (inspired by GarageBand / Logic)
    static constexpr std::uint32_t kModernPalette[] = {
        0xff63d988, // Mint Emerald Green
        0xffb4a2f0, // Soft Lavender Violet
        0xff72c4fa, // Sky Blue
        0xfff2bf66, // Warm Amber Gold
        0xfff294ab, // Soft Coral Rose
        0xff6ad8cc, // Aqua Teal
        0xff9d94f2, // Periwinkle Indigo
        0xffa2dc6d, // Fresh Lime
        0xffefa274, // Soft Peach
        0xff85b8f8  // Cornflower Blue
    };
    constexpr std::size_t kCount = sizeof(kModernPalette) / sizeof(kModernPalette[0]);
    if (id.isValid())
        return juce::Colour(kModernPalette[(id.value - 1) % kCount]);

    const Sample* sample = song_.findSample(id);
    const float hue = sample != nullptr ? sample->hue() : 0.5f;
    return juce::Colour::fromHSV(hue, 0.52f, 0.88f, 1.0f);
}

double PatternGrid::clipSpan(const Clip& clip, int trackIndex) const
{
    if (clip.isMidi())
        return (clip.lengthSteps > 0.0) ? clip.lengthSteps : static_cast<double>(song_.stepsPerBar());

    const Sample* sample = song_.findSample(clip.sampleId);
    if (sample == nullptr)
        return (clip.lengthSteps > 0.0) ? clip.lengthSteps : 2.0;

    SampleKind kind = sample->kind;
    if (trackIndex >= 0)
    {
        kind = song_.patternTrackKind(patternId_, trackIndex);
    }
    else if (const auto* pat = song_.findPattern(patternId_))
    {
        for (std::size_t t = 0; t < pat->tracks.size(); ++t)
        {
            for (const auto& c : pat->tracks[t].clips)
            {
                if (c.id == clip.id)
                {
                    kind = song_.patternTrackKind(patternId_, static_cast<int>(t));
                    break;
                }
            }
        }
    }

    if (clip.lengthSteps > 0.0)
        return clip.lengthSteps;

    if (kind == SampleKind::Loop)
    {
        if (sample->loopBeats > 0.0)
            return sample->loopCycleSteps();
        int bars = sample->loopBars;
        if (bars <= 0 && sample->durationSeconds > 0.0)
        {
            const double refBpm = (sample->acidBpm > 20.0f) ? sample->acidBpm : song_.bpm();
            const double secPerBar = (refBpm > 0.0) ? (60.0 / refBpm) * 4.0 : 2.0;
            const int estBars = static_cast<int>(std::round(sample->durationSeconds / secPerBar));
            if (estBars >= 1)
                bars = estBars;
        }
        bars = std::max(1, bars);
        return static_cast<double>(bars * kStepsPerBar);
    }

    const double stepSec = 60.0 / song_.bpm() / kStepsPerBeat;
    const double naturalSteps = sample->durationSeconds / stepSec;
    return std::max(1.0, naturalSteps);
}

int PatternGrid::stepToX(double step) const
{
    const Timing timing(song_.bpm(), 48000.0, song_.swing());
    const double swungStep = timing.stepToSwungStep(step);
    return juce::roundToInt(swungStep * stepWidth_);
}

double PatternGrid::xToStep(int x) const
{
    const double rawSwungStep = static_cast<double>(x) / stepWidth_;
    const Timing timing(song_.bpm(), 48000.0, song_.swing());
    return timing.swungStepToStep(rawSwungStep);
}

int PatternGrid::effectiveGridSnapSteps() const noexcept
{
    int snap = std::max(1, rasterSteps_);
    // Honor the user's chosen Grid resolution down to 2px per grid line;
    // only step up if zooming out makes grid lines sub-2px indistinguishable.
    while (snap < kStepsPerBar && (stepWidth_ * static_cast<double>(snap) < 2.0))
        snap *= 2;
    return snap;
}

int PatternGrid::snapXToGridStep(int x, int totalSteps) const noexcept
{
    const int snap = effectiveGridSnapSteps();
    const double rawStep = xToStep(x);
    const int snapped = juce::roundToInt(rawStep / static_cast<double>(snap)) * snap;
    return std::clamp(snapped, 0, totalSteps);
}

namespace
{
constexpr int kClipFooterH = 16;

juce::MouseCursor makeSplitToolCursor()
{
    static const juce::MouseCursor cursor = []() {
        constexpr int sz = 24;
        juce::Image img(juce::Image::ARGB, sz, sz, true);
        juce::Graphics g(img);

        // Crisp vertical split blade line with dark outline
        g.setColour(juce::Colours::black.withAlpha(0.85f));
        g.fillRect(10.0f, 1.0f, 4.0f, 22.0f);
        g.setColour(juce::Colour(0xfff43f5e));
        g.fillRect(11.0f, 2.0f, 2.0f, 20.0f);

        // Outward left/right split chevrons at center
        juce::Path leftTri;
        leftTri.startNewSubPath(9.0f, 9.0f);
        leftTri.lineTo(4.0f, 12.0f);
        leftTri.lineTo(9.0f, 15.0f);
        leftTri.closeSubPath();

        juce::Path rightTri;
        rightTri.startNewSubPath(15.0f, 9.0f);
        rightTri.lineTo(20.0f, 12.0f);
        rightTri.lineTo(15.0f, 15.0f);
        rightTri.closeSubPath();

        g.setColour(juce::Colours::black.withAlpha(0.85f));
        g.strokePath(leftTri, juce::PathStrokeType(1.8f));
        g.strokePath(rightTri, juce::PathStrokeType(1.8f));
        g.setColour(juce::Colours::white);
        g.fillPath(leftTri);
        g.fillPath(rightTri);

        return juce::MouseCursor(juce::ScaledImage(img, 1.0), juce::Point<int>(12, 12));
    }();
    return cursor;
}

juce::Rectangle<int> clipWaveBounds(const juce::Rectangle<int>& clipRect) noexcept
{
    if (clipRect.getHeight() >= 30 && clipRect.getWidth() >= 24)
        return clipRect.withTrimmedBottom(kClipFooterH);
    return clipRect;
}

juce::Rectangle<int> clipPitchBoxBounds(const juce::Rectangle<int>& clipRect) noexcept
{
    if (clipRect.getHeight() < 30 || clipRect.getWidth() < 42)
        return {};
    constexpr int boxW = 28;
    constexpr int boxH = 13;
    const int x = clipRect.getRight() - 10 - boxW;
    const int y = clipRect.getBottom() - kClipFooterH + (kClipFooterH - boxH) / 2;
    return {x, y, boxW, boxH};
}

juce::Rectangle<int> clipFxBoxBounds(const juce::Rectangle<int>& clipRect) noexcept
{
    if (clipRect.getHeight() < 30 || clipRect.getWidth() < 68)
        return {};
    const auto pBox = clipPitchBoxBounds(clipRect);
    if (pBox.isEmpty())
        return {};
    constexpr int boxW = 20;
    constexpr int boxH = 13;
    const int x = pBox.getX() - 4 - boxW;
    const int y = pBox.getY();
    if (x < clipRect.getX() + 14)
        return {};
    return {x, y, boxW, boxH};
}
} // namespace

int PatternGrid::totalTracksHeight() const
{
    if (const auto* pat = song_.findPattern(patternId_))
    {
        const auto rows = buildVisualTrackRows(*pat, trackHeight_, kFolderRowHeight);
        if (!rows.empty())
            return rows.back().topY + rows.back().heightPx;
    }
    return trackHeight_;
}

int PatternGrid::trackRowY(int track) const
{
    if (const auto* pat = song_.findPattern(patternId_))
    {
        const auto rows = buildVisualTrackRows(*pat, trackHeight_, kFolderRowHeight);
        for (const auto& r : rows)
        {
            if (!r.isFolder && r.trackIndex == track)
                return kRulerHeight + r.topY;
        }
    }
    return -1;
}

int PatternGrid::yToTrack(int y) const
{
    if (y < kRulerHeight)
        return -1;
    const auto* pat = song_.findPattern(patternId_);
    if (pat == nullptr)
        return -1;
    const int relY = y - kRulerHeight;
    const auto rows = buildVisualTrackRows(*pat, trackHeight_, kFolderRowHeight);
    for (const auto& r : rows)
    {
        if (relY >= r.topY && relY < r.topY + r.heightPx)
            return r.isFolder ? -1 : r.trackIndex;
    }
    // Below the last row -> return numTracks so file drag-to-new-track works!
    if (!rows.empty() && relY >= rows.back().topY + rows.back().heightPx)
        return static_cast<int>(pat->tracks.size());
    return -1;
}

juce::Rectangle<int> PatternGrid::clipBounds(int track, double step, double lengthSteps) const
{
    const int y = trackRowY(track);
    if (y < 0)
        return {};
    const int x = stepToX(step);
    const int right = stepToX(step + lengthSteps);
    return {x, y, std::max(10, right - x), trackHeight_};
}

juce::Rectangle<int> PatternGrid::clipVisualBounds(int track, double step, double lengthSteps) const
{
    const auto raw = clipBounds(track, step, lengthSteps);
    if (raw.isEmpty())
        return {};
    return (raw.getWidth() > 12) ? raw.reduced(2, 3) : raw.reduced(0, 3);
}

std::pair<int, int> PatternGrid::pointToTrackAndStep(juce::Point<int> pt) const
{
    const int track = yToTrack(pt.y);
    const double rawStep = xToStep(pt.x);
    const int snap = effectiveGridSnapSteps();
    const int snappedStep = static_cast<int>(std::floor(rawStep / static_cast<double>(snap))) * snap;
    return {track, std::max(0, snappedStep)};
}

const Clip* PatternGrid::findClipAt(juce::Point<int> pt) const
{
    if (pt.y < kRulerHeight)
        return nullptr;

    const auto [trackIdx, stepIdx] = pointToTrackAndStep(pt);
    const auto* pat = song_.findPattern(patternId_);
    if (!pat || trackIdx < 0 || trackIdx >= static_cast<int>(pat->tracks.size()))
        return nullptr;

    const int patSteps = pat->lengthSteps();
    const auto& track = pat->tracks[static_cast<std::size_t>(trackIdx)];

    std::vector<const Clip*> hits;
    for (auto it = track.clips.rbegin(); it != track.clips.rend(); ++it)
    {
        if (it->startStep >= patSteps)
            continue;
        const double span = std::min(clipSpan(*it, trackIdx), static_cast<double>(patSteps) - it->startStep);
        const auto b = clipVisualBounds(trackIdx, it->startStep, span);
        if (b.contains(pt))
            hits.push_back(&(*it));
    }

    if (hits.empty())
        return nullptr;
    if (hits.size() == 1)
        return hits.front();

    // 1. If the cursor is directly on a clip's center volume handle pill, prefer that clip
    //    (preferring an already-selected clip if two pills are stacked at the same spot).
    const Clip* bestPillClip = nullptr;
    float bestPillDistSq = 1e9f;
    bool bestPillSelected = false;
    for (const Clip* h : hits)
    {
        if (h->isMidi() || !h->volumeEnvelope.empty())
            continue;
        const double span = std::min(clipSpan(*h, trackIdx), static_cast<double>(patSteps) - h->startStep);
        const auto b = clipVisualBounds(trackIdx, h->startStep, span);
        const auto wb = clipWaveBounds(b);
        if (wb.getWidth() < 12 || wb.getHeight() < 12)
            continue;
        const float gainNorm = std::clamp(h->gain, 0.0f, 2.0f) * 0.5f;
        const float gainY = static_cast<float>(wb.getY()) + static_cast<float>(wb.getHeight()) * (1.0f - gainNorm);
        const float cx = static_cast<float>(b.getCentreX());
        const float dx = static_cast<float>(pt.x) - cx;
        const float dy = static_cast<float>(pt.y) - gainY;
        if (std::abs(dx) <= 8.0f && std::abs(dy) <= 6.0f)
        {
            const bool sel = isClipSelected(h->id);
            const float distSq = dx * dx + dy * dy;
            if (bestPillClip == nullptr || (sel && !bestPillSelected) ||
                (sel == bestPillSelected && distSq < bestPillDistSq))
            {
                bestPillClip = h;
                bestPillDistSq = distSq;
                bestPillSelected = sel;
            }
        }
    }
    if (bestPillClip != nullptr)
        return bestPillClip;

    // 2. Keep an already-selected clip under the cursor as the active drag target so dragging
    //    a selected overlapping clip moves it instead of cycling to the clip underneath.
    for (const Clip* h : hits)
    {
        if (isClipSelected(h->id))
            return h;
    }

    return hits.front();
}

PatternGrid::DragMode PatternGrid::hitTestResize(juce::Point<int> pt, const Clip* targetClip) const
{
    if (pt.y < kRulerHeight)
        return DragMode::None;

    const auto [trackIdx, stepIdx] = pointToTrackAndStep(pt);
    const auto* pat = song_.findPattern(patternId_);
    if (!pat || trackIdx < 0 || trackIdx >= static_cast<int>(pat->tracks.size()))
        return DragMode::None;

    const Clip* c = (targetClip != nullptr) ? targetClip : findClipAt(pt);
    if (c == nullptr)
        return DragMode::None;

    const int patSteps = pat->lengthSteps();
    if (c->startStep >= patSteps)
        return DragMode::None;

    const double span = std::min(clipSpan(*c, trackIdx), static_cast<double>(patSteps) - c->startStep);
    const auto b = clipVisualBounds(trackIdx, c->startStep, span);
    if (!b.contains(pt))
        return DragMode::Move;

    // Very narrow zoomed-out clips should always be easy to select & move without accidentally resizing
    if (b.getWidth() < 18)
        return DragMode::Move;

    // 1. Left / Right edge resize (trim & horizontal loop rollout)
    const int edgeMargin = std::clamp(b.getWidth() / 5, 3, 8);
    if (pt.x <= b.getX() + edgeMargin)
        return DragMode::ResizeLeft;
    if (pt.x >= b.getRight() - edgeMargin)
        return DragMode::ResizeRight;

    // 2. Top handles: Fade In / Fade Out & Volume Gain line (audio clips only, disabled when multi-point volume envelope is active)
    if (!c->isMidi() && c->volumeEnvelope.empty())
    {
        if (pt.y <= b.getY() + 14)
        {
            const int fadeInPx = juce::roundToInt(c->fadeInSteps * static_cast<float>(stepWidth_));
            if (std::abs(pt.x - (b.getX() + fadeInPx)) <= 8 || (fadeInPx == 0 && pt.x <= b.getX() + 12))
                return DragMode::FadeIn;

            const int fadeOutPx = juce::roundToInt(c->fadeOutSteps * static_cast<float>(stepWidth_));
            if (std::abs(pt.x - (b.getRight() - fadeOutPx)) <= 8 || (fadeOutPx == 0 && pt.x >= b.getRight() - 12))
                return DragMode::FadeOut;
        }

        // 3. Volume Gain center handle pill (any clip where the pill is drawn) and full gain line (wide clips)
        const auto wb = clipWaveBounds(b);
        if (wb.getWidth() >= 12 && wb.getHeight() >= 12)
        {
            const float gainNorm = std::clamp(c->gain, 0.0f, 2.0f) * 0.5f;
            const float gainY = static_cast<float>(wb.getY()) + static_cast<float>(wb.getHeight()) * (1.0f - gainNorm);
            const float cx = static_cast<float>(b.getCentreX());
            if (std::abs(static_cast<float>(pt.x) - cx) <= 8.0f && std::abs(static_cast<float>(pt.y) - gainY) <= 6.0f)
                return DragMode::Gain;
            if (b.getWidth() >= 48 && std::abs(static_cast<float>(pt.y) - gainY) <= 5.0f &&
                pt.x > wb.getX() + 10 && pt.x < wb.getRight() - 10)
                return DragMode::Gain;
        }
    }

    return DragMode::Move;
}

int PatternGrid::hitTestMarkerInRuler(juce::Point<int> pt) const noexcept
{
    if (pt.y < 0 || pt.y >= kRulerHeight)
        return -1;
    const auto* pat = song_.findPattern(patternId_);
    if (pat == nullptr || pat->markers.empty())
        return -1;

    for (auto it = pat->markers.rbegin(); it != pat->markers.rend(); ++it)
    {
        const int mx = stepToX(it->step);
        const juce::String mText = juce::String(it->id) + ": " + juce::String(it->name);
        const int flagW = std::clamp(static_cast<int>(mText.length()) * 6 + 14, 34, 110);
        if (pt.y >= 14 && pt.x >= mx - 4 && pt.x <= mx + flagW)
            return it->id;
        if (std::abs(pt.x - mx) <= 5)
            return it->id;
    }
    return -1;
}

std::optional<double> PatternGrid::findNearestClipEdgeSnap(const Pattern& pat, double targetStep,
                                                           double thresholdSteps) const
{
    double bestEdge = 0.0;
    double bestDist = thresholdSteps;
    bool found = false;

    const int numTracks = static_cast<int>(pat.tracks.size());
    for (int t = 0; t < numTracks; ++t)
    {
        for (const auto& c : pat.tracks[static_cast<std::size_t>(t)].clips)
        {
            if (drag_.find(c.id) != nullptr)
                continue;

            const double startEdge = c.startStep;
            const double endEdge = c.startStep + clipSpan(c, t);

            const double dStart = std::abs(targetStep - startEdge);
            if (dStart <= bestDist)
            {
                bestDist = dStart;
                bestEdge = startEdge;
                found = true;
            }
            const double dEnd = std::abs(targetStep - endEdge);
            if (dEnd <= bestDist)
            {
                bestDist = dEnd;
                bestEdge = endEdge;
                found = true;
            }
        }
    }

    if (found)
        return bestEdge;
    return std::nullopt;
}

bool PatternGrid::hasOtherClipEdgeAt(const Pattern& pat, double step, double epsSteps) const
{
    const int numTracks = static_cast<int>(pat.tracks.size());
    for (int t = 0; t < numTracks; ++t)
    {
        for (const auto& c : pat.tracks[static_cast<std::size_t>(t)].clips)
        {
            if (drag_.find(c.id) != nullptr)
                continue;
            if (std::abs(c.startStep - step) <= epsSteps ||
                std::abs((c.startStep + clipSpan(c, t)) - step) <= epsSteps)
                return true;
        }
    }
    return false;
}

void PatternGrid::mouseMove(const juce::MouseEvent& e)
{
    if (drag_.active)
        return;

    const auto pos = e.getPosition();
    const int nextOnbHover = onboardingExplorerRect_.contains(pos)
                                 ? 1
                                 : (onboardingAddTrackRect_.contains(pos) ? 2 : 0);
    if (nextOnbHover != hoveredOnboardingLink_)
    {
        const int prev = hoveredOnboardingLink_;
        hoveredOnboardingLink_ = nextOnbHover;
        if (prev == 1 && onOnboardingExplorerHover)
            onOnboardingExplorerHover(false);
        if (prev == 2 && onOnboardingAddTrackHover)
            onOnboardingAddTrackHover(false);
        if (nextOnbHover == 1 && onOnboardingExplorerHover)
            onOnboardingExplorerHover(true);
        if (nextOnbHover == 2 && onOnboardingAddTrackHover)
            onOnboardingAddTrackHover(true);
        repaint();
    }
    if (nextOnbHover != 0)
    {
        currentTooltip_ = (nextOnbHover == 1)
                              ? "Click to open Explorer (highlights where Explorer is currently docked)"
                              : "Click to add an Audio Track, MIDI Track, or Track Folder";
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        return;
    }

    const float playheadPx = static_cast<float>(stepToX(playheadStep_));
    const bool isNearPlayhead =
        (playheadStep_ >= 0.0 && std::abs(static_cast<float>(e.getPosition().x) - playheadPx) <= 6.0f);

    if (e.getPosition().y < kRulerHeight)
    {
        if (splitHoverTrack_ != -1)
        {
            splitHoverTrack_ = -1;
            splitHoverStep_ = -1.0;
            repaint();
        }

        const int hitMk = hitTestMarkerInRuler(e.getPosition());
        if (hitMk >= 0)
        {
            currentTooltip_ = "Timeline Marker (Click or Double-click to edit name/position, Drag to move, Right-click for options)";
            setMouseCursor(juce::MouseCursor::PointingHandCursor);
            return;
        }

        currentTooltip_.clear();
        const int startX = stepToX(loopStartStep_);
        const int endX = stepToX(loopEndStep_);
        const int mx = e.getPosition().x;
        const int my = e.getPosition().y;

        // Top 11px of ruler (the blue loop bar): Paint loop region (or fine-tune start/end handles)
        // Playhead pentagon/shield cap at top of ruler (y = 4..24, x = px +/- 9)
        if (playheadStep_ >= 0.0 && my >= 2 && my <= 26 && std::abs(static_cast<float>(mx) - playheadPx) <= 10.0f)
        {
            currentTooltip_ = "Drag to move playhead";
            setMouseCursor(juce::MouseCursor::PointingHandCursor);
            return;
        }

        if (my <= 11)
        {
            if (std::abs(mx - startX) <= 8 || std::abs(mx - endX) <= 8)
            {
                currentTooltip_ = "Drag to adjust loop boundary (Double-click ruler to reset)";
                setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
            }
            else
            {
                currentTooltip_ = "Click and drag to paint loop region (Double-click to reset)";
                setMouseCursor(juce::MouseCursor::CrosshairCursor);
            }
        }
        else if (playheadStep_ >= 0.0 && std::abs(static_cast<float>(mx) - playheadPx) <= 10.0f)
        {
            currentTooltip_ = "Drag to move playhead";
            setMouseCursor(juce::MouseCursor::PointingHandCursor);
        }
        else
        {
            currentTooltip_ = "Click to place playhead | Drag Left/Right to Pan | Drag Up/Down to Zoom";
            setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        }
        return;
    }

    if (editTool_ == EditTool::Split)
    {
        setMouseCursor(makeSplitToolCursor());
        if (const Clip* c = findClipAt(e.getPosition()))
        {
            const auto [tIdx, sIdx] = pointToTrackAndStep(e.getPosition());
            juce::ignoreUnused(sIdx);
            const auto* pat = song_.findPattern(patternId_);
            const int totalSteps = pat != nullptr ? pat->lengthSteps() : kStepsPerBar;
            const double rawStep = xToStep(e.getPosition().x);
            double cutStep = (isGridDisabled() || e.mods.isShiftDown())
                                 ? rawStep
                                 : static_cast<double>(snapXToGridStep(e.getPosition().x, totalSteps));
            const double sp = clipSpan(*c, tIdx);
            if (cutStep <= c->startStep + 0.05 || cutStep >= c->startStep + sp - 0.05)
                cutStep = std::clamp(rawStep, c->startStep + 0.1, c->startStep + sp - 0.1);

            if (splitHoverTrack_ != tIdx || std::abs(splitHoverStep_ - cutStep) > 0.001)
            {
                splitHoverTrack_ = tIdx;
                splitHoverStep_ = cutStep;
                repaint();
            }
            return;
        }
        if (splitHoverTrack_ != -1)
        {
            splitHoverTrack_ = -1;
            splitHoverStep_ = -1.0;
            repaint();
        }
        return;
    }
    else if (splitHoverTrack_ != -1)
    {
        splitHoverTrack_ = -1;
        splitHoverStep_ = -1.0;
        repaint();
    }

    if (editTool_ == EditTool::Erase || editTool_ == EditTool::Paint)
    {
        currentTooltip_.clear();
        if (getMouseCursor() != juce::MouseCursor::CrosshairCursor)
            setMouseCursor(juce::MouseCursor::CrosshairCursor);
        return;
    }

    if (isNearPlayhead)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        return;
    }

    const auto [trackIdx, stepIdx] = pointToTrackAndStep(e.getPosition());
    const auto* pat = song_.findPattern(patternId_);
    if (pat != nullptr && trackIdx >= 0 && trackIdx < static_cast<int>(pat->tracks.size()))
    {
        const auto& track = pat->tracks[static_cast<std::size_t>(trackIdx)];
        const double stepFloat = xToStep(e.getPosition().x);
        int overlapCount = 0;
        for (const auto& c : track.clips)
        {
            const double span = clipSpan(c, trackIdx);
            if (stepFloat >= c.startStep && stepFloat < c.startStep + span)
                overlapCount++;
        }

        if (overlapCount > 1)
            currentTooltip_ = juce::String::formatted(
                "%d clips stacked / overlapping (auto-crossfade active). Click to cycle selection.", overlapCount);
        else
            currentTooltip_.clear();
    }
    else
    {
        currentTooltip_.clear();
    }

    const auto mode = hitTestResize(e.getPosition());
    if (mode == DragMode::ResizeLeft || mode == DragMode::ResizeRight)
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    else if (mode == DragMode::FadeIn || mode == DragMode::FadeOut)
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    else if (mode == DragMode::Gain)
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    else if (mode == DragMode::Move)
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    else
        setMouseCursor(juce::MouseCursor::NormalCursor);
}

void PatternGrid::mouseExit(const juce::MouseEvent&)
{
    if (hoveredOnboardingLink_ != 0)
    {
        const int prev = hoveredOnboardingLink_;
        hoveredOnboardingLink_ = 0;
        if (prev == 1 && onOnboardingExplorerHover)
            onOnboardingExplorerHover(false);
        if (prev == 2 && onOnboardingAddTrackHover)
            onOnboardingAddTrackHover(false);
        repaint();
    }
    if (splitHoverTrack_ != -1)
    {
        splitHoverTrack_ = -1;
        splitHoverStep_ = -1.0;
        repaint();
    }
    if (!drag_.active)
        setMouseCursor(juce::MouseCursor::NormalCursor);
}

void PatternGrid::paintRuler(juce::Graphics& g, int renderWidth)
{
    const auto* pat = song_.findPattern(patternId_);
    const int totalSteps = pat != nullptr ? pat->lengthSteps() : kStepsPerBar;

    // 1. Sleek brushed-metal dark ruler (GarageBand / Logic style)
    {
        juce::ColourGradient rulerGrad(Palette::tone(0xff34343a), 0.0f, 0.0f,
                                       Palette::tone(0xff222226), 0.0f, static_cast<float>(kRulerHeight), false);
        g.setGradientFill(rulerGrad);
        g.fillRect(0, 0, renderWidth, kRulerHeight);
        g.setColour(Palette::ink().withAlpha(0.08f));
        g.drawHorizontalLine(0, 0.0f, static_cast<float>(renderWidth));
        g.setColour(Palette::tone(0xff141417));
        g.drawHorizontalLine(kRulerHeight - 1, 0.0f, static_cast<float>(renderWidth));
    }
    g.setFont(Typography::bold(11.0f));

    const int spb = song_.stepsPerBar();
    const int spBeat = song_.stepsPerBeat();
    const double barWidthPx = stepWidth_ * static_cast<double>(spb);
    const double beatWidthPx = stepWidth_ * static_cast<double>(spBeat);
    const int barInterval = (barWidthPx < 10.0)
                                ? 16
                                : ((barWidthPx < 22.0) ? 8 : ((barWidthPx < 42.0) ? 4 : ((barWidthPx < 70.0) ? 2 : 1)));

    int gridBarInterval = 1;
    while (gridBarInterval < 16 && barWidthPx * static_cast<double>(gridBarInterval) < 14.0)
        gridBarInterval *= 2;

    // Shade alternating measures (or measure groups when zoomed far out) in the ruler to match the track view
    if (spb > 0 && barWidthPx > 0.0)
    {
        const int shadeSpanBars = (barWidthPx < 14.0) ? barInterval : 1;
        const int maxRulerBars = std::max(totalSteps / spb,
                                          static_cast<int>(std::ceil(static_cast<double>(renderWidth) / barWidthPx)));
        g.setColour(Palette::ink().withAlpha(0.055f));
        for (int bar = shadeSpanBars; bar <= maxRulerBars; bar += shadeSpanBars * 2)
        {
            const int x0 = stepToX(static_cast<double>(bar * spb));
            const int x1 = stepToX(static_cast<double>((bar + shadeSpanBars) * spb));
            if (x1 > x0)
                g.fillRect(x0, 0, x1 - x0, kRulerHeight - 1);
        }
    }

    const double rasterWidthPx = (rasterSteps_ > 0) ? (stepWidth_ * static_cast<double>(rasterSteps_)) : 0.0;
    const bool showRulerBeats = (rasterSteps_ == 0 || rasterSteps_ <= spBeat) && (beatWidthPx >= 14.0);
    const bool showRulerSub = (rasterSteps_ > 0) && (rasterWidthPx >= 12.0);

    for (int step = 0; step < totalSteps; ++step)
    {
        const int x = stepToX(step);
        const bool isBar = (step % spb == 0);
        const bool isBeat = (step % spBeat == 0);
        const bool isRaster = (rasterSteps_ > 0) && (step % rasterSteps_ == 0);

        if (isBar)
        {
            const int barIdx = step / spb;
            const int barNum = barIdx + 1;
            if (barIdx % barInterval == 0)
            {
                g.setColour(Palette::tone(0xffd8d8e4));
                const int labelW = std::max(24, juce::roundToInt(barWidthPx * static_cast<double>(barInterval)));
                juce::String barLabel = juce::String(barNum);
                if (barWidthPx * static_cast<double>(barInterval) >= 76.0 && song_.bpm() > 0.0)
                {
                    const double secPerStep = (60.0 / song_.bpm()) / static_cast<double>(kStepsPerBeat);
                    const double totalSec = static_cast<double>(step) * secPerStep;
                    const int mins = static_cast<int>(totalSec) / 60;
                    const double secs = std::fmod(totalSec, 60.0);
                    barLabel += juce::String::formatted("  %d:%04.1f", mins, secs);
                }
                g.drawText(barLabel, x + 5, 13, labelW, kRulerHeight - 14,
                           juce::Justification::centredLeft);
            }
            if (barIdx % gridBarInterval == 0)
            {
                const bool isMajor = (barIdx % barInterval == 0);
                g.setColour(Palette::ink().withAlpha(isMajor ? 0.34f : 0.20f));
                g.drawVerticalLine(x, isMajor ? 10.0f : 15.0f, static_cast<float>(kRulerHeight - 1));
            }
        }
        else if (isBeat && showRulerBeats)
        {
            const float beatAlpha = std::clamp(static_cast<float>((beatWidthPx - 12.0) / 14.0), 0.35f, 1.0f) * 0.22f;
            g.setColour(Palette::ink().withAlpha(beatAlpha));
            g.drawVerticalLine(x, static_cast<float>(kRulerHeight - 7), static_cast<float>(kRulerHeight - 1));
        }
        else if (isRaster && showRulerSub)
        {
            const float subAlpha = std::clamp(static_cast<float>((rasterWidthPx - 10.0) / 12.0), 0.30f, 1.0f) * 0.14f;
            g.setColour(Palette::ink().withAlpha(subAlpha));
            g.drawVerticalLine(x, static_cast<float>(kRulerHeight - 4), static_cast<float>(kRulerHeight - 1));
        }
    }

    // Studio One cycle indicator at the top of the ruler (y = 0..14)
    const int loopStartX = stepToX(loopStartStep_);
    const int loopEndX = stepToX(loopEndStep_);
    DAWLoopRuler::drawStudioOneLoopIndicator(g, loopStartX, loopEndX, 24, loopEnabled_);

    // Timeline Markers along the lower band of the ruler (y = 16..34, non-overlapping with Loop bar)
    if (pat != nullptr && !pat->markers.empty())
    {
        g.setFont(Typography::micro(true));
        for (const auto& m : pat->markers)
        {
            const double mStep = (rulerDragMode_ == RulerDragMode::MoveMarker && draggingMarkerId_ == m.id)
                                     ? draggingMarkerStep_
                                     : m.step;
            const int mx = stepToX(mStep);
            const juce::String mText = juce::String(m.id) + ": " + juce::String(m.name);
            const int flagW = std::clamp(static_cast<int>(mText.length()) * 6 + 14, 34, 110);

            const bool isSelected = (m.id == selectedMarkerId_);
            g.setColour(isSelected ? juce::Colour(0xfffbbf24) : juce::Colour(0xfff59e0b));
            g.drawVerticalLine(mx, 14.0f, static_cast<float>(kRulerHeight));
            const auto flagRect = juce::Rectangle<float>(static_cast<float>(mx + 1), 16.0f, static_cast<float>(flagW), 16.0f);
            g.fillRoundedRectangle(flagRect, 3.5f);
            g.setColour(isSelected ? juce::Colours::white : juce::Colours::white.withAlpha(0.75f));
            g.drawRoundedRectangle(flagRect, 3.5f, isSelected ? 2.0f : 1.0f);
            g.setColour(juce::Colour(0xff111827));
            g.drawText(mText, flagRect.toNearestInt().reduced(4, 0), juce::Justification::centredLeft, true);
        }
    }

    // Metallic pentagon/shield playhead cap (matching GarageBand reference)
    if (playheadStep_ >= 0.0)
    {
        const float px = static_cast<float>(stepToX(playheadStep_));
        juce::Path cap;
        cap.startNewSubPath(px - 7.5f, 4.0f);
        cap.lineTo(px + 7.5f, 4.0f);
        cap.lineTo(px + 7.5f, 15.0f);
        cap.lineTo(px, 24.0f);
        cap.lineTo(px - 7.5f, 15.0f);
        cap.closeSubPath();

        // Subtle drop shadow
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillPath(cap, juce::AffineTransform::translation(0.0f, 1.5f));

        // Brushed silver gradient fill
        juce::ColourGradient capGrad(Palette::tone(0xffe6e6ec), px, 4.0f,
                                     Palette::tone(0xff9a9aa6), px, 24.0f, false);
        g.setGradientFill(capGrad);
        g.fillPath(cap);

        g.setColour(Palette::tone(0xff18181c));
        g.strokePath(cap, juce::PathStrokeType(1.1f));

        // Stem line from cap bottom to ruler edge
        g.setColour(Palette::tone(0xffe6e6ec));
        g.drawLine(px, 23.5f, px, static_cast<float>(kRulerHeight), 1.5f);
    }
}

void PatternGrid::paint(juce::Graphics& g)
{
    g.fillAll(Palette::background);

    const auto* pat = song_.findPattern(patternId_);
    const int numTracks = pat != nullptr ? static_cast<int>(pat->tracks.size()) : 0;
    const int totalSteps = pat != nullptr ? pat->lengthSteps() : kStepsPerBar;

    const auto visualRows = (pat != nullptr)
        ? buildVisualTrackRows(*pat, trackHeight_, kFolderRowHeight)
        : std::vector<VisualTrackRow>{};
    const int tracksVisualH = visualRows.empty() ? trackHeight_ : (visualRows.back().topY + visualRows.back().heightPx);
    const int gridWidth = stepToX(totalSteps);
    const int renderWidth = std::max(getWidth(), gridWidth);
    const int totalHeight = kRulerHeight + tracksVisualH;

    // 1. Ruler
    paintRuler(g, renderWidth);

    // 2. Folder Lanes, Track Lanes & Alternating Measure Shading
    for (const auto& row : visualRows)
    {
        const int y = kRulerHeight + row.topY;
        if (row.isFolder)
        {
            const auto* folder = (pat != nullptr) ? pat->findFolder(row.folderId) : nullptr;
            const juce::Colour fCol = (folder != nullptr && folder->colorArgb != 0)
                                          ? juce::Colour(folder->colorArgb)
                                          : Palette::accent;
            g.setColour(Palette::tone(0xff23262f).interpolatedWith(fCol, 0.10f));
            g.fillRect(0, y, renderWidth, row.heightPx);
        }
        else
        {
            const bool isTrackSelected = (selectedTracks_.count(row.trackIndex) > 0);
            if (isTrackSelected)
            {
                juce::Colour tintCol = Palette::accent;
                if (pat != nullptr && row.trackIndex >= 0 && row.trackIndex < numTracks)
                {
                    const auto& trk = pat->tracks[static_cast<std::size_t>(row.trackIndex)];
                    if (trk.colorArgb != 0)
                        tintCol = juce::Colour(trk.colorArgb);
                }
                const juce::Colour topCol = Palette::tone(0xff363f4c).interpolatedWith(tintCol, 0.08f);
                const juce::Colour botCol = Palette::tone(0xff2d3540).interpolatedWith(tintCol, 0.06f);
                juce::ColourGradient laneGrad(topCol, 0.0f, static_cast<float>(y),
                                              botCol, 0.0f, static_cast<float>(y + row.heightPx), false);
                g.setGradientFill(laneGrad);
                g.fillRect(0, y, renderWidth, row.heightPx);
            }
            else
            {
                g.setColour(row.trackIndex % 2 == 0 ? Palette::gridFloor : Palette::gridLaneAlt);
                g.fillRect(0, y, renderWidth, row.heightPx);
            }
        }
    }

    const int spb = song_.stepsPerBar();
    const int spBeat = song_.stepsPerBeat();
    const double barWidthPx = stepWidth_ * static_cast<double>(spb);
    const double beatWidthPx = stepWidth_ * static_cast<double>(spBeat);
    const int labelBarInterval = (barWidthPx < 10.0)
                                     ? 16
                                     : ((barWidthPx < 22.0) ? 8 : ((barWidthPx < 42.0) ? 4 : ((barWidthPx < 70.0) ? 2 : 1)));

    // Adaptive measure interval so bar lines never blur together when zoomed way out (min ~14px spacing)
    int gridBarInterval = 1;
    while (gridBarInterval < 16 && barWidthPx * static_cast<double>(gridBarInterval) < 14.0)
        gridBarInterval *= 2;

    // Shade alternating measures (or measure groups when zoomed far out) so individual measures stand out clearly
    if (spb > 0 && barWidthPx > 0.0)
    {
        const int shadeSpanBars = (barWidthPx < 14.0) ? labelBarInterval : 1;
        const int maxBars = std::max(totalSteps / spb,
                                     static_cast<int>(std::ceil(static_cast<double>(renderWidth) / barWidthPx)));
        const int fillH = std::max(totalHeight, getHeight()) - kRulerHeight;
        g.setColour(Palette::ink().withAlpha(0.075f));
        for (int bar = shadeSpanBars; bar <= maxBars; bar += shadeSpanBars * 2)
        {
            const int x0 = stepToX(static_cast<double>(bar * spb));
            const int x1 = stepToX(static_cast<double>((bar + shadeSpanBars) * spb));
            if (x1 > x0 && fillH > 0)
                g.fillRect(x0, kRulerHeight, x1 - x0, fillH);
        }
    }

    // 3. Loop region highlight (down tracks)
    const int loopStartX = stepToX(loopStartStep_);
    const int loopEndX = stepToX(loopEndStep_);
    const int loopW = std::max(4, loopEndX - loopStartX);

    // Shaded loop region down the tracks (greyed out when loop playback is off)
    const juce::Colour regionCol = loopEnabled_ ? Palette::loopRegion : Palette::tone(0xff71717a);
    g.setColour(regionCol.withAlpha(loopEnabled_ ? 0.045f : 0.025f));
    g.fillRect(loopStartX, kRulerHeight, loopW, totalHeight - kRulerHeight);
    g.setColour(regionCol.withAlpha(loopEnabled_ ? 0.35f : 0.18f));
    g.drawVerticalLine(loopStartX, static_cast<float>(kRulerHeight), static_cast<float>(totalHeight));
    g.drawVerticalLine(loopEndX, static_cast<float>(kRulerHeight), static_cast<float>(totalHeight));

    if (rasterSteps_ > 0 && spb > 0)
    {
        const double rasterWidthPx = stepWidth_ * static_cast<double>(rasterSteps_);
        const bool showBeats = (rasterSteps_ <= spBeat) && (beatWidthPx >= 14.0);
        const bool showSub = (rasterWidthPx >= 12.0);
        const float beatAlpha = std::clamp(static_cast<float>((beatWidthPx - 12.0) / 16.0), 0.45f, 1.0f) * 0.16f;
        const float subAlpha = std::clamp(static_cast<float>((rasterWidthPx - 10.0) / 14.0), 0.45f, 1.0f) * 0.095f;
        const int lineBottom = std::max(totalHeight, getHeight());

        for (int step = 0; step <= totalSteps; ++step)
        {
            const bool isBar = (step % spb == 0);
            const bool isBeat = (step % spBeat == 0);
            const bool isRaster = (step % rasterSteps_ == 0);

            if (!isRaster && !isBeat && !isBar)
                continue;

            const int x = stepToX(step);
            if (isBar)
            {
                const int barIdx = step / spb;
                if (barIdx % gridBarInterval != 0)
                    continue;

                const bool isPhraseBar = (barIdx % (gridBarInterval * 4) == 0);
                g.setColour(Palette::ink().withAlpha(isPhraseBar ? 0.34f : 0.25f));
                g.drawVerticalLine(x, static_cast<float>(kRulerHeight), static_cast<float>(lineBottom));
            }
            else if (isBeat && showBeats)
            {
                g.setColour(Palette::ink().withAlpha(beatAlpha));
                g.drawVerticalLine(x, static_cast<float>(kRulerHeight), static_cast<float>(lineBottom));
            }
            else if (isRaster && showSub)
            {
                g.setColour(Palette::ink().withAlpha(subAlpha));
                g.drawVerticalLine(x, static_cast<float>(kRulerHeight), static_cast<float>(lineBottom));
            }
        }
    }

    // Horizontal track/folder separator lines + Folder Clip Summary Bars + Selected Track Borders
    for (std::size_t ri = 0; ri < visualRows.size(); ++ri)
    {
        const auto& row = visualRows[ri];
        const int y = kRulerHeight + row.topY;
        if (row.isFolder && pat != nullptr)
        {
            const auto* folder = pat->findFolder(row.folderId);
            const juce::Colour fCol = (folder != nullptr && folder->colorArgb != 0)
                                          ? juce::Colour(folder->colorArgb)
                                          : Palette::accent;

            // Collect child tracks in this folder to render compact clip overview bars
            std::vector<int> childTracks;
            for (int t = 0; t < numTracks; ++t)
                if (pat->tracks[static_cast<std::size_t>(t)].folderId == row.folderId)
                    childTracks.push_back(t);

            if (!childTracks.empty())
            {
                const int padY = 5;
                const int availH = std::max(4, row.heightPx - padY * 2);
                const float stripH = std::clamp(static_cast<float>(availH) / static_cast<float>(childTracks.size()), 3.0f, 10.0f);
                const float totalStripsH = stripH * static_cast<float>(childTracks.size());
                const float startY = static_cast<float>(y) + (static_cast<float>(row.heightPx) - totalStripsH) * 0.5f;

                for (std::size_t ci = 0; ci < childTracks.size(); ++ci)
                {
                    const auto& childTrk = pat->tracks[static_cast<std::size_t>(childTracks[ci])];
                    const juce::Colour cCol = (childTrk.colorArgb != 0) ? juce::Colour(childTrk.colorArgb) : fCol;
                    const float sy = startY + static_cast<float>(ci) * stripH;
                    for (const auto& cl : childTrk.clips)
                    {
                        const double span = clipSpan(cl, childTracks[ci]);
                        const int cx0 = stepToX(cl.startStep);
                        const int cx1 = stepToX(cl.startStep + span);
                        if (cx1 > cx0)
                        {
                            const juce::Rectangle<float> bar(static_cast<float>(cx0) + 0.5f, sy + 0.5f,
                                                             std::max(3.0f, static_cast<float>(cx1 - cx0) - 1.0f),
                                                             std::max(2.0f, stripH - 1.0f));
                            g.setColour(cCol.withAlpha(folder != nullptr && folder->collapsed ? 0.65f : 0.30f));
                            g.fillRoundedRectangle(bar, 2.0f);
                        }
                    }
                }
            }
        }

        const int sepY = y + row.heightPx - 1;
        g.setColour(Palette::tone(0xff18181c));
        g.drawHorizontalLine(sepY, 0.0f, static_cast<float>(renderWidth));
        g.setColour(Palette::ink().withAlpha(0.05f));
        g.drawHorizontalLine(sepY + 1, 0.0f, static_cast<float>(renderWidth));

        if (!row.isFolder && selectedTracks_.count(row.trackIndex) > 0)
        {
            const bool prevSelected = (ri > 0 && !visualRows[ri - 1].isFolder &&
                                       selectedTracks_.count(visualRows[ri - 1].trackIndex) > 0);
            const bool nextSelected = (ri + 1 < visualRows.size() && !visualRows[ri + 1].isFolder &&
                                       selectedTracks_.count(visualRows[ri + 1].trackIndex) > 0);
            if (!prevSelected)
            {
                g.setColour(Palette::accent.withAlpha(0.50f));
                g.drawHorizontalLine(y, 0.0f, static_cast<float>(renderWidth));
            }
            if (!nextSelected)
            {
                g.setColour(Palette::accent.withAlpha(0.38f));
                g.drawHorizontalLine(sepY - 1, 0.0f, static_cast<float>(renderWidth));
            }
        }
    }

    // Timeline marker vertical guide lines down the grid
    if (pat != nullptr && !pat->markers.empty())
    {
        for (const auto& m : pat->markers)
        {
            const double mStep = (rulerDragMode_ == RulerDragMode::MoveMarker && draggingMarkerId_ == m.id)
                                     ? draggingMarkerStep_
                                     : m.step;
            const int mx = stepToX(mStep);
            g.setColour(juce::Colour(0xfff59e0b).withAlpha(0.42f));
            g.drawVerticalLine(mx, static_cast<float>(kRulerHeight), static_cast<float>(totalHeight));
        }
    }

    // 3. Clips & Overlap Representation
    const bool hasClipDragOverride = drag_.active && !drag_.items.empty() &&
                                     (drag_.mode == DragMode::Move || drag_.mode == DragMode::ResizeLeft ||
                                      drag_.mode == DragMode::ResizeRight || drag_.mode == DragMode::Gain ||
                                      drag_.mode == DragMode::FadeIn || drag_.mode == DragMode::FadeOut);
    if (pat != nullptr)
    {
        for (int t = 0; t < numTracks; ++t)
        {
            const auto& track = pat->tracks[static_cast<std::size_t>(t)];
            const int patSteps = pat->lengthSteps();

            struct ClipInterval
            {
                ClipId id;
                double start = 0.0;
                double end = 0.0;
            };

            std::vector<ClipInterval> intervals;
            for (const auto& clip : track.clips)
            {
                if (clip.startStep >= patSteps)
                    continue;

                double start = clip.startStep;
                double span = std::min(clipSpan(clip, t), static_cast<double>(patSteps) - start);
                if (hasClipDragOverride)
                {
                    if (const auto* dItem = drag_.find(clip.id))
                    {
                        if (dItem->currentTrack != t)
                            continue;
                        start = dItem->currentStartStep;
                        span =
                            std::min(dItem->currentLengthSteps, std::max(0.0, static_cast<double>(patSteps) - start));
                    }
                }
                if (span > 0.0)
                    intervals.push_back({clip.id, start, start + span});
            }

            if (hasClipDragOverride)
            {
                for (const auto& dItem : drag_.items)
                {
                    if (dItem.currentTrack == t && dItem.originalTrack != t)
                    {
                        const double start = dItem.currentStartStep;
                        const double span =
                            std::min(dItem.currentLengthSteps, std::max(0.0, static_cast<double>(patSteps) - start));
                        if (span > 0.0)
                            intervals.push_back({dItem.clipId, start, start + span});
                    }
                }
            }

            struct OverlapSegment
            {
                double startStep = 0.0;
                double endStep = 0.0;
                int clipCount = 0;
            };
            std::vector<OverlapSegment> overlapSegments;
            std::unordered_set<std::uint32_t> overlappingClipIds;

            for (std::size_t i = 0; i < intervals.size(); ++i)
            {
                for (std::size_t j = i + 1; j < intervals.size(); ++j)
                {
                    const auto& a = intervals[i];
                    const auto& b = intervals[j];
                    const double oStart = std::max(a.start, b.start);
                    const double oEnd = std::min(a.end, b.end);
                    if (oEnd > oStart)
                    {
                        overlappingClipIds.insert(a.id.value);
                        overlappingClipIds.insert(b.id.value);
                        overlapSegments.push_back({oStart, oEnd, 2});
                    }
                }
            }

            // Render each clip
            for (const auto& clip : track.clips)
            {
                int renderTrack = t;
                double renderStep = clip.startStep;
                double span = clipSpan(clip, renderTrack);
                double renderOffset = clip.offsetSteps;

                if (hasClipDragOverride)
                {
                    if (const auto* dItem = drag_.find(clip.id))
                    {
                        renderTrack = dItem->currentTrack;
                        renderStep = dItem->currentStartStep;
                        span = dItem->currentLengthSteps;
                        renderOffset = dItem->currentOffsetSteps;
                        if (renderTrack != t)
                            continue;
                    }
                }

                if (renderStep >= patSteps)
                    continue;

                // Cut off clip cleanly at the pattern loop point
                span = std::min(span, static_cast<double>(patSteps) - renderStep);
                if (span <= 0.0)
                    continue;

                const SampleKind trackKind = song_.patternTrackKind(patternId_, renderTrack);
                const bool isLoop = (trackKind == SampleKind::Loop);

                const auto bounds = clipVisualBounds(renderTrack, renderStep, span);
                const auto fBounds = bounds.toFloat();
                const float clipRadius = std::min(7.5f, std::min(fBounds.getWidth(), fBounds.getHeight()) * 0.25f);
                const juce::Colour col = (track.colorArgb != 0) ? juce::Colour(track.colorArgb) : sampleColour(clip.sampleId);
                const bool isOverlapping = overlappingClipIds.contains(clip.id.value);

                // Stacked card tab if overlapping
                if (isOverlapping)
                {
                    auto tab = bounds.translated(0, -3).reduced(3, 0);
                    g.setColour(col.darker(0.35f).withAlpha(0.65f));
                    g.fillRoundedRectangle(tab.toFloat(), clipRadius);
                    g.setColour(juce::Colour(0xfff59e0b).withAlpha(0.8f));
                    g.drawRoundedRectangle(tab.toFloat(), clipRadius, 1.0f);
                }

                // Soft drop shadow beneath clip card
                g.setColour(juce::Colours::black.withAlpha(0.34f));
                g.fillRoundedRectangle(fBounds.translated(0.0f, 1.5f), clipRadius);

                // Luminous vertical glossy gradient clip body (matching GarageBand / modern DAW reference)
                const juce::Colour topFill = col.brighter(0.24f).withAlpha(isOverlapping ? 0.90f : 1.0f);
                const juce::Colour botFill = col.darker(0.16f).withAlpha(isOverlapping ? 0.90f : 1.0f);
                {
                    juce::ColourGradient clipGrad(topFill, fBounds.getX(), fBounds.getY(),
                                                  botFill, fBounds.getX(), fBounds.getBottom(), false);
                    g.setGradientFill(clipGrad);
                    g.fillRoundedRectangle(fBounds, clipRadius);
                }

                // High-contrast outline for very narrow zoomed-out clips so they stay easy to spot
                if (bounds.getWidth() <= 14)
                {
                    g.setColour(col.brighter(0.55f).withAlpha(0.92f));
                    g.drawRoundedRectangle(fBounds.reduced(0.5f), clipRadius, 1.25f);
                }

                // Subtle upper glass sheen / inner top highlight
                if (fBounds.getHeight() >= 14.0f)
                {
                    g.setColour(Palette::onColour(col).withAlpha(0.28f));
                    g.drawHorizontalLine(bounds.getY() + 1,
                                         fBounds.getX() + clipRadius * 0.7f,
                                         fBounds.getRight() - clipRadius * 0.7f);
                }

                // Waveform or MIDI note preview (above the bottom bar)
                const Sample* sample = song_.findSample(clip.sampleId);
                const bool isMissingSample = (!clip.isMidi() && sample != nullptr && sample->missing);
                const bool hasFooterBar = (!isMissingSample && bounds.getHeight() >= 30 && bounds.getWidth() >= 24);
                const int waveTop = bounds.getY() + 3;
                const int waveBot = bounds.getBottom() - (hasFooterBar ? (kClipFooterH + 2) : 4);
                const int waveH = std::max(6, waveBot - waveTop);

                if (clip.isMidi() && bounds.getWidth() > 4)
                {
                    g.saveState();
                    g.reduceClipRegion(bounds.reduced(3, 2));
                    if (!clip.midiNotes.empty() && span > 1e-6)
                    {
                        int minN = 127;
                        int maxN = 0;
                        for (const auto& mn : clip.midiNotes)
                        {
                            minN = std::min(minN, static_cast<int>(mn.note));
                            maxN = std::max(maxN, static_cast<int>(mn.note));
                        }
                        if (maxN - minN < 12)
                        {
                            const int mid = (minN + maxN) / 2;
                            minN = std::max(0, mid - 6);
                            maxN = std::min(127, mid + 6);
                        }
                        const float pitchSpan = static_cast<float>(std::max(1, maxN - minN + 1));
                        const float noteH = std::clamp(static_cast<float>(waveH) / pitchSpan, 2.0f, 6.0f);
                        const float innerW = static_cast<float>(bounds.getWidth() - 6);
                        const float innerX = static_cast<float>(bounds.getX() + 3);

                        g.setColour(Palette::onColour(col).withAlpha(0.88f));
                        for (const auto& mn : clip.midiNotes)
                        {
                            const double relStart = mn.startStep - renderOffset;
                            const double relEnd = relStart + mn.lengthSteps;
                            if (relEnd <= 0.0 || relStart >= span)
                                continue;
                            const float x0 = innerX + static_cast<float>(std::clamp(relStart / span, 0.0, 1.0)) * innerW;
                            const float x1 = innerX + static_cast<float>(std::clamp(relEnd / span, 0.0, 1.0)) * innerW;
                            const float normPitch = static_cast<float>(mn.note - minN) / pitchSpan;
                            const float ny = static_cast<float>(waveBot) - normPitch * static_cast<float>(waveH - noteH) - noteH;
                            g.fillRoundedRectangle(x0, ny, std::max(2.0f, x1 - x0), noteH, 1.0f);
                        }
                    }
                    else if (bounds.getWidth() >= 48)
                    {
                        g.setColour(Palette::onColour(col).withAlpha(0.5f));
                        g.setFont(Typography::micro(false));
                        g.drawText("MIDI (Double-click)", bounds.reduced(6, 2), juce::Justification::centred, false);
                    }
                    g.restoreState();
                }

                auto rawAudio = clip.isMidi() ? nullptr : stretchCache_.getRawAudio(clip.sampleId);
                if (!clip.isMidi() && !isMissingSample && rawAudio != nullptr && rawAudio->numFrames() > 0 && bounds.getWidth() > 4)
                {
                    double fullSampleSteps = span;
                    if (sample != nullptr)
                    {
                        if (isLoop)
                        {
                            fullSampleSteps = sample->loopCycleSteps();
                        }
                        else
                        {
                            const double stepSec = 60.0 / song_.bpm() / kStepsPerBeat;
                            fullSampleSteps = std::max(0.1, sample->durationSeconds / stepSec);
                        }
                    }

                    const std::int64_t totalFrames = rawAudio->numFrames();
                    if (totalFrames > 0 && fullSampleSteps > 0.0)
                    {
                        const float* audioL = rawAudio->left();
                        const float* audioR = rawAudio->right();
                        const float cy = static_cast<float>(waveTop) + static_cast<float>(waveH) * 0.5f;
                        const float maxAmp = static_cast<float>(waveH) * 0.46f;

                        g.saveState();
                        g.reduceClipRegion(bounds.reduced(3, 2));

                        const juce::Colour waveCol = col.darker(0.46f).withMultipliedSaturation(1.15f);
                        g.setColour(waveCol.withAlpha(0.32f));
                        g.drawHorizontalLine(static_cast<int>(cy), static_cast<float>(bounds.getX() + 3),
                                             static_cast<float>(bounds.getRight() - 3));

                        g.setColour(waveCol.withAlpha(0.88f));
                        const int w = bounds.getWidth() - 6;
                        const int bx = bounds.getX() + 3;

                        const double initialPhaseSteps = (isLoop && renderOffset > 0.0 && fullSampleSteps > 0.0)
                                                             ? std::fmod(renderOffset, fullSampleSteps)
                                                             : 0.0;
                        const double firstCycleSteps = isLoop
                                                           ? std::min(std::max(0.0, fullSampleSteps - initialPhaseSteps), span)
                                                           : 0.0;
                        const double oneShotStartStep = !isLoop ? std::clamp(renderOffset, 0.0, fullSampleSteps) : 0.0;
                        const double oneShotEndStep = !isLoop
                                                          ? std::clamp(renderOffset + span, oneShotStartStep, fullSampleSteps)
                                                          : 0.0;
                        const double oneShotPlayedSteps = oneShotEndStep - oneShotStartStep;

                        for (int px = 0; px < w; ++px)
                        {
                            const double rel0 = (static_cast<double>(px) / static_cast<double>(w)) * span;
                            const double rel1 = (static_cast<double>(px + 1) / static_cast<double>(w)) * span;

                            std::int64_t f0 = 0;
                            std::int64_t f1 = 0;
                            if (isLoop)
                            {
                                double s0 = 0.0;
                                double s1 = 0.0;
                                if (rel0 < firstCycleSteps - 1e-9)
                                {
                                    const double c0 = std::clamp(rel0, 0.0, firstCycleSteps);
                                    const double c1 = std::clamp(rel1, c0, firstCycleSteps);
                                    if (clip.reversed)
                                    {
                                        s0 = (initialPhaseSteps + firstCycleSteps) - c1;
                                        s1 = (initialPhaseSteps + firstCycleSteps) - c0;
                                    }
                                    else
                                    {
                                        s0 = initialPhaseSteps + c0;
                                        s1 = initialPhaseSteps + c1;
                                    }
                                }
                                else
                                {
                                    const double afterFirst = std::max(0.0, rel0 - firstCycleSteps);
                                    const double cycleIdx = std::floor(afterFirst / fullSampleSteps);
                                    const double cycleStartInClip = firstCycleSteps + cycleIdx * fullSampleSteps;
                                    const double thisCycleSteps = std::max(1e-9, std::min(fullSampleSteps, span - cycleStartInClip));
                                    const double c0 = std::clamp(rel0 - cycleStartInClip, 0.0, thisCycleSteps);
                                    const double c1 = std::clamp(rel1 - cycleStartInClip, c0, thisCycleSteps);
                                    if (clip.reversed)
                                    {
                                        s0 = thisCycleSteps - c1;
                                        s1 = thisCycleSteps - c0;
                                    }
                                    else
                                    {
                                        s0 = c0;
                                        s1 = c1;
                                    }
                                }

                                f0 = std::clamp<std::int64_t>(
                                    static_cast<std::int64_t>((s0 / fullSampleSteps) * static_cast<double>(totalFrames)),
                                    0, totalFrames - 1);
                                f1 = std::clamp<std::int64_t>(
                                    static_cast<std::int64_t>(std::ceil((s1 / fullSampleSteps) * static_cast<double>(totalFrames))),
                                    f0 + 1, totalFrames);
                            }
                            else
                            {
                                if (rel0 >= oneShotPlayedSteps || oneShotPlayedSteps <= 1e-9)
                                {
                                    f0 = totalFrames;
                                    f1 = totalFrames;
                                }
                                else
                                {
                                    const double c0 = std::clamp(rel0, 0.0, oneShotPlayedSteps);
                                    const double c1 = std::clamp(rel1, c0, oneShotPlayedSteps);
                                    double s0 = 0.0;
                                    double s1 = 0.0;
                                    if (clip.reversed)
                                    {
                                        s0 = oneShotEndStep - c1;
                                        s1 = oneShotEndStep - c0;
                                    }
                                    else
                                    {
                                        s0 = oneShotStartStep + c0;
                                        s1 = oneShotStartStep + c1;
                                    }
                                    f0 = std::clamp<std::int64_t>(
                                        static_cast<std::int64_t>((s0 / fullSampleSteps) * static_cast<double>(totalFrames)),
                                        0, totalFrames - 1);
                                    f1 = std::clamp<std::int64_t>(
                                        static_cast<std::int64_t>(std::ceil((s1 / fullSampleSteps) * static_cast<double>(totalFrames))),
                                        f0 + 1, totalFrames);
                                }
                            }

                            float minVal = 0.0f;
                            float maxVal = 0.0f;

                            if (f1 > f0)
                            {
                                const std::int64_t stepSize = std::max<std::int64_t>(1, (f1 - f0) / 32);
                                for (std::int64_t f = f0; f < f1; f += stepSize)
                                {
                                    const float s = 0.5f * (audioL[f] + audioR[f]);
                                    minVal = std::min(minVal, s);
                                    maxVal = std::max(maxVal, s);
                                }
                            }

                            const float scaledMax = std::clamp(maxVal * waveformDisplayGain_, -1.0f, 1.0f);
                            const float scaledMin = std::clamp(minVal * waveformDisplayGain_, -1.0f, 1.0f);
                            const float y1 = cy - scaledMax * maxAmp;
                            const float y2 = cy - scaledMin * maxAmp;
                            const float topY = std::min(y1, y2);
                            const float botY = std::max(y1, y2);
                            const float lineH = std::max(1.2f, botY - topY);

                            g.drawVerticalLine(bx + px, topY, topY + lineH);
                        }
                        g.restoreState();
                    }
                }
                else if (isMissingSample && bounds.getWidth() > 24 && bounds.getHeight() >= 16)
                {
                    g.setColour(Palette::danger.withAlpha(0.28f));
                    g.fillRoundedRectangle(fBounds, clipRadius);
                    g.setColour(juce::Colour(0xff5c0b0b));
                    g.setFont(Typography::small(true));
                    const juce::String missLabel = "MISSING: " + juce::String(sample->fileName.empty() ? sample->name : sample->fileName);
                    g.drawText(missLabel, bounds.reduced(6, 2), juce::Justification::centredLeft, true);
                }

                // Clip Bottom Bar (name + clickable pitch box [0 ▾] / [+7 ▾], matching reference screenshot)
                if (hasFooterBar)
                {
                    g.saveState();
                    juce::Path clipMask;
                    clipMask.addRoundedRectangle(fBounds, clipRadius);
                    g.reduceClipRegion(clipMask);

                    const int footerY = bounds.getBottom() - kClipFooterH;
                    const auto footerRect = juce::Rectangle<float>(fBounds.getX(), static_cast<float>(footerY),
                                                                   fBounds.getWidth(), static_cast<float>(kClipFooterH));

                    // Slightly lighter tinted footer band + crisp top divider
                    g.setColour(col.brighter(0.28f).withAlpha(0.92f));
                    g.fillRect(footerRect);
                    g.setColour(col.darker(0.38f).withAlpha(0.65f));
                    g.drawHorizontalLine(footerY, fBounds.getX(), fBounds.getRight());

                    const juce::Colour inkCol = col.darker(0.76f);

                    // Small dark corner triangle accents (bottom-left & bottom-right)
                    if (bounds.getWidth() >= 36)
                    {
                        g.setColour(inkCol.withAlpha(0.80f));
                        juce::Path triL;
                        triL.startNewSubPath(fBounds.getX() + 2.5f, static_cast<float>(footerY + 3));
                        triL.lineTo(fBounds.getX() + 2.5f, fBounds.getBottom() - 2.0f);
                        triL.lineTo(fBounds.getX() + 8.5f, fBounds.getBottom() - 2.0f);
                        triL.closeSubPath();
                        g.fillPath(triL);

                        juce::Path triR;
                        triR.startNewSubPath(fBounds.getRight() - 2.5f, static_cast<float>(footerY + 3));
                        triR.lineTo(fBounds.getRight() - 2.5f, fBounds.getBottom() - 2.0f);
                        triR.lineTo(fBounds.getRight() - 8.5f, fBounds.getBottom() - 2.0f);
                        triR.closeSubPath();
                        g.fillPath(triR);
                    }

                    // Clickable Pitch Box on the right (audio clips only): [ 0 ▾] or [+7 ▾]
                    const auto pitchBox = clip.isMidi() ? juce::Rectangle<int>() : clipPitchBoxBounds(bounds);
                    const int effTranspose = clip.isMidi() ? 0 : song_.effectiveClipTranspose(sample, clip.transposeSemitones, trackKind);
                    if (!pitchBox.isEmpty())
                    {
                        const auto pb = pitchBox.toFloat();
                        if (effTranspose != 0)
                        {
                            g.setColour(Palette::onColour(col).withAlpha(0.35f));
                            g.fillRoundedRectangle(pb, 1.5f);
                        }
                        g.setColour(inkCol.withAlpha(0.88f));
                        g.drawRoundedRectangle(pb, 1.5f, 1.0f);

                        const juce::String pitchStr = (effTranspose > 0 ? "+" : "") + juce::String(effTranspose);
                        g.setFont(Typography::micro(true));
                        g.drawText(pitchStr, pitchBox.withTrimmedRight(7), juce::Justification::centred, false);

                        // Small downward dropdown triangle inside pitch box
                        const float ax = pb.getRight() - 4.5f;
                        const float ay = pb.getCentreY();
                        juce::Path arrow;
                        arrow.startNewSubPath(ax - 2.3f, ay - 1.2f);
                        arrow.lineTo(ax + 2.3f, ay - 1.2f);
                        arrow.lineTo(ax, ay + 2.0f);
                        arrow.closeSubPath();
                        g.fillPath(arrow);
                    }

                    // Clickable Per-Clip FX badge to the left of the Pitch Box (audio clips only): [fx]
                    const auto fxBox = clip.isMidi() ? juce::Rectangle<int>() : clipFxBoxBounds(bounds);
                    if (!fxBox.isEmpty())
                    {
                        const auto fb = fxBox.toFloat();
                        const bool hasFx = !clip.fxChain.empty();
                        const bool allBypassed = hasFx && std::all_of(clip.fxChain.begin(), clip.fxChain.end(),
                                                                      [](const PluginSlot& s) { return s.bypassed; });
                        if (hasFx && !allBypassed)
                        {
                            g.setColour(juce::Colour(0xff0891b2));
                            g.fillRoundedRectangle(fb, 2.0f);
                            g.setColour(juce::Colour(0xff67e8f9));
                            g.drawRoundedRectangle(fb, 2.0f, 1.0f);
                            g.setColour(juce::Colours::white);
                        }
                        else if (allBypassed)
                        {
                            g.setColour(juce::Colour(0xffb45309).withAlpha(0.75f));
                            g.fillRoundedRectangle(fb, 2.0f);
                            g.setColour(juce::Colour(0xfffbbf24));
                            g.drawRoundedRectangle(fb, 2.0f, 1.0f);
                            g.setColour(juce::Colours::white.withAlpha(0.75f));
                        }
                        else
                        {
                            g.setColour(inkCol.withAlpha(0.50f));
                            g.drawRoundedRectangle(fb, 2.0f, 0.9f);
                            g.setColour(inkCol.withAlpha(0.72f));
                        }
                        g.setFont(Typography::bold(9.5f));
                        g.drawText("fx", fxBox, juce::Justification::centred, false);
                        if (allBypassed)
                        {
                            g.setColour(juce::Colour(0xfffef08a));
                            g.drawLine(fb.getX() + 2.0f, fb.getCentreY(), fb.getRight() - 2.0f, fb.getCentreY(), 1.2f);
                        }
                    }

                    // Clip / Track Name on the left of the bottom bar (custom track name overrides sample name)
                    {
                        const juce::String displayName = !track.name.empty()
                                                             ? juce::String::fromUTF8(track.name.c_str())
                                                             : (sample != nullptr ? juce::String::fromUTF8(sample->name.c_str()) : juce::String());
                        if (displayName.isNotEmpty())
                        {
                            const int textLeft = bounds.getX() + (bounds.getWidth() >= 36 ? 12 : 4);
                            const int rightBound = !fxBox.isEmpty()
                                                       ? (fxBox.getX() - 4)
                                                       : (!pitchBox.isEmpty() ? (pitchBox.getX() - 4) : (bounds.getRight() - 4));
                            if (rightBound - textLeft >= 12)
                            {
                                g.setColour(inkCol);
                                g.setFont(Typography::regular(11.0f));
                                g.drawText(displayName,
                                           textLeft, footerY, rightBound - textLeft, kClipFooterH,
                                           juce::Justification::centredLeft, true);
                            }
                        }
                    }

                    g.restoreState();
                }

                // Loop notches (only drawn for Loop tracks)
                const Sample* s = sample;
                if (isLoop && s != nullptr)
                {
                    const double loopSteps = s->loopCycleSteps();
                    if (loopSteps > 0.0)
                    {
                        const double phase = (renderOffset > 0.0) ? std::fmod(renderOffset, loopSteps) : 0.0;
                        double firstNotch = (phase > 0.01) ? (loopSteps - phase) : loopSteps;
                        g.setColour(col.darker(0.60f).withAlpha(0.55f));
                        for (double st = firstNotch; st < span - 0.01; st += loopSteps)
                        {
                            const int notchX = bounds.getX() + static_cast<int>(std::round(st * stepWidth_));
                            g.drawVerticalLine(notchX, static_cast<float>(bounds.getY() + 2),
                                               static_cast<float>(bounds.getY() + 8));
                            g.drawVerticalLine(notchX, static_cast<float>(waveBot - 6),
                                               static_cast<float>(waveBot));
                        }
                    }
                }

                // Subtle edge resize handles
                if (bounds.getWidth() >= 20)
                {
                    g.setColour(col.darker(0.65f).withAlpha(0.25f));
                    g.fillRoundedRectangle(static_cast<float>(bounds.getX() + 2), static_cast<float>(bounds.getY() + 6),
                                           2.0f, static_cast<float>(std::max(4, waveBot - bounds.getY() - 8)), 1.0f);
                    g.fillRoundedRectangle(static_cast<float>(bounds.getRight() - 4), static_cast<float>(bounds.getY() + 6),
                                           2.0f, static_cast<float>(std::max(4, waveBot - bounds.getY() - 8)), 1.0f);
                }

                // Kind badge: [L] or [1], with REV indicator (pitch is now prominently in the bottom bar)
                if (bounds.getWidth() >= 28 && trackHeight_ >= 20)
                {
                    const float fontSize = std::clamp(static_cast<float>(trackHeight_) * 0.22f, 8.5f, 10.0f);
                    g.setFont(Typography::bold(fontSize));

                    juce::String badgeText;
                    if (clip.reversed)
                        badgeText += "REV ";
                    if (trackKind == SampleKind::Loop)
                        badgeText += "[L]";
                    else
                        badgeText += "[1]";

                    g.setColour(col.darker(0.68f).withAlpha(0.75f));
                    g.drawText(badgeText, bounds.reduced(6, 2), juce::Justification::topRight, false);
                }

                // Multi-point Volume & Pan Envelopes on Clip (strictly inside wave area, above bottom bar)
                const auto waveBounds = clipWaveBounds(bounds);
                const auto& volPts = (drag_.active && drag_.mode == DragMode::EnvelopeNode && envDragClipId_ == clip.id && !envDragIsPan_)
                                         ? envDragPoints_
                                         : clip.volumeEnvelope;
                const auto& panPts = (drag_.active && drag_.mode == DragMode::EnvelopeNode && envDragClipId_ == clip.id && envDragIsPan_)
                                         ? envDragPoints_
                                         : clip.panEnvelope;

                if (!clip.isMidi() && !volPts.empty() && waveBounds.getWidth() >= 12 && waveBounds.getHeight() >= 12)
                {
                    juce::Path envPath;
                    const int numCurveSegs = std::clamp(waveBounds.getWidth() / 4, 16, 96);
                    for (int si = 0; si <= numCurveSegs; ++si)
                    {
                        const double u = static_cast<double>(si) / static_cast<double>(numCurveSegs);
                        const float val = evaluateEnvelope(volPts, u, clip.gain);
                        const float px = static_cast<float>(waveBounds.getX()) + static_cast<float>(u) * static_cast<float>(waveBounds.getWidth());
                        const float vNorm = std::clamp(val, 0.0f, 2.0f) * 0.5f;
                        const float py = static_cast<float>(waveBounds.getY() + 3) + static_cast<float>(waveBounds.getHeight() - 6) * (1.0f - vNorm);
                        if (si == 0)
                            envPath.startNewSubPath(px, py);
                        else
                            envPath.lineTo(px, py);
                    }
                    g.setColour(juce::Colour(0xfff59e0b).withAlpha(0.92f));
                    g.strokePath(envPath, juce::PathStrokeType(1.8f));

                    for (const auto& pt : volPts)
                    {
                        const float px = static_cast<float>(waveBounds.getX()) +
                                         static_cast<float>(pt.position) * static_cast<float>(waveBounds.getWidth());
                        const float vNorm = std::clamp(pt.value, 0.0f, 2.0f) * 0.5f;
                        const float py = static_cast<float>(waveBounds.getY() + 3) +
                                         static_cast<float>(waveBounds.getHeight() - 6) * (1.0f - vNorm);
                        g.setColour(juce::Colour(0xfff59e0b));
                        g.fillEllipse(px - 3.5f, py - 3.5f, 7.0f, 7.0f);
                        g.setColour(juce::Colours::white);
                        g.drawEllipse(px - 3.5f, py - 3.5f, 7.0f, 7.0f, 1.0f);
                    }
                }

                if (!clip.isMidi() && !panPts.empty() && waveBounds.getWidth() >= 12 && waveBounds.getHeight() >= 12)
                {
                    juce::Path panPath;
                    const int numCurveSegs = std::clamp(waveBounds.getWidth() / 4, 16, 96);
                    for (int si = 0; si <= numCurveSegs; ++si)
                    {
                        const double u = static_cast<double>(si) / static_cast<double>(numCurveSegs);
                        const float val = evaluateEnvelope(panPts, u, 0.0f);
                        const float px = static_cast<float>(waveBounds.getX()) + static_cast<float>(u) * static_cast<float>(waveBounds.getWidth());
                        const float pNorm = (std::clamp(val, -1.0f, 1.0f) + 1.0f) * 0.5f;
                        const float py = static_cast<float>(waveBounds.getY() + 3) + static_cast<float>(waveBounds.getHeight() - 6) * (1.0f - pNorm);
                        if (si == 0)
                            panPath.startNewSubPath(px, py);
                        else
                            panPath.lineTo(px, py);
                    }
                    g.setColour(juce::Colour(0xffc084fc).withAlpha(0.9f));
                    g.strokePath(panPath, juce::PathStrokeType(1.6f));

                    for (const auto& pt : panPts)
                    {
                        const float px = static_cast<float>(waveBounds.getX()) +
                                         static_cast<float>(pt.position) * static_cast<float>(waveBounds.getWidth());
                        const float pNorm = (std::clamp(pt.value, -1.0f, 1.0f) + 1.0f) * 0.5f;
                        const float py = static_cast<float>(waveBounds.getY() + 3) +
                                         static_cast<float>(waveBounds.getHeight() - 6) * (1.0f - pNorm);
                        g.setColour(juce::Colour(0xffc084fc));
                        g.fillEllipse(px - 3.0f, py - 3.0f, 6.0f, 6.0f);
                    }
                }

                // Volume Envelope (Gain Line, Fade In/Out Curves & Handles)
                float effectiveGain = clip.gain;
                float effectiveFadeIn = clip.fadeInSteps;
                float effectiveFadeOut = clip.fadeOutSteps;

                if (hasClipDragOverride)
                {
                    if (const auto* dItem = drag_.find(clip.id))
                    {
                        if (drag_.mode == DragMode::Gain)
                            effectiveGain = dItem->currentGain;
                        else if (drag_.mode == DragMode::FadeIn)
                            effectiveFadeIn = dItem->currentFadeIn;
                        else if (drag_.mode == DragMode::FadeOut)
                            effectiveFadeOut = dItem->currentFadeOut;
                    }
                }

                // Legacy flat Volume Gain Line & Fade In/Out handles — audio clips only, strictly inside waveBounds, hidden when multi-point volume envelope is active
                if (!clip.isMidi() && volPts.empty() && waveBounds.getWidth() >= 12 && waveBounds.getHeight() >= 12)
                {
                    const float gainNorm = std::clamp(effectiveGain, 0.0f, 2.0f) * 0.5f;
                    const float gainY =
                        static_cast<float>(waveBounds.getY()) + static_cast<float>(waveBounds.getHeight()) * (1.0f - gainNorm);
                    const int fadeInPx = std::min(bounds.getWidth() - 6,
                                                  juce::roundToInt(effectiveFadeIn * static_cast<float>(stepWidth_)));
                    const int fadeOutPx = std::min(bounds.getWidth() - 6,
                                                   juce::roundToInt(effectiveFadeOut * static_cast<float>(stepWidth_)));

                    // 1. Shaded area & curve for Fade In
                    if (fadeInPx > 0)
                    {
                        juce::Path p;
                        p.startNewSubPath(static_cast<float>(bounds.getX()), static_cast<float>(waveBounds.getBottom()));
                        p.lineTo(static_cast<float>(bounds.getX() + fadeInPx), gainY);
                        p.lineTo(static_cast<float>(bounds.getX()), gainY);
                        p.closeSubPath();
                        g.setColour(juce::Colours::black.withAlpha(0.32f));
                        g.fillPath(p);

                        juce::Path curve;
                        curve.startNewSubPath(static_cast<float>(bounds.getX()),
                                              static_cast<float>(waveBounds.getBottom()));
                        curve.lineTo(static_cast<float>(bounds.getX() + fadeInPx), gainY);
                        g.setColour(Palette::onColour(col).withAlpha(0.85f));
                        g.strokePath(curve, juce::PathStrokeType(1.5f));

                        // Fade in handle
                        g.setColour(juce::Colour(0xff3ea2c5));
                        g.fillEllipse(static_cast<float>(bounds.getX() + fadeInPx - 3),
                                      static_cast<float>(bounds.getY() + 3), 7.0f, 7.0f);
                        g.setColour(Palette::onColour(col));
                        g.drawEllipse(static_cast<float>(bounds.getX() + fadeInPx - 3),
                                      static_cast<float>(bounds.getY() + 3), 7.0f, 7.0f, 1.0f);
                    }
                    else
                    {
                        // Subtle corner triangle hint
                        g.setColour(Palette::onColour(col).withAlpha(0.35f));
                        juce::Path tri;
                        tri.startNewSubPath(static_cast<float>(bounds.getX() + 2),
                                            static_cast<float>(bounds.getY() + 2));
                        tri.lineTo(static_cast<float>(bounds.getX() + 8), static_cast<float>(bounds.getY() + 2));
                        tri.lineTo(static_cast<float>(bounds.getX() + 2), static_cast<float>(bounds.getY() + 8));
                        tri.closeSubPath();
                        g.fillPath(tri);
                    }

                    // 2. Shaded area & curve for Fade Out
                    if (fadeOutPx > 0)
                    {
                        juce::Path p;
                        p.startNewSubPath(static_cast<float>(bounds.getRight() - fadeOutPx), gainY);
                        p.lineTo(static_cast<float>(bounds.getRight()), static_cast<float>(waveBounds.getBottom()));
                        p.lineTo(static_cast<float>(bounds.getRight()), gainY);
                        p.closeSubPath();
                        g.setColour(juce::Colours::black.withAlpha(0.32f));
                        g.fillPath(p);

                        juce::Path curve;
                        curve.startNewSubPath(static_cast<float>(bounds.getRight() - fadeOutPx), gainY);
                        curve.lineTo(static_cast<float>(bounds.getRight()), static_cast<float>(waveBounds.getBottom()));
                        g.setColour(Palette::onColour(col).withAlpha(0.85f));
                        g.strokePath(curve, juce::PathStrokeType(1.5f));

                        // Fade out handle
                        g.setColour(juce::Colour(0xff3ea2c5));
                        g.fillEllipse(static_cast<float>(bounds.getRight() - fadeOutPx - 4),
                                      static_cast<float>(bounds.getY() + 3), 7.0f, 7.0f);
                        g.setColour(Palette::onColour(col));
                        g.drawEllipse(static_cast<float>(bounds.getRight() - fadeOutPx - 4),
                                      static_cast<float>(bounds.getY() + 3), 7.0f, 7.0f, 1.0f);
                    }
                    else
                    {
                        // Subtle corner triangle hint
                        g.setColour(Palette::onColour(col).withAlpha(0.35f));
                        juce::Path tri;
                        tri.startNewSubPath(static_cast<float>(bounds.getRight() - 2),
                                            static_cast<float>(bounds.getY() + 2));
                        tri.lineTo(static_cast<float>(bounds.getRight() - 8), static_cast<float>(bounds.getY() + 2));
                        tri.lineTo(static_cast<float>(bounds.getRight() - 2), static_cast<float>(bounds.getY() + 8));
                        tri.closeSubPath();
                        g.fillPath(tri);
                    }

                    // 3. Volume Gain Line across the active sustain area
                    const bool isClipSelForGain = isClipSelected(clip.id);
                    const float lineAlpha = (isOverlapping && !isClipSelForGain) ? 0.28f : 0.60f;
                    const float lineStartX = static_cast<float>(bounds.getX() + fadeInPx);
                    const float lineEndX = static_cast<float>(bounds.getRight() - fadeOutPx);
                    if (lineEndX > lineStartX)
                    {
                        g.setColour(Palette::onColour(col).withAlpha(lineAlpha));
                        g.drawHorizontalLine(juce::roundToInt(gainY), lineStartX, lineEndX);

                        // Center gain handle (prominent on selected clip, dimmed on unselected overlapping clips)
                        const float cx = static_cast<float>(bounds.getCentreX());
                        if (cx >= lineStartX && cx <= lineEndX)
                        {
                            const float handleAlpha = (isOverlapping && !isClipSelForGain) ? 0.50f : 1.0f;
                            g.setColour(juce::Colour(0xff2d3139).withAlpha(handleAlpha));
                            g.fillRoundedRectangle(cx - 6.0f, gainY - 3.5f, 12.0f, 7.0f, 2.0f);
                            g.setColour((isClipSelForGain ? juce::Colour(0xff7dd3fc) : juce::Colour(0xff3ea2c5)).withAlpha(handleAlpha));
                            g.drawRoundedRectangle(cx - 6.0f, gainY - 3.5f, 12.0f, 7.0f, 2.0f, isClipSelForGain ? 1.5f : 1.2f);
                        }
                    }
                }

                // Selection / Overlap border
                const bool isSelected = isClipSelected(clip.id);

                if (isSelected)
                {
                    g.setColour(Palette::onColour(col).withAlpha(0.35f));
                    g.drawRoundedRectangle(fBounds.expanded(1.5f), clipRadius + 1.0f, 2.0f);
                    g.setColour(Palette::onColour(col));
                    g.drawRoundedRectangle(fBounds, clipRadius, 2.0f);
                    if (isOverlapping)
                    {
                        g.setColour(juce::Colour(0xfff59e0b).withAlpha(0.8f));
                        g.drawRoundedRectangle(fBounds.expanded(1.0f), clipRadius + 0.5f, 1.0f);
                    }
                }
                else if (isOverlapping)
                {
                    g.setColour(juce::Colour(0xfff59e0b)); // warm amber overlap outline
                    g.drawRoundedRectangle(fBounds, clipRadius, 2.0f);
                }
                else
                {
                    g.setColour(juce::Colour(0xff141418).withAlpha(0.75f));
                    g.drawRoundedRectangle(fBounds, clipRadius, 1.1f);
                }
            }

            // Draw Overlap / Crossfade regions and badges on track t (when Auto-Crossfade is enabled)
            const int trackLaneY = trackRowY(t);
            if (trackLaneY >= 0 && song_.autoCrossfadeEnabled())
            for (const auto& seg : overlapSegments)
            {
                const int ox = juce::roundToInt(seg.startStep * static_cast<double>(stepWidth_));
                const int ow =
                    std::max(2, juce::roundToInt((seg.endStep - seg.startStep) * static_cast<double>(stepWidth_)));
                const int oy = trackLaneY;
                const int oh = trackHeight_;

                if (ow <= 2)
                    continue;

                const auto oBounds = juce::Rectangle<int>(ox, oy + 2, ow, oh - 4);

                // 1. Shaded crossfade background
                g.setColour(juce::Colour(0x35f59e0b)); // amber crossfade tint
                g.fillRoundedRectangle(oBounds.toFloat(), 3.0f);

                // 2. Crossfade 'X' curves
                juce::Path pXFade1, pXFade2;
                pXFade1.startNewSubPath(static_cast<float>(oBounds.getX()), static_cast<float>(oBounds.getY() + 3));
                pXFade1.lineTo(static_cast<float>(oBounds.getRight()), static_cast<float>(oBounds.getBottom() - 3));

                pXFade2.startNewSubPath(static_cast<float>(oBounds.getX()),
                                        static_cast<float>(oBounds.getBottom() - 3));
                pXFade2.lineTo(static_cast<float>(oBounds.getRight()), static_cast<float>(oBounds.getY() + 3));

                g.setColour(juce::Colour(0xbbf59e0b));
                g.strokePath(pXFade1, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved));
                g.strokePath(pXFade2, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved));

                // 3. Vertical boundary lines
                g.setColour(juce::Colour(0xfff59e0b));
                g.drawVerticalLine(oBounds.getX(), static_cast<float>(oBounds.getY()),
                                   static_cast<float>(oBounds.getBottom()));
                g.drawVerticalLine(oBounds.getRight(), static_cast<float>(oBounds.getY()),
                                   static_cast<float>(oBounds.getBottom()));

                // 4. Overlap Badge: e.g. [2 Clips] or [2x]
                const juce::String badgeText = juce::String::formatted("%d Clips", seg.clipCount);
                g.setFont(Typography::bold(9.5f));
                const int textW = juce::roundToInt(g.getCurrentFont().getStringWidthFloat(badgeText));
                const int badgeW = textW + 12;
                const int badgeH = 15;

                if (ow >= badgeW + 4 && oh >= 24)
                {
                    const int badgeX = oBounds.getCentreX() - badgeW / 2;
                    const int badgeY = oBounds.getY() + 2;
                    const auto badgeRect =
                        juce::Rectangle<float>(static_cast<float>(badgeX), static_cast<float>(badgeY),
                                               static_cast<float>(badgeW), static_cast<float>(badgeH));

                    // Crimson pill badge
                    g.setColour(juce::Colour(0xffe11d48));
                    g.fillRoundedRectangle(badgeRect, 3.5f);
                    g.setColour(juce::Colours::white);
                    g.drawRoundedRectangle(badgeRect, 3.5f, 1.0f);

                    g.setColour(juce::Colours::white);
                    g.drawText(badgeText, badgeRect, juce::Justification::centred, false);
                }
                else if (ow >= 18 && oh >= 20)
                {
                    const juce::String shortText = juce::String(seg.clipCount) + "x";
                    const int badgeW = 20;
                    const int badgeX = oBounds.getCentreX() - badgeW / 2;
                    const int badgeY = oBounds.getY() + 2;
                    const auto badgeRect = juce::Rectangle<float>(
                        static_cast<float>(badgeX), static_cast<float>(badgeY), static_cast<float>(badgeW), 13.0f);

                    g.setColour(juce::Colour(0xffe11d48));
                    g.fillRoundedRectangle(badgeRect, 3.0f);
                    g.setColour(juce::Colours::white);
                    g.drawRoundedRectangle(badgeRect, 3.0f, 1.0f);
                    g.setFont(Typography::micro(true));
                    g.drawText(shortText, badgeRect, juce::Justification::centred, false);
                }
            }

            // Track-level automation envelope overlay (Volume, Pan, or Aux FX Send)
            if (trackLaneY >= 0 && track.visibleEnvelope != TrackEnvelopeType::None)
            {
                const int laneY = trackLaneY;
                const auto& pts = (drag_.active && drag_.mode == DragMode::TrackAutoNode && autoDragTrack_ == t)
                                      ? autoDragPoints_
                                      : ((track.visibleEnvelope == TrackEnvelopeType::Volume)
                                             ? track.volumeAutomation
                                             : ((track.visibleEnvelope == TrackEnvelopeType::Pan) ? track.panAutomation
                                                                                                  : track.fxAutomation));
                const juce::Colour envCol = (track.visibleEnvelope == TrackEnvelopeType::Volume)
                                                ? juce::Colour(0xff38bdf8)
                                                : ((track.visibleEnvelope == TrackEnvelopeType::Pan)
                                                       ? juce::Colour(0xffc084fc)
                                                       : juce::Colour(0xff34d399));
                if (!pts.empty())
                {
                    auto valToY = [&](float val) -> float {
                        float norm = 0.5f;
                        if (track.visibleEnvelope == TrackEnvelopeType::Volume)
                            norm = std::clamp(val, 0.0f, 2.0f) * 0.5f;
                        else if (track.visibleEnvelope == TrackEnvelopeType::Pan)
                            norm = (std::clamp(val, -1.0f, 1.0f) + 1.0f) * 0.5f;
                        else
                            norm = std::clamp(val, 0.0f, 1.0f);
                        return static_cast<float>(laneY + 4) + static_cast<float>(trackHeight_ - 8) * (1.0f - norm);
                    };

                    juce::Path trkPath;
                    for (std::size_t pi = 0; pi < pts.size(); ++pi)
                    {
                        const float px = static_cast<float>(stepToX(pts[pi].position));
                        const float py = valToY(pts[pi].value);
                        if (pi == 0)
                            trkPath.startNewSubPath(px, py);
                        else
                            trkPath.lineTo(px, py);
                    }
                    g.setColour(envCol.withAlpha(0.9f));
                    g.strokePath(trkPath, juce::PathStrokeType(2.0f));

                    for (const auto& pt : pts)
                    {
                        const float px = static_cast<float>(stepToX(pt.position));
                        const float py = valToY(pt.value);
                        g.setColour(envCol);
                        g.fillEllipse(px - 4.0f, py - 4.0f, 8.0f, 8.0f);
                        g.setColour(Palette::onColour(envCol));
                        g.drawEllipse(px - 4.0f, py - 4.0f, 8.0f, 8.0f, 1.2f);
                    }
                }
            }
        }
    }

    // Live growing recording clip + waveform preview
    if (liveRecording_.active && liveRecording_.trackIndex >= 0 && liveRecording_.lengthSteps > 0.0)
    {
        const auto rBounds = clipBounds(liveRecording_.trackIndex, liveRecording_.startStep, liveRecording_.lengthSteps)
                                 .reduced(1, 2);
        if (rBounds.getWidth() >= 2 && rBounds.getHeight() >= 4)
        {
            const auto rf = rBounds.toFloat();
            g.setColour(juce::Colour(0xff7f1d1d).withAlpha(0.78f));
            g.fillRoundedRectangle(rf, 6.0f);

            // Live MIDI notes drawn in real time while recording a MIDI track
            if (!liveRecording_.midiNotes.empty() && liveRecording_.lengthSteps > 1e-6)
            {
                const auto noteBounds = rBounds.reduced(3, 5);
                int minN = 127;
                int maxN = 0;
                for (const auto& mn : liveRecording_.midiNotes)
                {
                    minN = std::min(minN, static_cast<int>(mn.note));
                    maxN = std::max(maxN, static_cast<int>(mn.note));
                }
                if (maxN - minN < 12)
                {
                    const int mid = (minN + maxN) / 2;
                    minN = std::max(0, mid - 6);
                    maxN = std::min(127, mid + 6);
                }
                const float pitchSpan = static_cast<float>(std::max(1, maxN - minN + 1));
                const float noteH = std::clamp(static_cast<float>(noteBounds.getHeight()) / pitchSpan, 2.5f, 6.0f);
                const float innerW = static_cast<float>(std::max(1, noteBounds.getWidth()));
                const float innerX = static_cast<float>(noteBounds.getX());
                const float botY = static_cast<float>(noteBounds.getBottom());
                const float availH = std::max(1.0f, static_cast<float>(noteBounds.getHeight()) - noteH);

                g.saveState();
                g.reduceClipRegion(noteBounds);
                g.setColour(Palette::ink().withAlpha(0.92f));
                for (const auto& mn : liveRecording_.midiNotes)
                {
                    const double rel0 = mn.startStep;
                    const double rel1 = rel0 + std::max(0.125, mn.lengthSteps);
                    if (rel1 <= 0.0 || rel0 >= liveRecording_.lengthSteps)
                        continue;
                    const float x0 = innerX + static_cast<float>(std::clamp(rel0 / liveRecording_.lengthSteps, 0.0, 1.0)) * innerW;
                    const float x1 = innerX + static_cast<float>(std::clamp(rel1 / liveRecording_.lengthSteps, 0.0, 1.0)) * innerW;
                    const float normPitch = static_cast<float>(mn.note - minN) / pitchSpan;
                    const float ny = botY - normPitch * availH - noteH;
                    g.fillRoundedRectangle(x0, ny, std::max(2.5f, x1 - x0), noteH, 1.2f);
                }
                g.restoreState();
            }

            // Live waveform drawn from captured peak buckets
            const auto& peaks = liveRecording_.peaks;
            if (!peaks.empty())
            {
                const auto waveBounds = rBounds.reduced(2, 5);
                const float midY = static_cast<float>(waveBounds.getCentreY());
                const float maxAmp = std::max(2.0f, static_cast<float>(waveBounds.getHeight()) * 0.46f);
                const int w = std::max(1, waveBounds.getWidth());
                const std::size_t numPeaks = peaks.size();

                g.setColour(juce::Colour(0xfffca5a5).withAlpha(0.92f));
                for (int px = 0; px < w; ++px)
                {
                    const std::size_t idx0 = (static_cast<std::size_t>(px) * numPeaks) / static_cast<std::size_t>(w);
                    const std::size_t idx1 = std::max(
                        idx0 + 1,
                        ((static_cast<std::size_t>(px) + 1) * numPeaks) / static_cast<std::size_t>(w));
                    float pk = 0.0f;
                    for (std::size_t k = idx0; k < std::min(idx1, numPeaks); ++k)
                        pk = std::max(pk, peaks[k]);
                    const float h = std::max(1.0f, std::min(1.0f, pk * waveformDisplayGain_) * maxAmp);
                    g.drawVerticalLine(waveBounds.getX() + px, midY - h, midY + h);
                }
            }

            g.setColour(juce::Colour(0xffef4444));
            g.drawRoundedRectangle(rf, 6.0f, 1.5f);

            if (rBounds.getWidth() >= 34)
            {
                const auto badge = juce::Rectangle<float>(rf.getX() + 4.0f, rf.getY() + 3.0f, 28.0f, 13.0f);
                g.setColour(juce::Colour(0xffdc2626));
                g.fillRoundedRectangle(badge, 3.0f);
                g.setColour(juce::Colours::white);
                g.setFont(Typography::micro(true));
                g.drawText("REC", badge, juce::Justification::centred, false);
            }
        }
    }

    // Paint tool live clip preview
    if (drag_.active && drag_.mode == DragMode::PaintClip && paintTrack_ >= 0 && paintCurrentLen_ > 0.0)
    {
        const auto pBounds = clipBounds(paintTrack_, paintCurrentStart_, paintCurrentLen_).reduced(2, 3);
        const SampleId paintSid = song_.patternTrackSample(patternId_, paintTrack_);
        const auto& paintTrk = pat->tracks[static_cast<std::size_t>(paintTrack_)];
        const juce::Colour pCol = (paintTrk.colorArgb != 0)
                                      ? juce::Colour(paintTrk.colorArgb)
                                      : (paintSid.isValid() ? sampleColour(paintSid) : Palette::accent);
        g.setColour(pCol.withAlpha(0.42f));
        g.fillRoundedRectangle(pBounds.toFloat(), 7.5f);
        g.setColour(Palette::onColour(pCol).withAlpha(0.85f));
        g.drawRoundedRectangle(pBounds.toFloat(), 7.5f, 1.8f);
    }

    // Split tool live blade guide line
    if (editTool_ == EditTool::Split && splitHoverTrack_ >= 0 && splitHoverStep_ >= 0.0)
    {
        const int sy = trackRowY(splitHoverTrack_);
        if (sy >= 0)
        {
            const int sx = stepToX(splitHoverStep_);
            g.setColour(juce::Colour(0xfff43f5e));
            g.drawVerticalLine(sx, static_cast<float>(sy), static_cast<float>(sy + trackHeight_));
            g.drawVerticalLine(sx + 1, static_cast<float>(sy), static_cast<float>(sy + trackHeight_));
        }
    }
    else if (lastClickedStepOnClip_ >= 0.0 && !selectedClips_.empty())
    {
        // Subtle split target indicator on the selected clip where the user clicked
        const int sx = stepToX(lastClickedStepOnClip_);
        g.setColour(Palette::ink().withAlpha(0.45f));
        g.drawVerticalLine(sx, static_cast<float>(kRulerHeight), static_cast<float>(totalHeight));
    }

    // Clip-edge magnetic alignment guide line across tracks
    if (drag_.active && alignGuideStep_ >= 0.0)
    {
        const float gx = static_cast<float>(stepToX(alignGuideStep_)) + 0.5f;
        const float topY = static_cast<float>(kRulerHeight);
        const float botY = static_cast<float>(totalHeight);
        const juce::Colour guideCol(0xff38bdf8);

        // Soft outer glow
        g.setColour(guideCol.withAlpha(0.22f));
        g.drawLine(gx, topY, gx, botY, 4.0f);

        // Crisp dashed alignment line
        g.setColour(guideCol.withAlpha(0.95f));
        const float dashLengths[2] = {5.0f, 3.0f};
        g.drawDashedLine(juce::Line<float>(gx, topY, gx, botY), dashLengths, 2, 1.4f);

        // Small diamond indicator at ruler bottom edge
        juce::Path diamond;
        diamond.startNewSubPath(gx, topY - 4.0f);
        diamond.lineTo(gx + 4.0f, topY);
        diamond.lineTo(gx, topY + 4.0f);
        diamond.lineTo(gx - 4.0f, topY);
        diamond.closeSubPath();
        g.fillPath(diamond);
    }

    // Active grid cursor / target cell (for paste and new clip insertion)
    if (cursorTrack_ >= 0 && cursorTrack_ < numTracks && cursorStep_ >= 0 && selectedClips_.empty())
    {
        const int cy = trackRowY(cursorTrack_);
        if (cy >= 0)
        {
            const int cx = stepToX(cursorStep_);
            const int cw = std::max(stepToX(cursorStep_ + effectiveGridSnapSteps()) - cx, 6);
            const auto cellRect = juce::Rectangle<float>(static_cast<float>(cx + 1), static_cast<float>(cy + 1),
                                                         static_cast<float>(cw - 2), static_cast<float>(trackHeight_ - 2));

            g.setColour(Palette::accent.withAlpha(0.12f));
            g.fillRoundedRectangle(cellRect, 3.0f);
            g.setColour(Palette::accent.withAlpha(0.75f));
            g.drawRoundedRectangle(cellRect, 3.0f, 1.5f);
        }
    }

    // 4. Playhead (sleek silver-white vertical line with subtle drop shadow + metallic cap)
    if (playheadStep_ >= 0.0)
    {
        const float px = static_cast<float>(stepToX(playheadStep_));
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.drawLine(px + 1.2f, static_cast<float>(kRulerHeight), px + 1.2f, static_cast<float>(totalHeight), 1.5f);

        g.setColour(Palette::tone(0xffe8e8f0).withAlpha(0.95f));
        g.drawLine(px, static_cast<float>(kRulerHeight), px, static_cast<float>(totalHeight), 1.5f);
    }

    // 5. Drag & Drop Highlight
    if (dragHoverTrack_ >= 0)
    {
        if (dragHoverTrack_ < numTracks)
        {
            const int y = trackRowY(dragHoverTrack_);
            if (y >= 0)
            {
                g.setColour(Palette::accent.withAlpha(0.18f));
                g.fillRect(0, y, renderWidth, trackHeight_);
                g.setColour(Palette::accent.withAlpha(0.85f));
                g.drawRect(0.0f, static_cast<float>(y), static_cast<float>(renderWidth), static_cast<float>(trackHeight_),
                           1.5f);

                if (dragHoverStep_ >= 0)
                {
                    const int hx = stepToX(dragHoverStep_);
                    const int hw = std::max(stepToX(dragHoverStep_ + effectiveGridSnapSteps()) - hx, stepWidth());
                    auto dropBox = juce::Rectangle<int>(hx + 2, y + 3, hw - 4, trackHeight_ - 6);
                    g.setColour(Palette::accent.withAlpha(0.35f));
                    g.fillRoundedRectangle(dropBox.toFloat(), 4.0f);
                    g.setColour(Palette::accent);
                    g.drawRoundedRectangle(dropBox.toFloat(), 4.0f, 1.5f);
                }
            }
        }
        else
        {
            const int y = totalHeight;
            g.setColour(Palette::accent.withAlpha(0.20f));
            g.fillRect(0, y, renderWidth, trackHeight_);
            g.setColour(Palette::accent.withAlpha(0.85f));
            g.drawRect(0.0f, static_cast<float>(y), static_cast<float>(renderWidth), static_cast<float>(trackHeight_),
                       1.5f);

            juce::String dropLabel = "+ Drop here to create new track";
            int labelX = 12;

            if (dragHoverStep_ >= 0)
            {
                const int hx = stepToX(dragHoverStep_);
                const int hw = std::max(14, std::max(stepToX(dragHoverStep_ + effectiveGridSnapSteps()) - hx, stepWidth()));
                auto dropBox = juce::Rectangle<int>(hx + 2, y + 3, std::max(10, hw - 4), trackHeight_ - 6);

                // Vertical alignment guide from ruler down to the new track row
                g.setColour(Palette::accent.withAlpha(0.75f));
                g.drawVerticalLine(hx, static_cast<float>(kRulerHeight), static_cast<float>(y + trackHeight_));

                // Highlighted horizontal placement box matching existing-track drop indicator
                g.setColour(Palette::accent.withAlpha(0.35f));
                g.fillRoundedRectangle(dropBox.toFloat(), 4.0f);
                g.setColour(Palette::accent);
                g.drawRoundedRectangle(dropBox.toFloat(), 4.0f, 1.5f);

                const int bar = (dragHoverStep_ / kStepsPerBar) + 1;
                const int beat = ((dragHoverStep_ % kStepsPerBar) / kStepsPerBeat) + 1;
                dropLabel = "+ New Track @ Bar " + juce::String(bar) + "." + juce::String(beat);
                labelX = std::clamp(hx + hw + 8, 12, std::max(12, renderWidth - 220));
            }

            g.setColour(Palette::accent);
            g.setFont(Typography::bold(13.0f));
            g.drawText(dropLabel, labelX, y, std::max(80, renderWidth - labelX - 12), trackHeight_,
                       juce::Justification::centredLeft);
        }
    }

    // Marquee selection box
    if (isMarquee_)
    {
        const auto mr = juce::Rectangle<int>::leftTopRightBottom(
            std::min(marqueeStart_.x, marqueeEnd_.x), std::min(marqueeStart_.y, marqueeEnd_.y),
            std::max(marqueeStart_.x, marqueeEnd_.x), std::max(marqueeStart_.y, marqueeEnd_.y));
        g.setColour(Palette::accent.withAlpha(0.18f));
        g.fillRect(mr);
        g.setColour(Palette::accent.withAlpha(0.9f));
        g.drawRect(mr.toFloat(), 1.0f);
    }

    // Empty-state onboarding hint when the timeline has no clips yet
    bool hasAnyClips = false;
    for (const auto& trk : pat->tracks)
    {
        if (!trk.clips.empty())
        {
            hasAnyClips = true;
            break;
        }
    }
    onboardingExplorerRect_ = {};
    onboardingAddTrackRect_ = {};
    if (!hasAnyClips && !liveRecording_.active && dragHoverTrack_ < 0)
    {
        const auto textFont = Typography::label(false);
        const auto linkFont = Typography::label(true);
        auto measure = [](const juce::Font& f, const juce::String& s) {
            return static_cast<int>(std::ceil(juce::GlyphArrangement::getStringWidth(f, s)));
        };

        const juce::String s1 = "Open ";
        const juce::String link1 = "Explorer";
        const juce::String s2 = " to browse & drag audio loops, or click ";
        const juce::String s2Wrap = " to browse & drag audio loops,";
        const juce::String s3Wrap = "or click ";
        const juce::String link2 = "+ Track";
        const juce::String s4 = " to add an Audio or MIDI track";

        constexpr int kPillPadX = 7;
        const int wS1 = measure(textFont, s1);
        const int wL1 = measure(linkFont, link1) + kPillPadX * 2;
        const int wS2 = measure(textFont, s2);
        const int wL2 = measure(linkFont, link2) + kPillPadX * 2;
        const int wS4 = measure(textFont, s4);

        const int singleLineW = wS1 + wL1 + wS2 + wL2 + wS4 + 32;
        const auto visBounds = g.getClipBounds();
        const int maxAvailW = std::max(260, visBounds.getWidth() - 40);
        const bool twoLines = singleLineW > maxAvailW;

        const int line1W = wS1 + wL1 + measure(textFont, s2Wrap);
        const int line2W = measure(textFont, s3Wrap) + wL2 + wS4;
        const int hintW = twoLines ? std::min(std::max(line1W, line2W) + 32, maxAvailW) : singleLineW;
        const int hintH = twoLines ? 62 : 44;
        const int hintY = std::max(kRulerHeight + 24, visBounds.getY() + visBounds.getHeight() / 2 - hintH / 2);
        const int hintX = visBounds.getX() + (visBounds.getWidth() - hintW) / 2;
        const juce::Rectangle<int> hintRect(hintX, hintY, hintW, hintH);

        g.setColour(Palette::surface.withAlpha(0.82f));
        g.fillRoundedRectangle(hintRect.toFloat(), 6.0f);
        g.setColour(Palette::gridLine.withAlpha(0.65f));
        g.drawRoundedRectangle(hintRect.toFloat(), 6.0f, 1.0f);

        auto drawLinkPill = [&](const juce::Rectangle<int>& r, const juce::String& label, bool hovered)
        {
            g.setColour(Palette::accent.withAlpha(hovered ? 0.30f : 0.14f));
            g.fillRoundedRectangle(r.toFloat(), 4.0f);
            g.setColour(Palette::accent.withAlpha(hovered ? 0.95f : 0.50f));
            g.drawRoundedRectangle(r.toFloat(), 4.0f, hovered ? 1.4f : 1.0f);
            g.setColour(hovered ? Palette::ink() : Palette::accent);
            g.setFont(linkFont);
            g.drawText(label, r, juce::Justification::centred, false);
        };

        const int rowH = 22;
        if (!twoLines)
        {
            int curX = hintRect.getX() + (hintRect.getWidth() - (wS1 + wL1 + wS2 + wL2 + wS4)) / 2;
            const int rowY = hintRect.getY() + (hintRect.getHeight() - rowH) / 2;

            g.setFont(textFont);
            g.setColour(Palette::textDim);
            g.drawText(s1, curX, rowY, wS1, rowH, juce::Justification::centredLeft, false);
            curX += wS1;

            onboardingExplorerRect_ = {curX, rowY, wL1, rowH};
            drawLinkPill(onboardingExplorerRect_, link1, hoveredOnboardingLink_ == 1);
            curX += wL1;

            g.setFont(textFont);
            g.setColour(Palette::textDim);
            g.drawText(s2, curX, rowY, wS2, rowH, juce::Justification::centredLeft, false);
            curX += wS2;

            onboardingAddTrackRect_ = {curX, rowY, wL2, rowH};
            drawLinkPill(onboardingAddTrackRect_, link2, hoveredOnboardingLink_ == 2);
            curX += wL2;

            g.setFont(textFont);
            g.setColour(Palette::textDim);
            g.drawText(s4, curX, rowY, wS4, rowH, juce::Justification::centredLeft, false);
        }
        else
        {
            const int wS2W = measure(textFont, s2Wrap);
            const int wS3W = measure(textFont, s3Wrap);
            const int y1 = hintRect.getY() + 8;
            const int y2 = hintRect.getY() + 33;

            int x1 = hintRect.getX() + (hintRect.getWidth() - (wS1 + wL1 + wS2W)) / 2;
            g.setFont(textFont);
            g.setColour(Palette::textDim);
            g.drawText(s1, x1, y1, wS1, rowH, juce::Justification::centredLeft, false);
            x1 += wS1;
            onboardingExplorerRect_ = {x1, y1, wL1, rowH};
            drawLinkPill(onboardingExplorerRect_, link1, hoveredOnboardingLink_ == 1);
            x1 += wL1;
            g.setFont(textFont);
            g.setColour(Palette::textDim);
            g.drawText(s2Wrap, x1, y1, wS2W, rowH, juce::Justification::centredLeft, false);

            int x2 = hintRect.getX() + (hintRect.getWidth() - (wS3W + wL2 + wS4)) / 2;
            g.setFont(textFont);
            g.setColour(Palette::textDim);
            g.drawText(s3Wrap, x2, y2, wS3W, rowH, juce::Justification::centredLeft, false);
            x2 += wS3W;
            onboardingAddTrackRect_ = {x2, y2, wL2, rowH};
            drawLinkPill(onboardingAddTrackRect_, link2, hoveredOnboardingLink_ == 2);
            x2 += wL2;
            g.setFont(textFont);
            g.setColour(Palette::textDim);
            g.drawText(s4, x2, y2, wS4, rowH, juce::Justification::centredLeft, false);
        }
    }

    // 6. Floating HUD badge when dragging envelope handles or clip
    if (drag_.active && !dragTooltipText_.isEmpty())
    {
        g.setFont(Typography::small(true));
        const int textW = g.getCurrentFont().getStringWidth(dragTooltipText_) + 18;
        constexpr int textH = 22;
        const int badgeX = std::clamp(dragCurrentMousePos_.x - textW / 2, 4, getWidth() - textW - 4);
        const int badgeY = std::max(kRulerHeight + 4, dragCurrentMousePos_.y - 30);

        g.setColour(Palette::tone(0xff181a1f).withAlpha(0.94f));
        g.fillRoundedRectangle(static_cast<float>(badgeX), static_cast<float>(badgeY), static_cast<float>(textW),
                               static_cast<float>(textH), 4.0f);
        g.setColour(Palette::accent);
        g.drawRoundedRectangle(static_cast<float>(badgeX), static_cast<float>(badgeY), static_cast<float>(textW),
                               static_cast<float>(textH), 4.0f, 1.2f);
        g.setColour(Palette::ink());
        g.drawText(dragTooltipText_, badgeX, badgeY, textW, textH, juce::Justification::centred);
    }
}

void PatternGrid::mouseDown(const juce::MouseEvent& e)
{
    dragCurrentMousePos_ = e.getPosition();

    if (!e.mods.isRightButtonDown())
    {
        if (onboardingExplorerRect_.contains(e.getPosition()))
        {
            hoveredOnboardingLink_ = 0;
            if (onOnboardingExplorerHover)
                onOnboardingExplorerHover(false);
            if (onOnboardingExplorerClicked)
                onOnboardingExplorerClicked();
            repaint();
            return;
        }
        if (onboardingAddTrackRect_.contains(e.getPosition()))
        {
            hoveredOnboardingLink_ = 0;
            if (onOnboardingAddTrackHover)
                onOnboardingAddTrackHover(false);
            if (onOnboardingAddTrackClicked)
                onOnboardingAddTrackClicked();
            repaint();
            return;
        }
    }

    if (e.mods.isRightButtonDown() && e.getPosition().y >= kRulerHeight)
    {
        const auto* patForRClick = song_.findPattern(patternId_);
        const int rClickTrack = yToTrack(e.getPosition().y);

        // 1. Right-click directly on a Track Automation Envelope point -> delete that point
        if (patForRClick != nullptr && rClickTrack >= 0 && rClickTrack < static_cast<int>(patForRClick->tracks.size()))
        {
            const auto& trkObj = patForRClick->tracks[static_cast<std::size_t>(rClickTrack)];
            if (trkObj.visibleEnvelope != TrackEnvelopeType::None)
            {
                auto pts = (trkObj.visibleEnvelope == TrackEnvelopeType::Volume)
                               ? trkObj.volumeAutomation
                               : ((trkObj.visibleEnvelope == TrackEnvelopeType::Pan) ? trkObj.panAutomation
                                                                                     : trkObj.fxAutomation);
                const int laneY = trackRowY(rClickTrack);
                for (std::size_t pi = 0; pi < pts.size(); ++pi)
                {
                    const int px = stepToX(pts[pi].position);
                    float norm = 0.5f;
                    if (trkObj.visibleEnvelope == TrackEnvelopeType::Volume)
                        norm = std::clamp(pts[pi].value, 0.0f, 2.0f) * 0.5f;
                    else if (trkObj.visibleEnvelope == TrackEnvelopeType::Pan)
                        norm = (std::clamp(pts[pi].value, -1.0f, 1.0f) + 1.0f) * 0.5f;
                    else
                        norm = std::clamp(pts[pi].value, 0.0f, 1.0f);
                    const int py = laneY + 4 + juce::roundToInt(static_cast<float>(trackHeight_ - 8) * (1.0f - norm));
                    if (std::abs(e.getPosition().x - px) <= 8 && std::abs(e.getPosition().y - py) <= 8)
                    {
                        pts.erase(pts.begin() + static_cast<std::ptrdiff_t>(pi));
                        if (pts.size() < 2)
                            pts.clear();
                        listener_.trackAutomationChanged(rClickTrack, trkObj.visibleEnvelope, std::move(pts));
                        repaint();
                        return;
                    }
                }
            }
        }

        // 2. Right-click directly on a Clip Multi-Point Envelope point -> delete that point (audio clips only)
        if (const Clip* clipEnvRClick = findClipAt(e.getPosition());
            clipEnvRClick != nullptr && !clipEnvRClick->isMidi())
        {
            if (patForRClick != nullptr && rClickTrack >= 0 && rClickTrack < static_cast<int>(patForRClick->tracks.size()) &&
                (!clipEnvRClick->volumeEnvelope.empty() || !clipEnvRClick->panEnvelope.empty()))
            {
                const double sp = std::max(0.1, clipSpan(*clipEnvRClick, rClickTrack));
                const auto bounds = clipWaveBounds(clipBounds(rClickTrack, clipEnvRClick->startStep, sp).reduced(2, 3));

                for (std::size_t pi = 0; pi < clipEnvRClick->volumeEnvelope.size(); ++pi)
                {
                    const int px = bounds.getX() + juce::roundToInt(clipEnvRClick->volumeEnvelope[pi].position * static_cast<double>(bounds.getWidth()));
                    const float vNorm = std::clamp(clipEnvRClick->volumeEnvelope[pi].value, 0.0f, 2.0f) * 0.5f;
                    const int py = bounds.getY() + 3 + juce::roundToInt(static_cast<float>(bounds.getHeight() - 6) * (1.0f - vNorm));
                    if (std::abs(e.getPosition().x - px) <= 8 && std::abs(e.getPosition().y - py) <= 8)
                    {
                        auto pts = clipEnvRClick->volumeEnvelope;
                        pts.erase(pts.begin() + static_cast<std::ptrdiff_t>(pi));
                        if (pts.size() < 2)
                            pts.clear();
                        listener_.clipVolumeEnvelopeChanged(clipEnvRClick->id, std::move(pts));
                        repaint();
                        return;
                    }
                }

                for (std::size_t pi = 0; pi < clipEnvRClick->panEnvelope.size(); ++pi)
                {
                    const int px = bounds.getX() + juce::roundToInt(clipEnvRClick->panEnvelope[pi].position * static_cast<double>(bounds.getWidth()));
                    const float pNorm = (std::clamp(clipEnvRClick->panEnvelope[pi].value, -1.0f, 1.0f) + 1.0f) * 0.5f;
                    const int py = bounds.getY() + 3 + juce::roundToInt(static_cast<float>(bounds.getHeight() - 6) * (1.0f - pNorm));
                    if (std::abs(e.getPosition().x - px) <= 8 && std::abs(e.getPosition().y - py) <= 8)
                    {
                        auto pts = clipEnvRClick->panEnvelope;
                        pts.erase(pts.begin() + static_cast<std::ptrdiff_t>(pi));
                        if (pts.size() < 2)
                            pts.clear();
                        listener_.clipPanEnvelopeChanged(clipEnvRClick->id, std::move(pts));
                        repaint();
                        return;
                    }
                }
            }
        }

        if (const Clip* clip = findClipAt(e.getPosition()))
        {
            const ClipId cid = clip->id;
            if (!isClipSelected(cid))
            {
                setSelectedClip(cid);
                listener_.clipClicked(cid);
            }

            const float curGain = clip->gain;
            const float curFadeIn = clip->fadeInSteps;
            const float curFadeOut = clip->fadeOutSteps;
            const int curTranspose = clip->transposeSemitones;
            const bool isMidiClip = clip->isMidi();
            const bool multi = (isClipSelected(cid) && selectedClips_.size() > 1);
            const double clickStep = xToStep(e.getPosition().x);

            juce::PopupMenu m;
            if (!isMidiClip)
            {
                juce::PopupMenu volMenu;
                volMenu.addItem(101, "0.0 dB (100%)", true, std::abs(curGain - 1.0f) < 0.01f);
                volMenu.addItem(102, "+3.0 dB (141%)", true, std::abs(curGain - 1.41f) < 0.05f);
                volMenu.addItem(103, "+6.0 dB (200%)", true, std::abs(curGain - 2.0f) < 0.05f);
                volMenu.addItem(104, "-3.0 dB (71%)", true, std::abs(curGain - 0.71f) < 0.05f);
                volMenu.addItem(105, "-6.0 dB (50%)", true, std::abs(curGain - 0.50f) < 0.05f);
                volMenu.addItem(106, "-12.0 dB (25%)", true, std::abs(curGain - 0.25f) < 0.05f);
                volMenu.addItem(107, "Mute Clip (0%)", true, curGain < 0.01f);
                m.addSubMenu("Volume Gain", volMenu);

                juce::PopupMenu transposeMenu;
                transposeMenu.addItem(401, "Transpose Up (+1 st) [+]", true, false);
                transposeMenu.addItem(402, "Transpose Down (-1 st) [-]", true, false);
                transposeMenu.addSeparator();
                transposeMenu.addItem(412, "+12 st (Octave Up)", true, curTranspose == 12);
                transposeMenu.addItem(407, "+7 st (Fifth Up)", true, curTranspose == 7);
                transposeMenu.addItem(405, "+5 st (Fourth Up)", true, curTranspose == 5);
                transposeMenu.addItem(404, "+4 st (Major 3rd)", true, curTranspose == 4);
                transposeMenu.addItem(403, "+3 st (Minor 3rd)", true, curTranspose == 3);
                transposeMenu.addItem(400, "0 st (Original Pitch)", true, curTranspose == 0);
                transposeMenu.addItem(423, "-3 st (Minor 3rd)", true, curTranspose == -3);
                transposeMenu.addItem(424, "-4 st (Major 3rd)", true, curTranspose == -4);
                transposeMenu.addItem(425, "-5 st (Fourth Down)", true, curTranspose == -5);
                transposeMenu.addItem(427, "-7 st (Fifth Down)", true, curTranspose == -7);
                transposeMenu.addItem(432, "-12 st (Octave Down)", true, curTranspose == -12);
                transposeMenu.addSeparator();
                transposeMenu.addItem(450, "Reset Transpose (0 st)", true, false);

                juce::String transposeHeader = "Transpose (Pitch)";
                if (curTranspose != 0)
                    transposeHeader += juce::String::formatted(" [%+d st]", curTranspose);
                m.addSubMenu(transposeHeader, transposeMenu);

                juce::PopupMenu envPresetMenu;
                envPresetMenu.addItem(501, "Add Volume Envelope Point Here");
                envPresetMenu.addItem(502, "Volume Preset: Fade In (Fast Curve)");
                envPresetMenu.addItem(503, "Volume Preset: Fade Out (Slow Curve)");
                envPresetMenu.addItem(504, "Volume Preset: Duck / Swell");
                envPresetMenu.addSeparator();
                envPresetMenu.addItem(505, "Pan Preset: Sweep Left -> Right");
                envPresetMenu.addItem(506, "Pan Preset: Ping-Pong L-R-L");
                envPresetMenu.addSeparator();
                envPresetMenu.addItem(508, "Reverse Multi-Point Curve(s)",
                                      !clip->volumeEnvelope.empty() || !clip->panEnvelope.empty());
                envPresetMenu.addItem(509, "Reverse Curve with Clip (Env Lock)", true, song_.envelopeLockEnabled());
                envPresetMenu.addItem(507, "Clear Multi-Point Envelopes", !clip->volumeEnvelope.empty() || !clip->panEnvelope.empty());
                m.addSubMenu("Multi-Point Envelopes", envPresetMenu);

                const bool hasClipFx = !clip->fxChain.empty();
                const bool allClipFxBypassed = hasClipFx && std::all_of(clip->fxChain.begin(), clip->fxChain.end(),
                                                                        [](const PluginSlot& s) { return s.bypassed; });
                m.addSeparator();
                m.addItem(610, "Clip FX Chain (VST3 / AU)...");
                m.addItem(611, "Bypass All Clip FX", hasClipFx, allClipFxBypassed);
            }
            m.addItem(601, "Split Clip Here / At Playhead (S)");
            m.addItem(602, "Join Selected Clips (J)", multi);
            m.addItem(5, "Reverse (Shift+R)", true, clip->reversed);
            m.addSeparator();
            if (multi)
            {
                m.addItem(2, juce::String::formatted("Cut %d Clips (Cmd+X)", static_cast<int>(selectedClips_.size())));
                m.addItem(3, juce::String::formatted("Copy %d Clips (Cmd+C)", static_cast<int>(selectedClips_.size())));
                m.addItem(
                    4, juce::String::formatted("Duplicate %d Clips (Cmd+D)", static_cast<int>(selectedClips_.size())));
                m.addItem(1, juce::String::formatted("Delete %d Clips (Del)", static_cast<int>(selectedClips_.size())));
            }
            else
            {
                m.addItem(2, "Cut Clip (Cmd+X)");
                m.addItem(3, "Copy Clip (Cmd+C)");
                m.addItem(4, "Duplicate Clip (Cmd+D)");
                m.addItem(1, "Delete Clip (Del)");
            }

            m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(
                                juce::Rectangle<int>(e.getScreenX(), e.getScreenY(), 1, 1)),
                            [this, cid, curGain, curFadeIn, curFadeOut, clickStep](int res)
                            {
                                if (res == 610)
                                {
                                    listener_.clipFxRequested(cid);
                                    return;
                                }
                                if (res == 611)
                                {
                                    listener_.clipFxBypassRequested(cid);
                                    return;
                                }
                                if (res == 601)
                                {
                                    const auto targets = (isClipSelected(cid) && selectedClips_.size() > 1)
                                                             ? selectedClips_
                                                             : std::vector<ClipId>{cid};
                                    listener_.clipSplitRequested(targets, clickStep);
                                    return;
                                }
                                if (res == 602)
                                {
                                    listener_.clipsJoinRequested(selectedClips_);
                                    return;
                                }
                                if (res >= 501 && res <= 509)
                                {
                                    if (res == 509)
                                    {
                                        listener_.envelopeLockToggleRequested();
                                        return;
                                    }
                                    if (const Clip* c = song_.findClip(patternId_, cid))
                                    {
                                        const double sp = std::max(0.1, clipSpan(*c));
                                        const double normPos = std::clamp((clickStep - c->startStep) / sp, 0.0, 1.0);
                                        if (res == 501)
                                        {
                                            auto pts = c->volumeEnvelope;
                                            if (pts.empty())
                                                pts = {{0.0, c->gain, EnvelopeCurve::Linear}, {1.0, c->gain, EnvelopeCurve::Linear}};
                                            pts.push_back({normPos, evaluateEnvelope(pts, normPos, c->gain), EnvelopeCurve::Linear});
                                            listener_.clipVolumeEnvelopeChanged(cid, std::move(pts));
                                        }
                                        else if (res == 502)
                                        {
                                            listener_.clipVolumeEnvelopeChanged(cid, {{0.0, 0.0f, EnvelopeCurve::Fast}, {1.0, c->gain, EnvelopeCurve::Linear}});
                                        }
                                        else if (res == 503)
                                        {
                                            listener_.clipVolumeEnvelopeChanged(cid, {{0.0, c->gain, EnvelopeCurve::Slow}, {1.0, 0.0f, EnvelopeCurve::Linear}});
                                        }
                                        else if (res == 504)
                                        {
                                            listener_.clipVolumeEnvelopeChanged(cid, {{0.0, c->gain, EnvelopeCurve::Slow},
                                                                                      {0.5, c->gain * 0.2f, EnvelopeCurve::Fast},
                                                                                      {1.0, c->gain, EnvelopeCurve::Linear}});
                                        }
                                        else if (res == 505)
                                        {
                                            listener_.clipPanEnvelopeChanged(cid, {{0.0, -1.0f, EnvelopeCurve::Linear}, {1.0, 1.0f, EnvelopeCurve::Linear}});
                                        }
                                        else if (res == 506)
                                        {
                                            listener_.clipPanEnvelopeChanged(cid, {{0.0, -1.0f, EnvelopeCurve::Linear},
                                                                                   {0.5, 1.0f, EnvelopeCurve::Linear},
                                                                                   {1.0, -1.0f, EnvelopeCurve::Linear}});
                                        }
                                        else if (res == 507)
                                        {
                                            listener_.clipVolumeEnvelopeChanged(cid, {});
                                            listener_.clipPanEnvelopeChanged(cid, {});
                                        }
                                        else if (res == 508)
                                        {
                                            if (!c->volumeEnvelope.empty())
                                                listener_.clipVolumeEnvelopeChanged(cid, reverseEnvelope(c->volumeEnvelope, 0.0, 1.0));
                                            if (!c->panEnvelope.empty())
                                                listener_.clipPanEnvelopeChanged(cid, reverseEnvelope(c->panEnvelope, 0.0, 1.0));
                                        }
                                    }
                                    return;
                                }
                                if (res == 1)
                                {
                                    if (isClipSelected(cid) && selectedClips_.size() > 1)
                                        listener_.clipsDeleteRequested(selectedClips_);
                                    else
                                        listener_.clipDeleteRequested(cid);
                                }
                                else if (res == 2)
                                    listener_.clipCutRequested(cid);
                                else if (res == 3)
                                    listener_.clipCopyRequested(cid);
                                else if (res == 4)
                                    listener_.clipDuplicateRequested(cid);
                                else if (res == 5)
                                {
                                    if (isClipSelected(cid) && selectedClips_.size() > 1)
                                        listener_.clipsReverseRequested(selectedClips_);
                                    else
                                        listener_.clipReverseRequested(cid);
                                }
                                else if (res == 101)
                                    listener_.clipEnvelopeChanged(cid, 1.0f, curFadeIn, curFadeOut);
                                else if (res == 102)
                                    listener_.clipEnvelopeChanged(cid, 1.41f, curFadeIn, curFadeOut);
                                else if (res == 103)
                                    listener_.clipEnvelopeChanged(cid, 2.0f, curFadeIn, curFadeOut);
                                else if (res == 104)
                                    listener_.clipEnvelopeChanged(cid, 0.71f, curFadeIn, curFadeOut);
                                else if (res == 105)
                                    listener_.clipEnvelopeChanged(cid, 0.50f, curFadeIn, curFadeOut);
                                else if (res == 106)
                                    listener_.clipEnvelopeChanged(cid, 0.25f, curFadeIn, curFadeOut);
                                else if (res == 107)
                                    listener_.clipEnvelopeChanged(cid, 0.0f, curFadeIn, curFadeOut);
                                else if (res == 201)
                                    listener_.clipEnvelopeChanged(cid, curGain, 0.0f, curFadeOut);
                                else if (res == 202)
                                    listener_.clipEnvelopeChanged(cid, curGain, 0.5f, curFadeOut);
                                else if (res == 203)
                                    listener_.clipEnvelopeChanged(cid, curGain, 1.0f, curFadeOut);
                                else if (res == 204)
                                    listener_.clipEnvelopeChanged(cid, curGain, 2.0f, curFadeOut);
                                else if (res == 205)
                                    listener_.clipEnvelopeChanged(cid, curGain, 4.0f, curFadeOut);
                                else if (res == 206)
                                    listener_.clipEnvelopeChanged(cid, curGain, 8.0f, curFadeOut);
                                else if (res == 301)
                                    listener_.clipEnvelopeChanged(cid, curGain, curFadeIn, 0.0f);
                                else if (res == 302)
                                    listener_.clipEnvelopeChanged(cid, curGain, curFadeIn, 0.5f);
                                else if (res == 303)
                                    listener_.clipEnvelopeChanged(cid, curGain, curFadeIn, 1.0f);
                                else if (res == 304)
                                    listener_.clipEnvelopeChanged(cid, curGain, curFadeIn, 2.0f);
                                else if (res == 305)
                                    listener_.clipEnvelopeChanged(cid, curGain, curFadeIn, 4.0f);
                                else if (res == 306)
                                    listener_.clipEnvelopeChanged(cid, curGain, curFadeIn, 8.0f);
                                else if (res == 401)
                                {
                                    const auto targets = (isClipSelected(cid) && selectedClips_.size() > 1)
                                                             ? selectedClips_
                                                             : std::vector<ClipId>{cid};
                                    listener_.clipsTransposeDelta(targets, 1);
                                }
                                else if (res == 402)
                                {
                                    const auto targets = (isClipSelected(cid) && selectedClips_.size() > 1)
                                                             ? selectedClips_
                                                             : std::vector<ClipId>{cid};
                                    listener_.clipsTransposeDelta(targets, -1);
                                }
                                else if (res == 400 || res == 450)
                                {
                                    const auto targets = (isClipSelected(cid) && selectedClips_.size() > 1)
                                                             ? selectedClips_
                                                             : std::vector<ClipId>{cid};
                                    listener_.clipsTransposeSet(targets, 0);
                                }
                                else if (res == 412)
                                {
                                    const auto targets = (isClipSelected(cid) && selectedClips_.size() > 1)
                                                             ? selectedClips_
                                                             : std::vector<ClipId>{cid};
                                    listener_.clipsTransposeSet(targets, 12);
                                }
                                else if (res == 407)
                                {
                                    const auto targets = (isClipSelected(cid) && selectedClips_.size() > 1)
                                                             ? selectedClips_
                                                             : std::vector<ClipId>{cid};
                                    listener_.clipsTransposeSet(targets, 7);
                                }
                                else if (res == 405)
                                {
                                    const auto targets = (isClipSelected(cid) && selectedClips_.size() > 1)
                                                             ? selectedClips_
                                                             : std::vector<ClipId>{cid};
                                    listener_.clipsTransposeSet(targets, 5);
                                }
                                else if (res == 404)
                                {
                                    const auto targets = (isClipSelected(cid) && selectedClips_.size() > 1)
                                                             ? selectedClips_
                                                             : std::vector<ClipId>{cid};
                                    listener_.clipsTransposeSet(targets, 4);
                                }
                                else if (res == 403)
                                {
                                    const auto targets = (isClipSelected(cid) && selectedClips_.size() > 1)
                                                             ? selectedClips_
                                                             : std::vector<ClipId>{cid};
                                    listener_.clipsTransposeSet(targets, 3);
                                }
                                else if (res == 423)
                                {
                                    const auto targets = (isClipSelected(cid) && selectedClips_.size() > 1)
                                                             ? selectedClips_
                                                             : std::vector<ClipId>{cid};
                                    listener_.clipsTransposeSet(targets, -3);
                                }
                                else if (res == 424)
                                {
                                    const auto targets = (isClipSelected(cid) && selectedClips_.size() > 1)
                                                             ? selectedClips_
                                                             : std::vector<ClipId>{cid};
                                    listener_.clipsTransposeSet(targets, -4);
                                }
                                else if (res == 425)
                                {
                                    const auto targets = (isClipSelected(cid) && selectedClips_.size() > 1)
                                                             ? selectedClips_
                                                             : std::vector<ClipId>{cid};
                                    listener_.clipsTransposeSet(targets, -5);
                                }
                                else if (res == 427)
                                {
                                    const auto targets = (isClipSelected(cid) && selectedClips_.size() > 1)
                                                             ? selectedClips_
                                                             : std::vector<ClipId>{cid};
                                    listener_.clipsTransposeSet(targets, -7);
                                }
                                else if (res == 432)
                                {
                                    const auto targets = (isClipSelected(cid) && selectedClips_.size() > 1)
                                                             ? selectedClips_
                                                             : std::vector<ClipId>{cid};
                                    listener_.clipsTransposeSet(targets, -12);
                                }
                            });
            return;
        }
    }

    const auto* pat = song_.findPattern(patternId_);
    const int totalSteps = pat != nullptr ? pat->lengthSteps() : kStepsPerBar;

    const float playheadPx = static_cast<float>(stepToX(playheadStep_));
    const bool isNearPlayhead =
        (playheadStep_ >= 0.0 && std::abs(static_cast<float>(e.getPosition().x) - playheadPx) <= 6.0f);

    if (e.getPosition().y < kRulerHeight)
    {
        const bool isShiftOrCmd = e.mods.isShiftDown() || e.mods.isCommandDown();
        if (isShiftOrCmd && !e.mods.isPopupMenu())
        {
            startMarquee(e.getPosition(), e.mods);
            return;
        }

        if (e.mods.isPopupMenu())
        {
            const int clickStep = snapXToGridStep(e.getPosition().x, totalSteps);
            const int hitMarkerId = hitTestMarkerInRuler(e.getPosition());

            juce::PopupMenu m;
            if (hitMarkerId >= 0)
            {
                selectedMarkerId_ = hitMarkerId;
                selectedClips_.clear();
                repaint();
                m.addItem(11, "Marker Properties...");
                m.addItem(12, "Delete Marker (Del)");
                m.addSeparator();
            }
            m.addItem(10, "Add Timeline Marker Here (M)");
            m.addSeparator();
            m.addItem(13, "Tab Loop to Next Marker Section (])", pat != nullptr && !pat->markers.empty());
            m.addItem(14, "Tab Loop to Previous Marker Section ([)", pat != nullptr && !pat->markers.empty());
            m.addSeparator();
            m.addItem(1, "Expand Loop to Full Length");
            m.addItem(2, "Loop 1 Bar");
            m.addItem(3, "Loop 2 Bars");
            m.addItem(4, "Loop 4 Bars");
            m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(
                                juce::Rectangle<int>(e.getScreenX(), e.getScreenY(), 1, 1)),
                            [this, totalSteps, clickStep, hitMarkerId](int result)
                            {
                                if (result == 10)
                                {
                                    listener_.markerAddRequested(static_cast<double>(clickStep));
                                }
                                else if (result == 11 && hitMarkerId >= 0)
                                {
                                    listener_.markerRenameRequested(hitMarkerId);
                                }
                                else if (result == 12 && hitMarkerId >= 0)
                                {
                                    listener_.markerDeleteRequested(hitMarkerId);
                                }
                                else if (result == 13)
                                {
                                    listener_.tabLoopToMarkerSection(1);
                                }
                                else if (result == 14)
                                {
                                    listener_.tabLoopToMarkerSection(-1);
                                }
                                else if (result == 1)
                                {
                                    loopStartStep_ = 0;
                                    loopEndStep_ = totalSteps;
                                    listener_.loopRegionChanged(loopStartStep_, loopEndStep_);
                                    repaint();
                                }
                                else if (result == 2)
                                {
                                    loopStartStep_ = 0;
                                    loopEndStep_ = std::min(totalSteps, kStepsPerBar);
                                    listener_.loopRegionChanged(loopStartStep_, loopEndStep_);
                                    repaint();
                                }
                                else if (result == 3)
                                {
                                    loopStartStep_ = 0;
                                    loopEndStep_ = std::min(totalSteps, kStepsPerBar * 2);
                                    listener_.loopRegionChanged(loopStartStep_, loopEndStep_);
                                    repaint();
                                }
                                else if (result == 4)
                                {
                                    loopStartStep_ = 0;
                                    loopEndStep_ = std::min(totalSteps, kStepsPerBar * 4);
                                    listener_.loopRegionChanged(loopStartStep_, loopEndStep_);
                                    repaint();
                                }
                            });
            return;
        }

        const int snapUnit = effectiveGridSnapSteps();
        const int snapStep = snapXToGridStep(e.getPosition().x, totalSteps);

        const int startX = stepToX(loopStartStep_);
        const int endX = stepToX(loopEndStep_);
        const int mx = e.getPosition().x;
        const int my = e.getPosition().y;

        // Check if clicking on a Timeline Marker flag in the ruler
        const int hitMarkerId = hitTestMarkerInRuler(e.getPosition());
        if (hitMarkerId >= 0 && pat != nullptr)
        {
            for (const auto& mk : pat->markers)
            {
                if (mk.id == hitMarkerId)
                {
                    selectedMarkerId_ = mk.id;
                    selectedClips_.clear();
                    grabKeyboardFocus();
                    rulerDragMode_ = RulerDragMode::MoveMarker;
                    rulerDragStartScreenPos_ = e.getScreenPosition();
                    draggingMarkerId_ = mk.id;
                    draggingMarkerStep_ = mk.step;
                    repaint();
                    return;
                }
            }
        }
        selectedMarkerId_ = -1;

        // Playhead pentagon/shield cap in the ruler (y = 4..24): drag directly to scrub/move the playhead
        if (playheadStep_ >= 0.0 && my >= 2 && my <= 26 && std::abs(static_cast<float>(mx) - playheadPx) <= 10.0f)
        {
            rulerDragMode_ = RulerDragMode::SeekPlayhead;
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
            listener_.playheadSeekRequested(snapStep);
            setPlayheadStep(static_cast<double>(snapStep));
            return;
        }

        // Top 11px of ruler (blue loop bar): drag handles to resize, drag inside to slide region, or paint a fresh region
        if (my <= 11)
        {
            if (std::abs(mx - startX) <= 8)
            {
                rulerDragMode_ = RulerDragMode::ResizeStart;
            }
            else if (std::abs(mx - endX) <= 8)
            {
                rulerDragMode_ = RulerDragMode::ResizeEnd;
            }
            else if (mx > startX + 8 && mx < endX - 8)
            {
                rulerDragMode_ = RulerDragMode::MoveRegion;
                rulerDragRegionAnchorStep_ = snapStep;
                rulerDragOriginalStart_ = loopStartStep_;
                rulerDragOriginalEnd_ = loopEndStep_;
            }
            else
            {
                // Paint / sweep a fresh loop region directly from the clicked step
                rulerDragMode_ = RulerDragMode::SetRegion;
                rulerDragRegionAnchorStep_ = snapStep;
                loopStartStep_ = std::min(snapStep, std::max(0, totalSteps - snapUnit));
                loopEndStep_ = std::min(totalSteps, loopStartStep_ + snapUnit);
            }
            repaint();
            return;
        }

        // Lower ruler area (y > 11): Single click places playhead; drag left/right pans view; drag up/down zooms
        rulerDragMode_ = RulerDragMode::RulerPending;
        rulerDragStartScreenPos_ = e.getScreenPosition();
        rulerDragStartZoomX_ = zoomX_;
        rulerDragClickedStep_ = snapStep;

        auto* vp = findParentComponentOfClass<juce::Viewport>();
        const int vpX = vp != nullptr ? vp->getViewPositionX() : 0;
        const int vpW = vp != nullptr ? vp->getViewWidth() : getWidth();
        rulerDragStartViewportX_ = vpX;

        // Pin playhead if visible in viewport, so its relative position remains stable
        const double phStep = playheadStep_;
        const int phPixelX = phStep >= 0.0 ? juce::roundToInt(phStep * static_cast<double>(stepWidth_)) : -1;
        const bool phVisible = (phStep >= 0.0 && phPixelX >= vpX && phPixelX <= vpX + vpW);

        if (phVisible)
        {
            rulerDragAnchorStep_ = phStep;
            rulerDragAnchorViewportX_ = phPixelX - vpX;
        }
        else
        {
            rulerDragAnchorStep_ = xToStep(e.getPosition().x);
            rulerDragAnchorViewportX_ = vp != nullptr ? e.getEventRelativeTo(vp).getPosition().x : e.getPosition().x;
        }
        return;
    }

    if (selectedMarkerId_ >= 0)
    {
        selectedMarkerId_ = -1;
        repaint();
    }

    if (isNearPlayhead)
    {
        const int snapStep = snapXToGridStep(e.getPosition().x, totalSteps);
        rulerDragMode_ = RulerDragMode::SeekPlayhead;
        listener_.playheadSeekRequested(snapStep);
        setPlayheadStep(static_cast<double>(snapStep));
        return;
    }

    const auto [track, step] = pointToTrackAndStep(e.getPosition());
    if (!pat)
        return;
    const int numTracks = static_cast<int>(pat->tracks.size());

    // Dedicated Split / Scissors Tool: click on any clip to slice it at the clicked grid line
    if (editTool_ == EditTool::Split && !e.mods.isPopupMenu())
    {
        if (const Clip* c = findClipAt(e.getPosition()))
        {
            const double rawStep = xToStep(e.getPosition().x);
            double cutStep = (isGridDisabled() || e.mods.isShiftDown())
                                 ? rawStep
                                 : static_cast<double>(snapXToGridStep(e.getPosition().x, totalSteps));
            const double sp = clipSpan(*c, track);
            if (cutStep <= c->startStep + 0.05 || cutStep >= c->startStep + sp - 0.05)
                cutStep = std::clamp(rawStep, c->startStep + 0.1, c->startStep + sp - 0.1);
            listener_.clipSplitRequested({c->id}, cutStep);
        }
        return;
    }

    // Dedicated Erase Tool (or Right-click drag in Paint tool): erase clip under cursor
    if (editTool_ == EditTool::Erase && !e.mods.isPopupMenu())
    {
        if (const Clip* c = findClipAt(e.getPosition()))
            listener_.clipDeleteRequested(c->id);
        drag_.active = true;
        drag_.mode = DragMode::EraseClips;
        drag_.startMousePos = e.getPosition();
        setMouseCursor(juce::MouseCursor::CrosshairCursor);
        repaint();
        return;
    }

    // Dedicated Paint / Draw Tool: paint clip across steps on drag
    if (editTool_ == EditTool::Paint && !e.mods.isPopupMenu() && track >= 0 && track < numTracks)
    {
        const int snapUnit = (isGridDisabled() || e.mods.isShiftDown()) ? 1 : effectiveGridSnapSteps();
        paintTrack_ = track;
        paintAnchorStep_ = static_cast<double>(std::max(0, step));
        paintCurrentStart_ = paintAnchorStep_;
        paintCurrentLen_ = static_cast<double>(snapUnit);
        drag_.items.clear();
        drag_.active = true;
        drag_.mode = DragMode::PaintClip;
        drag_.startMousePos = e.getPosition();
        dragTooltipText_ = juce::String::formatted("Paint: %g steps", paintCurrentLen_);
        repaint();
        return;
    }

    // Check if clicking on a Track-Level Automation node
    if (track >= 0 && track < numTracks && !e.mods.isPopupMenu())
    {
        const auto& trkObj = pat->tracks[static_cast<std::size_t>(track)];
        if (trkObj.visibleEnvelope != TrackEnvelopeType::None)
        {
            const auto& pts = (trkObj.visibleEnvelope == TrackEnvelopeType::Volume)
                                  ? trkObj.volumeAutomation
                                  : ((trkObj.visibleEnvelope == TrackEnvelopeType::Pan) ? trkObj.panAutomation
                                                                                        : trkObj.fxAutomation);
            const int laneY = trackRowY(track);
            if (laneY < 0)
                return;
            for (std::size_t pi = 0; pi < pts.size(); ++pi)
            {
                const int px = stepToX(pts[pi].position);
                float norm = 0.5f;
                if (trkObj.visibleEnvelope == TrackEnvelopeType::Volume)
                    norm = std::clamp(pts[pi].value, 0.0f, 2.0f) * 0.5f;
                else if (trkObj.visibleEnvelope == TrackEnvelopeType::Pan)
                    norm = (std::clamp(pts[pi].value, -1.0f, 1.0f) + 1.0f) * 0.5f;
                else
                    norm = std::clamp(pts[pi].value, 0.0f, 1.0f);
                const int py = laneY + 4 + juce::roundToInt(static_cast<float>(trackHeight_ - 8) * (1.0f - norm));
                if (std::abs(e.getPosition().x - px) <= 7 && std::abs(e.getPosition().y - py) <= 7)
                {
                    autoDragTrack_ = track;
                    autoDragPointIdx_ = static_cast<int>(pi);
                    autoDragType_ = trkObj.visibleEnvelope;
                    autoDragPoints_ = pts;
                    drag_.active = true;
                    drag_.mode = DragMode::TrackAutoNode;
                    drag_.startMousePos = e.getPosition();
                    repaint();
                    return;
                }
            }

            // Left-click directly on the Track Automation Envelope curve -> add a new point and start dragging it
            if (!pts.empty())
            {
                const double clickStep = std::max(0.0, xToStep(e.getPosition().x));
                const float curVal = evaluateEnvelope(pts, clickStep,
                                                      trkObj.visibleEnvelope == TrackEnvelopeType::Volume ? 1.0f : 0.0f);
                float curNorm = 0.5f;
                if (trkObj.visibleEnvelope == TrackEnvelopeType::Volume)
                    curNorm = std::clamp(curVal, 0.0f, 2.0f) * 0.5f;
                else if (trkObj.visibleEnvelope == TrackEnvelopeType::Pan)
                    curNorm = (std::clamp(curVal, -1.0f, 1.0f) + 1.0f) * 0.5f;
                else
                    curNorm = std::clamp(curVal, 0.0f, 1.0f);
                const int curveY = laneY + 4 + juce::roundToInt(static_cast<float>(trackHeight_ - 8) * (1.0f - curNorm));
                if (std::abs(e.getPosition().y - curveY) <= 7)
                {
                    auto newPts = pts;
                    newPts.push_back({clickStep, curVal, EnvelopeCurve::Linear});
                    std::sort(newPts.begin(), newPts.end(), [](const EnvelopePoint& a, const EnvelopePoint& b) {
                        return a.position < b.position;
                    });
                    int insertedIdx = 0;
                    for (std::size_t k = 0; k < newPts.size(); ++k)
                    {
                        if (std::abs(newPts[k].position - clickStep) < 1e-6 && std::abs(newPts[k].value - curVal) < 1e-6f)
                        {
                            insertedIdx = static_cast<int>(k);
                            break;
                        }
                    }
                    autoDragTrack_ = track;
                    autoDragPointIdx_ = insertedIdx;
                    autoDragType_ = trkObj.visibleEnvelope;
                    autoDragPoints_ = newPts;
                    drag_.active = true;
                    drag_.mode = DragMode::TrackAutoNode;
                    drag_.startMousePos = e.getPosition();
                    repaint();
                    return;
                }
            }
        }
    }

    // Check if clicking on a Clip Multi-Point Envelope node OR directly on its curve (audio clips only)
    if (const Clip* clipForEnv = findClipAt(e.getPosition());
        clipForEnv != nullptr && !clipForEnv->isMidi())
    {
        if ((!clipForEnv->volumeEnvelope.empty() || !clipForEnv->panEnvelope.empty()) && track >= 0 && track < numTracks)
        {
            const double sp = std::max(0.1, clipSpan(*clipForEnv, track));
            const auto bounds = clipWaveBounds(clipBounds(track, clipForEnv->startStep, sp).reduced(2, 3));
            for (std::size_t pi = 0; pi < clipForEnv->volumeEnvelope.size(); ++pi)
            {
                const int px = bounds.getX() + juce::roundToInt(clipForEnv->volumeEnvelope[pi].position * static_cast<double>(bounds.getWidth()));
                const float vNorm = std::clamp(clipForEnv->volumeEnvelope[pi].value, 0.0f, 2.0f) * 0.5f;
                const int py = bounds.getY() + 3 + juce::roundToInt(static_cast<float>(bounds.getHeight() - 6) * (1.0f - vNorm));
                if (std::abs(e.getPosition().x - px) <= 7 && std::abs(e.getPosition().y - py) <= 7)
                {
                    envDragClipId_ = clipForEnv->id;
                    envDragTrack_ = track;
                    envDragPointIdx_ = static_cast<int>(pi);
                    envDragIsPan_ = false;
                    envDragPoints_ = clipForEnv->volumeEnvelope;
                    drag_.active = true;
                    drag_.mode = DragMode::EnvelopeNode;
                    drag_.startMousePos = e.getPosition();
                    repaint();
                    return;
                }
            }
            for (std::size_t pi = 0; pi < clipForEnv->panEnvelope.size(); ++pi)
            {
                const int px = bounds.getX() + juce::roundToInt(clipForEnv->panEnvelope[pi].position * static_cast<double>(bounds.getWidth()));
                const float pNorm = (std::clamp(clipForEnv->panEnvelope[pi].value, -1.0f, 1.0f) + 1.0f) * 0.5f;
                const int py = bounds.getY() + 3 + juce::roundToInt(static_cast<float>(bounds.getHeight() - 6) * (1.0f - pNorm));
                if (std::abs(e.getPosition().x - px) <= 7 && std::abs(e.getPosition().y - py) <= 7)
                {
                    envDragClipId_ = clipForEnv->id;
                    envDragTrack_ = track;
                    envDragPointIdx_ = static_cast<int>(pi);
                    envDragIsPan_ = true;
                    envDragPoints_ = clipForEnv->panEnvelope;
                    drag_.active = true;
                    drag_.mode = DragMode::EnvelopeNode;
                    drag_.startMousePos = e.getPosition();
                    repaint();
                    return;
                }
            }

            // Left-click directly on the Volume or Pan envelope line -> add a new point and immediately drag it
            const double normPos = std::clamp(static_cast<double>(e.getPosition().x - bounds.getX()) /
                                                  std::max(1.0, static_cast<double>(bounds.getWidth())),
                                              0.01, 0.99);
            if (!clipForEnv->volumeEnvelope.empty())
            {
                const float curVol = evaluateEnvelope(clipForEnv->volumeEnvelope, normPos, clipForEnv->gain);
                const float vNorm = std::clamp(curVol, 0.0f, 2.0f) * 0.5f;
                const int curveY = bounds.getY() + 3 + juce::roundToInt(static_cast<float>(bounds.getHeight() - 6) * (1.0f - vNorm));
                if (std::abs(e.getPosition().y - curveY) <= 7)
                {
                    auto newPts = clipForEnv->volumeEnvelope;
                    newPts.push_back({normPos, curVol, EnvelopeCurve::Linear});
                    std::sort(newPts.begin(), newPts.end(), [](const EnvelopePoint& a, const EnvelopePoint& b) {
                        return a.position < b.position;
                    });
                    int insertedIdx = 0;
                    for (std::size_t k = 0; k < newPts.size(); ++k)
                    {
                        if (std::abs(newPts[k].position - normPos) < 1e-6 && std::abs(newPts[k].value - curVol) < 1e-6f)
                        {
                            insertedIdx = static_cast<int>(k);
                            break;
                        }
                    }
                    envDragClipId_ = clipForEnv->id;
                    envDragTrack_ = track;
                    envDragPointIdx_ = insertedIdx;
                    envDragIsPan_ = false;
                    envDragPoints_ = newPts;
                    drag_.active = true;
                    drag_.mode = DragMode::EnvelopeNode;
                    drag_.startMousePos = e.getPosition();
                    repaint();
                    return;
                }
            }
            if (!clipForEnv->panEnvelope.empty())
            {
                const float curPan = evaluateEnvelope(clipForEnv->panEnvelope, normPos, 0.0f);
                const float pNorm = (std::clamp(curPan, -1.0f, 1.0f) + 1.0f) * 0.5f;
                const int curveY = bounds.getY() + 3 + juce::roundToInt(static_cast<float>(bounds.getHeight() - 6) * (1.0f - pNorm));
                if (std::abs(e.getPosition().y - curveY) <= 7)
                {
                    auto newPts = clipForEnv->panEnvelope;
                    newPts.push_back({normPos, curPan, EnvelopeCurve::Linear});
                    std::sort(newPts.begin(), newPts.end(), [](const EnvelopePoint& a, const EnvelopePoint& b) {
                        return a.position < b.position;
                    });
                    int insertedIdx = 0;
                    for (std::size_t k = 0; k < newPts.size(); ++k)
                    {
                        if (std::abs(newPts[k].position - normPos) < 1e-6 && std::abs(newPts[k].value - curPan) < 1e-6f)
                        {
                            insertedIdx = static_cast<int>(k);
                            break;
                        }
                    }
                    envDragClipId_ = clipForEnv->id;
                    envDragTrack_ = track;
                    envDragPointIdx_ = insertedIdx;
                    envDragIsPan_ = true;
                    envDragPoints_ = newPts;
                    drag_.active = true;
                    drag_.mode = DragMode::EnvelopeNode;
                    drag_.startMousePos = e.getPosition();
                    repaint();
                    return;
                }
            }
        }
    }

    // Click directly on an Audio Clip's bottom-bar FX Badge or Pitch Box
    if (editTool_ == EditTool::Select && !e.mods.isPopupMenu())
    {
        if (const Clip* clipForPitch = findClipAt(e.getPosition());
            clipForPitch != nullptr && !clipForPitch->isMidi())
        {
            if (track >= 0 && track < numTracks)
            {
                const double sp = std::max(0.1, clipSpan(*clipForPitch, track));
                const auto cBounds = clipBounds(track, clipForPitch->startStep, sp).reduced(2, 3);
                const auto fBox = clipFxBoxBounds(cBounds);
                if (!fBox.isEmpty() && fBox.expanded(2, 2).contains(e.getPosition()))
                {
                    const ClipId cid = clipForPitch->id;
                    if (!isClipSelected(cid))
                    {
                        setSelectedClip(cid);
                        listener_.clipClicked(cid);
                    }
                    if (e.mods.isAltDown())
                        listener_.clipFxBypassRequested(cid);
                    else
                        listener_.clipFxRequested(cid);
                    return;
                }
                const auto pBox = clipPitchBoxBounds(cBounds);
                if (!pBox.isEmpty() && pBox.expanded(2, 2).contains(e.getPosition()))
                {
                    const ClipId cid = clipForPitch->id;
                    const int curTranspose = clipForPitch->transposeSemitones;
                    if (!isClipSelected(cid))
                    {
                        setSelectedClip(cid);
                        listener_.clipClicked(cid);
                    }

                    juce::PopupMenu pm;
                    pm.addItem(101, "Transpose Up (+1 st)");
                    pm.addItem(102, "Transpose Down (-1 st)");
                    pm.addSeparator();
                    for (int st = 12; st >= -12; --st)
                    {
                        const juce::String lbl = (st == 0)
                                                     ? "0 st (Original)"
                                                     : juce::String::formatted("%+d st", st);
                        pm.addItem(200 + st + 12, lbl, true, curTranspose == st);
                    }

                    const auto screenBox = localAreaToGlobal(pBox);
                    pm.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(screenBox),
                                     [this, cid](int res)
                                     {
                                         if (res == 0)
                                             return;
                                         const auto targets = (isClipSelected(cid) && selectedClips_.size() > 1)
                                                                  ? selectedClips_
                                                                  : std::vector<ClipId>{cid};
                                         if (res == 101)
                                             listener_.clipsTransposeDelta(targets, 1);
                                         else if (res == 102)
                                             listener_.clipsTransposeDelta(targets, -1);
                                         else if (res >= 200 && res <= 224)
                                         {
                                             const int targetSt = (res - 200) - 12;
                                             listener_.clipsTransposeSet(targets, targetSt);
                                         }
                                     });
                    return;
                }
            }
        }
    }

    if (const Clip* clip = findClipAt(e.getPosition()))
    {
        grabKeyboardFocus();
        const bool wasSelected = isClipSelected(clip->id);
        primaryClipWasSelectedOnDown_ = wasSelected;
        preShiftClickSelectedClips_.clear();

        if (e.mods.isCommandDown())
        {
            if (!wasSelected)
                selectedClips_.push_back(clip->id);
        }
        else if (e.mods.isShiftDown())
        {
            if (!wasSelected)
            {
                // Preserve previous selection in case this is a Shift-click (no drag),
                // but if the user Shift-drags an unselected clip, only free-drag this clip.
                preShiftClickSelectedClips_ = selectedClips_;
                selectedClips_.clear();
                selectedClips_.push_back(clip->id);
            }
        }
        else
        {
            if (!wasSelected)
            {
                selectedClips_.clear();
                selectedClips_.push_back(clip->id);
            }
        }

        cursorTrack_ = -1;
        cursorStep_ = -1;
        lastClickedStepOnClip_ = (isGridDisabled() || e.mods.isShiftDown())
                                     ? xToStep(e.getPosition().x)
                                     : static_cast<double>(snapXToGridStep(e.getPosition().x, totalSteps));
        const auto mode = hitTestResize(e.getPosition(), clip);

        drag_.active = true;
        drag_.mode = mode;
        drag_.primaryClipId = clip->id;
        drag_.startMousePos = e.getPosition();
        drag_.items.clear();

        for (auto selId : selectedClips_)
        {
            for (int t = 0; t < numTracks; ++t)
            {
                const auto& tr = pat->tracks[static_cast<std::size_t>(t)];
                auto it =
                    std::find_if(tr.clips.begin(), tr.clips.end(), [selId](const Clip& c) { return c.id == selId; });
                if (it != tr.clips.end())
                {
                    const double span = clipSpan(*it, t);
                    DragClipItem item;
                    item.clipId = it->id;
                    item.originalTrack = t;
                    item.originalStartStep = it->startStep;
                    item.originalLengthSteps = span;
                    item.originalOffsetSteps = it->offsetSteps;
                    item.originalGain = it->gain;
                    item.originalFadeIn = it->fadeInSteps;
                    item.originalFadeOut = it->fadeOutSteps;

                    item.currentTrack = t;
                    item.currentStartStep = it->startStep;
                    item.currentLengthSteps = span;
                    item.currentOffsetSteps = it->offsetSteps;
                    item.currentGain = it->gain;
                    item.currentFadeIn = it->fadeInSteps;
                    item.currentFadeOut = it->fadeOutSteps;
                    drag_.items.push_back(item);
                    break;
                }
            }
        }

        listener_.clipClicked(clip->id);
        if (mode == DragMode::ResizeLeft || mode == DragMode::ResizeRight)
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        else if (mode == DragMode::FadeIn || mode == DragMode::FadeOut)
            setMouseCursor(juce::MouseCursor::PointingHandCursor);
        else if (mode == DragMode::Gain)
            setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        repaint();
    }
    else
    {
        grabKeyboardFocus();
        const bool isShiftOrCmd = e.mods.isShiftDown() || e.mods.isCommandDown();
        if (!isShiftOrCmd)
        {
            selectedClips_.clear();
            cursorTrack_ = (track >= 0 && track < numTracks) ? track : -1;
            cursorStep_ = (step >= 0) ? step : -1;
            listener_.clipClicked({});
        }

        if (e.mods.isRightButtonDown())
        {
            if (track >= 0 && track < numTracks && step >= 0)
            {
                juce::PopupMenu m;
                m.addItem(1, "New Clip (Double-click)");
                m.addItem(2, "Paste Clip (Cmd+V)");
                m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(
                                    juce::Rectangle<int>(e.getScreenX(), e.getScreenY(), 1, 1)),
                                [this, track, step](int res)
                                {
                                    if (res == 1)
                                        listener_.gridCellDoubleClicked(track, step);
                                    else if (res == 2)
                                        listener_.clipPasteRequested(track, step);
                                });
            }
            repaint();
            return;
        }

        startMarquee(e.getPosition(), e.mods);
        if (track >= 0 && track < numTracks && step >= 0)
            listener_.gridCellClicked(track, step);
        else
            listener_.gridCellClicked(-1, -1);
        repaint();
    }
}

void PatternGrid::mouseDrag(const juce::MouseEvent& e)
{
    if (rulerDragMode_ != RulerDragMode::None)
    {
        const auto* pat = song_.findPattern(patternId_);
        const int totalSteps = pat != nullptr ? pat->lengthSteps() : kStepsPerBar;
        const int snapUnit = effectiveGridSnapSteps();
        const int snapStep = snapXToGridStep(e.getPosition().x, totalSteps);

        if (rulerDragMode_ == RulerDragMode::RulerPending)
        {
            const int totalDx = std::abs(e.getScreenX() - rulerDragStartScreenPos_.x);
            const int totalDy = std::abs(e.getScreenY() - rulerDragStartScreenPos_.y);
            if (totalDx < 4 && totalDy < 4)
                return;

            if (totalDy > totalDx)
            {
                rulerDragMode_ = RulerDragMode::ZoomRuler;
                setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
            }
            else
            {
                rulerDragMode_ = RulerDragMode::PanRuler;
                setMouseCursor(juce::MouseCursor::DraggingHandCursor);
            }
        }

        if (rulerDragMode_ == RulerDragMode::ZoomRuler)
        {
            // Locked to zoom: vertical drag zooms in/out, panning and playhead seek are blocked
            const int totalDy = e.getScreenY() - rulerDragStartScreenPos_.y;
            const float targetZoomX = rulerDragStartZoomX_ * std::exp(static_cast<float>(totalDy) * 0.007f);
            listener_.zoomToLevelRequested(targetZoomX, rulerDragAnchorStep_, rulerDragAnchorViewportX_);
            return;
        }

        if (rulerDragMode_ == RulerDragMode::PanRuler)
        {
            // Locked to pan: horizontal drag moves the view, zooming and playhead seek are blocked
            if (auto* vp = findParentComponentOfClass<juce::Viewport>())
            {
                const int dx = e.getScreenX() - rulerDragStartScreenPos_.x;
                const int maxScrollX = std::max(0, getWidth() - vp->getViewWidth());
                const int targetX = std::clamp(rulerDragStartViewportX_ - dx, 0, maxScrollX);
                vp->setViewPosition(targetX, vp->getViewPositionY());
            }
            return;
        }

        if (rulerDragMode_ == RulerDragMode::SeekPlayhead)
        {
            // Only move playhead, NO zoom or pan occurs
            listener_.playheadSeekRequested(snapStep);
            setPlayheadStep(static_cast<double>(snapStep));
            return;
        }

        const int prevLoopStart = loopStartStep_;
        const int prevLoopEnd = loopEndStep_;

        if (rulerDragMode_ == RulerDragMode::SetRegion)
        {
            loopStartStep_ = std::min(rulerDragRegionAnchorStep_, snapStep);
            loopEndStep_ = std::max(rulerDragRegionAnchorStep_, snapStep);
            if (loopEndStep_ <= loopStartStep_)
                loopEndStep_ = std::min(totalSteps, loopStartStep_ + snapUnit);
            if (loopEndStep_ <= loopStartStep_)
                loopStartStep_ = std::max(0, loopEndStep_ - snapUnit);
        }
        else if (rulerDragMode_ == RulerDragMode::ResizeStart)
        {
            const int maxStart = std::max(0, loopEndStep_ - snapUnit);
            loopStartStep_ = std::clamp(snapStep, 0, maxStart);
        }
        else if (rulerDragMode_ == RulerDragMode::ResizeEnd)
        {
            const int minEnd = std::min(totalSteps, loopStartStep_ + snapUnit);
            loopEndStep_ = std::clamp(snapStep, minEnd, totalSteps);
        }
        else if (rulerDragMode_ == RulerDragMode::MoveRegion)
        {
            const int delta = snapStep - rulerDragRegionAnchorStep_;
            const int len = std::max(snapUnit, (juce::roundToInt(static_cast<double>(rulerDragOriginalEnd_ - rulerDragOriginalStart_) / snapUnit)) * snapUnit);
            const int rawNewStart = rulerDragOriginalStart_ + delta;
            const int snappedNewStart = juce::roundToInt(static_cast<double>(rawNewStart) / snapUnit) * snapUnit;
            const int newStart = std::clamp(snappedNewStart, 0, std::max(0, totalSteps - len));
            loopStartStep_ = newStart;
            loopEndStep_ = std::min(totalSteps, newStart + len);
        }
        else if (rulerDragMode_ == RulerDragMode::MoveMarker)
        {
            if (e.getScreenPosition().getDistanceFrom(rulerDragStartScreenPos_) >= 4)
            {
                draggingMarkerStep_ = e.mods.isShiftDown()
                    ? std::clamp(xToStep(e.getPosition().x), 0.0, static_cast<double>(totalSteps))
                    : static_cast<double>(snapStep);
            }
        }

        if (loopStartStep_ != prevLoopStart || loopEndStep_ != prevLoopEnd)
            listener_.loopRegionChanged(loopStartStep_, loopEndStep_);

        repaint();
        return;
    }

    if (isMarquee_)
    {
        updateMarquee(e.getPosition());
        return;
    }

    if (!drag_.active)
        return;

    const auto* pat = song_.findPattern(patternId_);
    if (!pat)
        return;

    dragCurrentMousePos_ = e.getPosition();

    if (drag_.mode == DragMode::Move)
    {
        if (e.getDistanceFromDragStart() < 3)
            return;

        const double prevAlignGuide = alignGuideStep_;
        alignGuideStep_ = -1.0;

        const double deltaStepsRaw = xToStep(e.getPosition().x) - xToStep(drag_.startMousePos.x);
        const bool bypassAllSnap = e.mods.isShiftDown();
        const bool disableGridSnap = isGridDisabled() || bypassAllSnap;
        const int effectiveRasterSteps = effectiveGridSnapSteps();
        const double raster = static_cast<double>(effectiveRasterSteps);
        // Light 6px magnetic snap threshold to other clip start/end edges
        const double edgeSnapThresholdSteps = 6.0 / std::max(1.0, stepWidth_);

        // Primary clip item
        const auto* primaryItem = drag_.find(drag_.primaryClipId);
        if (!primaryItem && !drag_.items.empty())
            primaryItem = &drag_.items[0];

        double effectiveDelta = 0.0;
        bool snappedToClipEdge = false;
        if (primaryItem != nullptr)
        {
            const double rawStart = primaryItem->originalStartStep + deltaStepsRaw;
            const double rawEnd = rawStart + primaryItem->originalLengthSteps;

            // Check light magnetic snap to any other clip's start or end edge
            double bestEdgeDelta = 0.0;
            double bestEdgeDist = edgeSnapThresholdSteps + 1.0;
            bool foundEdgeSnap = false;
            if (!bypassAllSnap)
            {
                if (auto startSnap = findNearestClipEdgeSnap(*pat, rawStart, edgeSnapThresholdSteps))
                {
                    const double d = std::abs(*startSnap - rawStart);
                    if (d < bestEdgeDist)
                    {
                        bestEdgeDist = d;
                        bestEdgeDelta = *startSnap - primaryItem->originalStartStep;
                        foundEdgeSnap = true;
                    }
                }
                if (auto endSnap = findNearestClipEdgeSnap(*pat, rawEnd, edgeSnapThresholdSteps))
                {
                    const double d = std::abs(*endSnap - rawEnd);
                    if (d < bestEdgeDist)
                    {
                        bestEdgeDist = d;
                        bestEdgeDelta = (*endSnap - primaryItem->originalLengthSteps) - primaryItem->originalStartStep;
                        foundEdgeSnap = true;
                    }
                }
            }

            if (disableGridSnap)
            {
                if (foundEdgeSnap)
                {
                    effectiveDelta = bestEdgeDelta;
                    snappedToClipEdge = true;
                }
                else
                {
                    effectiveDelta = deltaStepsRaw;
                }
            }
            else
            {
                const double gridStart = std::round(rawStart / raster) * raster;
                const double gridDist = std::abs(gridStart - rawStart);
                const double tieBiasSteps = 1.0 / std::max(1.0, stepWidth_);
                if (foundEdgeSnap && bestEdgeDist <= gridDist + tieBiasSteps)
                {
                    effectiveDelta = bestEdgeDelta;
                    snappedToClipEdge = true;
                }
                else
                {
                    effectiveDelta = gridStart - primaryItem->originalStartStep;
                }
            }
        }
        else
        {
            effectiveDelta = disableGridSnap ? deltaStepsRaw : (std::round(deltaStepsRaw / raster) * raster);
        }

        double minDelta = -100000.0;
        for (const auto& item : drag_.items)
            minDelta = std::max(minDelta, -item.originalStartStep);

        const double effectiveDeltaLeft = std::max(minDelta, effectiveDelta);

        // Check if dragging outside current pattern boundaries -> automatically add bar(s)
        double maxTargetEnd = 0.0;
        for (const auto& item : drag_.items)
        {
            const double targetStep = item.originalStartStep + effectiveDeltaLeft;
            maxTargetEnd = std::max(maxTargetEnd, targetStep + item.originalLengthSteps);
        }

        if (maxTargetEnd > static_cast<double>(pat->lengthSteps()))
        {
            const int neededBars = std::max(
                pat->lengthBars + 1, static_cast<int>(std::ceil(maxTargetEnd / static_cast<double>(kStepsPerBar))));
            listener_.patternLengthExtensionRequested(neededBars);
            pat = song_.findPattern(patternId_);
        }

        const double maxAllowedStep = pat != nullptr ? static_cast<double>(pat->lengthSteps()) : 100000.0;
        double maxDelta = 100000.0;
        for (const auto& item : drag_.items)
            maxDelta = std::min(maxDelta, maxAllowedStep - item.originalLengthSteps - item.originalStartStep);

        const double clampedDelta = std::clamp(effectiveDelta, minDelta, maxDelta);

        bool anyChanged = false;
        for (auto& item : drag_.items)
        {
            double newStep = item.originalStartStep + clampedDelta;
            if (!disableGridSnap && !snappedToClipEdge)
            {
                newStep = std::round(newStep / raster) * raster;
                const double maxSnappedStep =
                    std::max(0.0, std::floor((maxAllowedStep - item.originalLengthSteps + 1e-6) / raster) * raster);
                newStep = std::clamp(newStep, 0.0, maxSnappedStep);
            }
            else
            {
                newStep = std::clamp(newStep, 0.0, std::max(0.0, maxAllowedStep - item.originalLengthSteps));
            }

            if (std::abs(newStep - item.currentStartStep) > 0.001)
            {
                item.currentStartStep = newStep;
                anyChanged = true;
            }
        }

        // Update alignment guide if primary clip's start or end aligns with another clip's edge
        if (pat != nullptr && primaryItem != nullptr)
        {
            if (hasOtherClipEdgeAt(*pat, primaryItem->currentStartStep))
                alignGuideStep_ = primaryItem->currentStartStep;
            else if (hasOtherClipEdgeAt(*pat, primaryItem->currentStartStep + primaryItem->currentLengthSteps))
                alignGuideStep_ = primaryItem->currentStartStep + primaryItem->currentLengthSteps;
        }
        if (std::abs(alignGuideStep_ - prevAlignGuide) > 0.001)
            anyChanged = true;

        const int numTracks = static_cast<int>(pat->tracks.size());
        const int deltaY = e.getPosition().y - drag_.startMousePos.y;
        const int deltaTracks = juce::roundToInt(static_cast<float>(deltaY) / static_cast<float>(trackHeight_));
        int minDeltaTrack = -1000;
        int maxDeltaTrack = 1000;
        for (const auto& item : drag_.items)
        {
            minDeltaTrack = std::max(minDeltaTrack, -item.originalTrack);
            maxDeltaTrack = std::min(maxDeltaTrack, numTracks - 1 - item.originalTrack);
        }
        const int clampedDeltaTrack = std::clamp(deltaTracks, minDeltaTrack, maxDeltaTrack);
        bool allTracksCompatible = true;
        for (const auto& item : drag_.items)
        {
            const int targetT = item.originalTrack + clampedDeltaTrack;
            if (targetT < 0 || targetT >= numTracks ||
                pat->tracks[static_cast<std::size_t>(targetT)].isMidi() !=
                    pat->tracks[static_cast<std::size_t>(item.originalTrack)].isMidi())
            {
                allTracksCompatible = false;
                break;
            }
        }
        if (allTracksCompatible)
        {
            for (auto& item : drag_.items)
            {
                const int newTrack = item.originalTrack + clampedDeltaTrack;
                if (newTrack != item.currentTrack)
                {
                    item.currentTrack = newTrack;
                    anyChanged = true;
                }
            }
        }

        if (anyChanged)
        {
            listener_.clipsDragging(drag_.items);
            dragTooltipText_.clear();
            repaint();
        }

        if (e.mods.isAltDown())
            setMouseCursor(juce::MouseCursor::CopyingCursor);
        else
            setMouseCursor(juce::MouseCursor::NormalCursor);
    }
    else if (drag_.mode == DragMode::ResizeRight)
    {
        if (e.getDistanceFromDragStart() < 3)
            return;

        const double prevAlignGuide = alignGuideStep_;
        alignGuideStep_ = -1.0;

        const double deltaStepsRaw = xToStep(e.getPosition().x) - xToStep(drag_.startMousePos.x);
        const bool bypassAllSnap = e.mods.isShiftDown();
        const bool disableSnap = isGridDisabled() || bypassAllSnap;
        const int effectiveRasterSteps = effectiveGridSnapSteps();
        const double raster = static_cast<double>(effectiveRasterSteps);
        const double edgeSnapThresholdSteps = 6.0 / std::max(1.0, stepWidth_);

        // Check if resizing outside current pattern boundaries -> automatically add bar(s)
        double maxTargetEnd = 0.0;
        for (const auto& item : drag_.items)
            maxTargetEnd = std::max(maxTargetEnd, item.originalStartStep + item.originalLengthSteps + deltaStepsRaw);

        if (maxTargetEnd > static_cast<double>(pat->lengthSteps()))
        {
            const int neededBars = std::max(
                pat->lengthBars + 1, static_cast<int>(std::ceil(maxTargetEnd / static_cast<double>(kStepsPerBar))));
            listener_.patternLengthExtensionRequested(neededBars);
            pat = song_.findPattern(patternId_);
        }

        bool anyChanged = false;
        for (auto& item : drag_.items)
        {
            const double patLen = static_cast<double>(pat->lengthSteps());
            const double targetEnd = item.originalStartStep + item.originalLengthSteps + deltaStepsRaw;
            const auto edgeSnap = (!bypassAllSnap && pat != nullptr)
                                      ? findNearestClipEdgeSnap(*pat, targetEnd, edgeSnapThresholdSteps)
                                      : std::nullopt;
            double newLen = item.originalLengthSteps;
            if (disableSnap)
            {
                const double maxLen = std::max(0.05, patLen - item.originalStartStep);
                const double chosenEnd = edgeSnap.has_value() ? *edgeSnap : targetEnd;
                newLen = std::clamp(chosenEnd - item.originalStartStep, 0.05, maxLen);
            }
            else
            {
                const double snappedEnd = std::round(targetEnd / raster) * raster;
                const double tieBiasSteps = 1.0 / std::max(1.0, stepWidth_);
                const bool useEdge = edgeSnap.has_value() &&
                                     (std::abs(*edgeSnap - targetEnd) <= std::abs(snappedEnd - targetEnd) + tieBiasSteps);
                const double chosenEnd = useEdge ? *edgeSnap : snappedEnd;
                const double minLen = useEdge ? 0.05 : raster;
                const double maxLen = std::max(minLen, patLen - item.originalStartStep);
                newLen = std::clamp(chosenEnd - item.originalStartStep, minLen, maxLen);
            }

            if (std::abs(newLen - item.currentLengthSteps) > 0.001)
            {
                item.currentLengthSteps = newLen;
                anyChanged = true;
            }
        }

        if (pat != nullptr && !drag_.items.empty())
        {
            const auto* primaryItem = drag_.find(drag_.primaryClipId);
            if (!primaryItem)
                primaryItem = &drag_.items[0];
            const double endStep = primaryItem->currentStartStep + primaryItem->currentLengthSteps;
            if (hasOtherClipEdgeAt(*pat, endStep))
                alignGuideStep_ = endStep;
        }
        if (std::abs(alignGuideStep_ - prevAlignGuide) > 0.001)
            anyChanged = true;

        if (anyChanged)
        {
            listener_.clipsDragging(drag_.items);
            dragTooltipText_.clear();
            repaint();
        }
    }
    else if (drag_.mode == DragMode::ResizeLeft)
    {
        if (e.getDistanceFromDragStart() < 3)
            return;

        const double prevAlignGuide = alignGuideStep_;
        alignGuideStep_ = -1.0;

        const double deltaStepsRaw = xToStep(e.getPosition().x) - xToStep(drag_.startMousePos.x);
        const bool bypassAllSnap = e.mods.isShiftDown();
        const bool disableSnap = isGridDisabled() || bypassAllSnap;
        const int effectiveRasterSteps = effectiveGridSnapSteps();
        const double raster = static_cast<double>(effectiveRasterSteps);
        const double edgeSnapThresholdSteps = 6.0 / std::max(1.0, stepWidth_);

        bool anyChanged = false;
        for (auto& item : drag_.items)
        {
            const double originalEndStep = item.originalStartStep + item.originalLengthSteps;
            const double targetStart = item.originalStartStep + deltaStepsRaw;
            const auto edgeSnap = (!bypassAllSnap && pat != nullptr)
                                      ? findNearestClipEdgeSnap(*pat, targetStart, edgeSnapThresholdSteps)
                                      : std::nullopt;
            double newStart = item.originalStartStep;
            double newLen = item.originalLengthSteps;
            double newOffset = item.originalOffsetSteps;
            if (disableSnap)
            {
                const double chosenStart = edgeSnap.has_value() ? *edgeSnap : targetStart;
                newStart = std::clamp(chosenStart, 0.0, originalEndStep - 0.05);
            }
            else
            {
                const double snappedStart = std::round(targetStart / raster) * raster;
                const double tieBiasSteps = 1.0 / std::max(1.0, stepWidth_);
                const bool useEdge = edgeSnap.has_value() &&
                                     (std::abs(*edgeSnap - targetStart) <= std::abs(snappedStart - targetStart) + tieBiasSteps);
                const double chosenStart = useEdge ? *edgeSnap : snappedStart;
                const double minLen = useEdge ? 0.05 : raster;
                newStart = std::clamp(chosenStart, 0.0, originalEndStep - minLen);
            }
            const double delta = newStart - item.originalStartStep;
            newOffset = std::max(0.0, item.originalOffsetSteps + delta);
            newLen = originalEndStep - newStart;

            if (std::abs(newStart - item.currentStartStep) > 0.001 ||
                std::abs(newLen - item.currentLengthSteps) > 0.001 ||
                std::abs(newOffset - item.currentOffsetSteps) > 0.001)
            {
                item.currentStartStep = newStart;
                item.currentLengthSteps = newLen;
                item.currentOffsetSteps = newOffset;
                anyChanged = true;
            }
        }

        if (pat != nullptr && !drag_.items.empty())
        {
            const auto* primaryItem = drag_.find(drag_.primaryClipId);
            if (!primaryItem)
                primaryItem = &drag_.items[0];
            if (hasOtherClipEdgeAt(*pat, primaryItem->currentStartStep))
                alignGuideStep_ = primaryItem->currentStartStep;
        }
        if (std::abs(alignGuideStep_ - prevAlignGuide) > 0.001)
            anyChanged = true;

        if (anyChanged)
        {
            listener_.clipsDragging(drag_.items);
            dragTooltipText_.clear();
            repaint();
        }
    }
    else if (drag_.mode == DragMode::FadeIn)
    {
        if (e.getDistanceFromDragStart() < 3)
            return;
        const int dx = e.getPosition().x - drag_.startMousePos.x;
        const float deltaSteps = static_cast<float>(dx) / static_cast<float>(stepWidth_);
        for (auto& item : drag_.items)
        {
            const float maxFade = static_cast<float>(item.originalLengthSteps) - item.originalFadeOut;
            item.currentFadeIn = std::clamp(item.originalFadeIn + deltaSteps, 0.0f, std::max(0.0f, maxFade));
        }
        listener_.clipsDragging(drag_.items);
        if (!drag_.items.empty())
            dragTooltipText_ = juce::String::formatted("Fade In: %.2f steps", drag_.items[0].currentFadeIn);
        repaint();
    }
    else if (drag_.mode == DragMode::FadeOut)
    {
        if (e.getDistanceFromDragStart() < 3)
            return;
        const int dx = drag_.startMousePos.x - e.getPosition().x;
        const float deltaSteps = static_cast<float>(dx) / static_cast<float>(stepWidth_);
        for (auto& item : drag_.items)
        {
            const float maxFade = static_cast<float>(item.originalLengthSteps) - item.originalFadeIn;
            item.currentFadeOut = std::clamp(item.originalFadeOut + deltaSteps, 0.0f, std::max(0.0f, maxFade));
        }
        listener_.clipsDragging(drag_.items);
        if (!drag_.items.empty())
            dragTooltipText_ = juce::String::formatted("Fade Out: %.2f steps", drag_.items[0].currentFadeOut);
        repaint();
    }
    else if (drag_.mode == DragMode::Gain)
    {
        if (e.getDistanceFromDragStart() < 3)
            return;
        const int dy = drag_.startMousePos.y - e.getPosition().y;
        const float deltaGain = static_cast<float>(dy) / 45.0f;
        for (auto& item : drag_.items)
            item.currentGain = std::clamp(item.originalGain + deltaGain, 0.0f, 2.0f);
        listener_.clipsDragging(drag_.items);
        if (!drag_.items.empty())
        {
            const float gVal = drag_.items[0].currentGain;
            const float dB = (gVal > 0.0001f) ? (20.0f * std::log10(gVal)) : -60.0f;
            dragTooltipText_ = juce::String::formatted("Gain: %+.1f dB (%d%%)", dB, juce::roundToInt(gVal * 100.0f));
        }
        repaint();
    }
    else if (drag_.mode == DragMode::PaintClip)
    {
        const double rawStep = std::max(0.0, xToStep(e.getPosition().x));
        const double snap = (isGridDisabled() || e.mods.isShiftDown()) ? 0.25 : static_cast<double>(effectiveGridSnapSteps());
        const double snapped = std::round(rawStep / snap) * snap;
        if (snapped >= paintAnchorStep_)
        {
            paintCurrentStart_ = paintAnchorStep_;
            paintCurrentLen_ = std::max(snap, snapped - paintAnchorStep_);
        }
        else
        {
            paintCurrentStart_ = std::max(0.0, snapped);
            paintCurrentLen_ = std::max(snap, paintAnchorStep_ - paintCurrentStart_);
        }
        dragTooltipText_ = juce::String::formatted("Paint: %g steps (Start %g)", paintCurrentLen_, paintCurrentStart_ + 1.0);
        repaint();
    }
    else if (drag_.mode == DragMode::EraseClips)
    {
        if (const Clip* c = findClipAt(e.getPosition()))
        {
            listener_.clipDeleteRequested(c->id);
            repaint();
        }
    }
    else if (drag_.mode == DragMode::EnvelopeNode)
    {
        if (const Clip* c = song_.findClip(patternId_, envDragClipId_))
        {
            if (envDragPointIdx_ >= 0 && envDragPointIdx_ < static_cast<int>(envDragPoints_.size()))
            {
                const double sp = std::max(0.1, clipSpan(*c, envDragTrack_));
                const auto bounds = clipWaveBounds(clipBounds(envDragTrack_, c->startStep, sp).reduced(2, 3));
                double newPos = (static_cast<double>(e.getPosition().x - bounds.getX()) / std::max(1, bounds.getWidth()));
                if (envDragPointIdx_ == 0)
                    newPos = 0.0;
                else if (envDragPointIdx_ == static_cast<int>(envDragPoints_.size()) - 1)
                    newPos = 1.0;
                else
                    newPos = std::clamp(newPos, envDragPoints_[static_cast<std::size_t>(envDragPointIdx_ - 1)].position + 0.01,
                                        envDragPoints_[static_cast<std::size_t>(envDragPointIdx_ + 1)].position - 0.01);

                const float yNorm = 1.0f - std::clamp(static_cast<float>(e.getPosition().y - (bounds.getY() + 3)) /
                                                          static_cast<float>(std::max(1, bounds.getHeight() - 6)),
                                                      0.0f, 1.0f);
                envDragPoints_[static_cast<std::size_t>(envDragPointIdx_)].position = newPos;
                if (envDragIsPan_)
                {
                    const float panVal = std::clamp(yNorm * 2.0f - 1.0f, -1.0f, 1.0f);
                    envDragPoints_[static_cast<std::size_t>(envDragPointIdx_)].value = panVal;
                    dragTooltipText_ = juce::String::formatted("Pan Env: %+.2f", panVal);
                }
                else
                {
                    const float volVal = std::clamp(yNorm * 2.0f, 0.0f, 2.0f);
                    envDragPoints_[static_cast<std::size_t>(envDragPointIdx_)].value = volVal;
                    dragTooltipText_ = juce::String::formatted("Vol Env: %d%%", juce::roundToInt(volVal * 100.0f));
                }
                repaint();
            }
        }
    }
    else if (drag_.mode == DragMode::TrackAutoNode)
    {
        if (autoDragPointIdx_ >= 0 && autoDragPointIdx_ < static_cast<int>(autoDragPoints_.size()))
        {
            const int laneY = trackRowY(autoDragTrack_);
            if (laneY < 0)
                return;
            const double maxSteps = static_cast<double>(pat->lengthSteps());
            double newStep = std::clamp(xToStep(e.getPosition().x), 0.0, maxSteps);
            if (!isGridDisabled() && !e.mods.isShiftDown())
            {
                const double snap = static_cast<double>(effectiveGridSnapSteps());
                newStep = std::round(newStep / snap) * snap;
            }
            if (autoDragPointIdx_ == 0)
                newStep = 0.0;
            else if (autoDragPointIdx_ == static_cast<int>(autoDragPoints_.size()) - 1)
                newStep = maxSteps;
            else
                newStep = std::clamp(newStep, autoDragPoints_[static_cast<std::size_t>(autoDragPointIdx_ - 1)].position + 0.1,
                                     autoDragPoints_[static_cast<std::size_t>(autoDragPointIdx_ + 1)].position - 0.1);

            const float yNorm = 1.0f - std::clamp(static_cast<float>(e.getPosition().y - (laneY + 4)) /
                                                      static_cast<float>(std::max(1, trackHeight_ - 8)),
                                                  0.0f, 1.0f);
            autoDragPoints_[static_cast<std::size_t>(autoDragPointIdx_)].position = newStep;
            if (autoDragType_ == TrackEnvelopeType::Volume)
                autoDragPoints_[static_cast<std::size_t>(autoDragPointIdx_)].value = std::clamp(yNorm * 2.0f, 0.0f, 2.0f);
            else if (autoDragType_ == TrackEnvelopeType::Pan)
                autoDragPoints_[static_cast<std::size_t>(autoDragPointIdx_)].value = std::clamp(yNorm * 2.0f - 1.0f, -1.0f, 1.0f);
            else
                autoDragPoints_[static_cast<std::size_t>(autoDragPointIdx_)].value = std::clamp(yNorm, 0.0f, 1.0f);
            repaint();
        }
    }
}

void PatternGrid::mouseUp(const juce::MouseEvent& e)
{
    if (rulerDragMode_ != RulerDragMode::None)
    {
        const auto mode = rulerDragMode_;
        rulerDragMode_ = RulerDragMode::None;
        setMouseCursor(juce::MouseCursor::NormalCursor);

        if (mode == RulerDragMode::RulerPending)
        {
            listener_.playheadSeekRequested(rulerDragClickedStep_);
            setPlayheadStep(static_cast<double>(rulerDragClickedStep_));
        }
        else if (mode == RulerDragMode::MoveMarker)
        {
            const int movedMarkerId = draggingMarkerId_;
            const double movedStep = draggingMarkerStep_;
            draggingMarkerId_ = -1;
            const int dist = e.getScreenPosition().getDistanceFrom(rulerDragStartScreenPos_);
            if (dist < 4 && movedMarkerId >= 0)
            {
                listener_.playheadSeekRequested(juce::roundToInt(movedStep));
                setPlayheadStep(movedStep);
            }
            else if (movedMarkerId >= 0)
            {
                listener_.markerMoved(movedMarkerId, movedStep);
            }
        }
        else if (mode != RulerDragMode::SeekPlayhead && mode != RulerDragMode::ZoomRuler && mode != RulerDragMode::PanRuler)
        {
            listener_.loopRegionChanged(loopStartStep_, loopEndStep_);
        }
        repaint();
        return;
    }

    if (isMarquee_)
    {
        finishMarquee();
        return;
    }

    if (!drag_.active)
        return;

    if (drag_.mode == DragMode::PaintClip)
    {
        const bool didPaintDrag = (e.getDistanceFromDragStart() >= 3);
        if (!didPaintDrag)
        {
            if (const Clip* clickedMidi = findClipAt(e.getPosition());
                clickedMidi != nullptr && clickedMidi->isMidi())
            {
                setSelectedClip(clickedMidi->id);
                listener_.clipClicked(clickedMidi->id);
                paintTrack_ = -1;
                paintCurrentLen_ = 0.0;
                drag_.active = false;
                drag_.mode = DragMode::None;
                dragTooltipText_ = {};
                repaint();
                return;
            }
        }
        if (paintTrack_ >= 0 && paintCurrentLen_ > 0.0)
            listener_.clipPainted(paintTrack_, paintCurrentStart_, paintCurrentLen_);
        paintTrack_ = -1;
        paintCurrentLen_ = 0.0;
        drag_.active = false;
        drag_.mode = DragMode::None;
        dragTooltipText_ = {};
        repaint();
        return;
    }

    if (drag_.mode == DragMode::EraseClips)
    {
        drag_.active = false;
        drag_.mode = DragMode::None;
        dragTooltipText_ = {};
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
        return;
    }

    auto envelopesEqual = [](const std::vector<EnvelopePoint>& a, const std::vector<EnvelopePoint>& b)
    {
        if (a.size() != b.size())
            return false;
        for (std::size_t i = 0; i < a.size(); ++i)
        {
            if (std::abs(a[i].position - b[i].position) > 1e-6 ||
                std::abs(a[i].value - b[i].value) > 1e-5f ||
                a[i].curve != b[i].curve)
                return false;
        }
        return true;
    };

    if (drag_.mode == DragMode::EnvelopeNode)
    {
        if (envDragClipId_.isValid())
        {
            const Clip* curClip = song_.findClip(patternId_, envDragClipId_);
            if (envDragIsPan_)
            {
                if (curClip == nullptr || !envelopesEqual(curClip->panEnvelope, envDragPoints_))
                    listener_.clipPanEnvelopeChanged(envDragClipId_, envDragPoints_);
            }
            else
            {
                if (curClip == nullptr || !envelopesEqual(curClip->volumeEnvelope, envDragPoints_))
                    listener_.clipVolumeEnvelopeChanged(envDragClipId_, envDragPoints_);
            }
        }
        envDragClipId_ = {};
        envDragPointIdx_ = -1;
        drag_.active = false;
        drag_.mode = DragMode::None;
        dragTooltipText_ = {};
        repaint();
        return;
    }

    if (drag_.mode == DragMode::TrackAutoNode)
    {
        if (autoDragTrack_ >= 0 && autoDragType_ != TrackEnvelopeType::None)
        {
            bool changed = true;
            if (const auto* pat = song_.findPattern(patternId_);
                pat != nullptr && autoDragTrack_ < static_cast<int>(pat->tracks.size()))
            {
                const auto& trk = pat->tracks[static_cast<std::size_t>(autoDragTrack_)];
                const auto& existing = (autoDragType_ == TrackEnvelopeType::Volume)
                                           ? trk.volumeAutomation
                                           : ((autoDragType_ == TrackEnvelopeType::Pan) ? trk.panAutomation
                                                                                        : trk.fxAutomation);
                changed = !envelopesEqual(existing, autoDragPoints_);
            }
            if (changed)
                listener_.trackAutomationChanged(autoDragTrack_, autoDragType_, autoDragPoints_);
        }
        autoDragTrack_ = -1;
        autoDragPointIdx_ = -1;
        drag_.active = false;
        drag_.mode = DragMode::None;
        dragTooltipText_ = {};
        repaint();
        return;
    }

    listener_.clipsDragEnded();

    const bool didDrag = (e.getDistanceFromDragStart() >= 3);
    const bool isShiftOrCmd = e.mods.isShiftDown() || e.mods.isCommandDown();

    if (!didDrag)
    {
        if (isShiftOrCmd)
        {
            if (primaryClipWasSelectedOnDown_)
            {
                deselectClip(drag_.primaryClipId);
            }
            else if (!preShiftClickSelectedClips_.empty())
            {
                selectedClips_ = preShiftClickSelectedClips_;
                if (!isClipSelected(drag_.primaryClipId) && drag_.primaryClipId.isValid())
                    selectedClips_.push_back(drag_.primaryClipId);
            }
        }
        else
        {
            if (selectedClips_.size() > 1 && drag_.primaryClipId.isValid())
            {
                selectedClips_.clear();
                selectedClips_.push_back(drag_.primaryClipId);
            }
        }
        preShiftClickSelectedClips_.clear();
        listener_.clipClicked(selectedClip());
    }
    else
    {
        preShiftClickSelectedClips_.clear();
        if (drag_.mode == DragMode::Move)
        {
            if (e.mods.isAltDown())
            {
                for (const auto& item : drag_.items)
                    listener_.clipDuplicatedTo(item.clipId, item.currentTrack, item.currentStartStep);
            }
            else
            {
                std::vector<ClipMoveInfo> moves;
                for (const auto& item : drag_.items)
                {
                    if (std::abs(item.currentStartStep - item.originalStartStep) > 0.001 ||
                        item.currentTrack != item.originalTrack)
                        moves.push_back({item.clipId, item.currentTrack, item.currentStartStep});
                }
                if (moves.size() == 1)
                    listener_.clipMoved(moves[0].clipId, moves[0].newTrack, moves[0].newStep);
                else if (moves.size() > 1)
                    listener_.clipsMoved(moves);
            }
        }
        else if (drag_.mode == DragMode::ResizeLeft || drag_.mode == DragMode::ResizeRight)
        {
            std::vector<ClipResizeInfo> resizes;
            for (const auto& item : drag_.items)
            {
                if (std::abs(item.currentStartStep - item.originalStartStep) > 0.001 ||
                    std::abs(item.currentLengthSteps - item.originalLengthSteps) > 0.001 ||
                    std::abs(item.currentOffsetSteps - item.originalOffsetSteps) > 0.001)
                {
                    resizes.push_back(
                        {item.clipId, item.currentStartStep, item.currentLengthSteps, item.currentOffsetSteps});
                }
            }
            if (resizes.size() == 1)
                listener_.clipResized(resizes[0].clipId, resizes[0].newStartStep, resizes[0].newLengthSteps,
                                      resizes[0].newOffsetSteps);
            else if (resizes.size() > 1)
                listener_.clipsResized(resizes);
        }
        else if (drag_.mode == DragMode::FadeIn || drag_.mode == DragMode::FadeOut || drag_.mode == DragMode::Gain)
        {
            for (const auto& item : drag_.items)
            {
                if (std::abs(item.currentGain - item.originalGain) > 0.005f ||
                    std::abs(item.currentFadeIn - item.originalFadeIn) > 0.01f ||
                    std::abs(item.currentFadeOut - item.originalFadeOut) > 0.01f)
                {
                    listener_.clipEnvelopeChanged(item.clipId, item.currentGain, item.currentFadeIn,
                                                  item.currentFadeOut);
                }
            }
        }
    }

    drag_.active = false;
    drag_.mode = DragMode::None;
    alignGuideStep_ = -1.0;
    dragTooltipText_ = {};
    mouseMove(e);
    repaint();
}

void PatternGrid::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.getPosition().y < kRulerHeight)
    {
        const int hitMk = hitTestMarkerInRuler(e.getPosition());
        if (hitMk >= 0)
        {
            listener_.markerRenameRequested(hitMk);
            return;
        }
        const auto* pat = song_.findPattern(patternId_);
        const int totalSteps = pat != nullptr ? pat->lengthSteps() : kStepsPerBar;
        loopStartStep_ = 0;
        loopEndStep_ = totalSteps;
        listener_.loopRegionChanged(loopStartStep_, loopEndStep_);
        repaint();
        return;
    }

    if (const Clip* clip = findClipAt(e.getPosition()))
    {
        const auto mode = hitTestResize(e.getPosition(), clip);
        if (mode == DragMode::Gain)
        {
            listener_.clipEnvelopeChanged(clip->id, 1.0f, clip->fadeInSteps, clip->fadeOutSteps);
            repaint();
            return;
        }
        if (mode == DragMode::FadeIn)
        {
            listener_.clipEnvelopeChanged(clip->id, clip->gain, 0.0f, clip->fadeOutSteps);
            repaint();
            return;
        }
        if (mode == DragMode::FadeOut)
        {
            listener_.clipEnvelopeChanged(clip->id, clip->gain, clip->fadeInSteps, 0.0f);
            repaint();
            return;
        }
        listener_.clipDoubleClicked(clip->id);
        return;
    }

    const auto [track, step] = pointToTrackAndStep(e.getPosition());
    const auto* pat = song_.findPattern(patternId_);
    if (!pat)
        return;
    const int numTracks = static_cast<int>(pat->tracks.size());
    if (track < 0 || track >= numTracks || step < 0)
        return;

    cursorTrack_ = -1;
    cursorStep_ = -1;
    listener_.gridCellDoubleClicked(track, step);
}

void PatternGrid::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        const float delta = (wheel.deltaY != 0.0f) ? wheel.deltaY : wheel.deltaX;
        if (std::abs(delta) > 0.0001f)
        {
            const float factor = (delta > 0.0f) ? 1.15f : 0.87f;
            if (e.mods.isShiftDown() || e.mods.isAltDown())
                listener_.zoomRequested(1.0f, factor, e.getPosition());
            else
                listener_.zoomRequested(factor, 1.0f, e.getPosition());
            return;
        }
    }

    juce::Component::mouseWheelMove(e, wheel);
}

void PatternGrid::mouseMagnify(const juce::MouseEvent& e, float scaleFactor)
{
    if (std::abs(scaleFactor - 1.0f) > 0.001f)
    {
        listener_.zoomRequested(scaleFactor, 1.0f, e.getPosition());
    }
}

bool PatternGrid::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
    {
        if (SampleImporter::isSupportedExtension(f) ||
            f.endsWithIgnoreCase(".mid") || f.endsWithIgnoreCase(".midi"))
            return true;
    }
    return false;
}

void PatternGrid::fileDragEnter(const juce::StringArray& files, int x, int y)
{
    juce::ignoreUnused(files);
    const auto [track, step] = pointToTrackAndStep({x, y});
    dragHoverTrack_ = track;
    dragHoverStep_ = step;
    repaint();
}

void PatternGrid::fileDragMove(const juce::StringArray& files, int x, int y)
{
    juce::ignoreUnused(files);
    const auto [track, step] = pointToTrackAndStep({x, y});
    if (track != dragHoverTrack_ || step != dragHoverStep_)
    {
        dragHoverTrack_ = track;
        dragHoverStep_ = step;
        repaint();
    }
}

void PatternGrid::fileDragExit(const juce::StringArray& /*files*/)
{
    dragHoverTrack_ = -1;
    dragHoverStep_ = -1;
    repaint();
}

void PatternGrid::filesDropped(const juce::StringArray& files, int x, int y)
{
    dragHoverTrack_ = -1;
    dragHoverStep_ = -1;
    repaint();
    if (files.isEmpty())
        return;

    const auto [track, step] = pointToTrackAndStep({x, y});
    const auto* pat = song_.findPattern(patternId_);
    const int numTracks = pat != nullptr ? static_cast<int>(pat->tracks.size()) : 0;
    const int firstTargetTrack = (track >= 0 && track < numTracks) ? track : -1;
    const int clampedStep = std::max(0, step);

    for (int i = 0; i < files.size(); ++i)
        listener_.fileDroppedOnGrid(files[i], (i == 0) ? firstTargetTrack : -1, clampedStep);
}

bool PatternGrid::isInterestedInDragSource(const SourceDetails& dragSourceDetails)
{
    if (dragSourceDetails.description.isString())
        return SampleImporter::isSupportedExtension(dragSourceDetails.description.toString());
    return false;
}

void PatternGrid::itemDragEnter(const SourceDetails& dragSourceDetails)
{
    const auto [track, step] = pointToTrackAndStep(dragSourceDetails.localPosition);
    dragHoverTrack_ = track;
    dragHoverStep_ = step;
    repaint();
}

void PatternGrid::itemDragMove(const SourceDetails& dragSourceDetails)
{
    const auto [track, step] = pointToTrackAndStep(dragSourceDetails.localPosition);
    if (track != dragHoverTrack_ || step != dragHoverStep_)
    {
        dragHoverTrack_ = track;
        dragHoverStep_ = step;
        repaint();
    }
}

void PatternGrid::itemDragExit(const SourceDetails& /*dragSourceDetails*/)
{
    dragHoverTrack_ = -1;
    dragHoverStep_ = -1;
    repaint();
}

void PatternGrid::itemDropped(const SourceDetails& dragSourceDetails)
{
    dragHoverTrack_ = -1;
    dragHoverStep_ = -1;
    repaint();
    if (!dragSourceDetails.description.isString())
        return;

    const juce::String filePath = dragSourceDetails.description.toString();
    const auto [track, step] = pointToTrackAndStep(dragSourceDetails.localPosition);
    const auto* pat = song_.findPattern(patternId_);
    const int numTracks = pat != nullptr ? static_cast<int>(pat->tracks.size()) : 0;
    const int targetTrack = (track >= 0 && track < numTracks) ? track : -1;

    listener_.fileDroppedOnGrid(filePath, targetTrack, std::max(0, step));
}

bool PatternGrid::keyPressed(const juce::KeyPress& key)
{
    const auto vkbMods = key.getModifiers();
    if (!vkbMods.isCommandDown() && !vkbMods.isCtrlDown() && !vkbMods.isAltDown())
    {
        if (auto* vkb = VirtualMidiKeyboardWindow::activeInstance(); vkb != nullptr && vkb->isVisible())
        {
            if (vkb->handleForwardedKeyPressed(key))
                return true;
        }
    }

    if (key.getKeyCode() == juce::KeyPress::escapeKey)
    {
        selectedClips_.clear();
        selectedMarkerId_ = -1;
        cursorTrack_ = -1;
        cursorStep_ = -1;
        repaint();
        return true;
    }

    if (key.getKeyCode() == juce::KeyPress::deleteKey || key.getKeyCode() == juce::KeyPress::backspaceKey)
    {
        if (selectedMarkerId_ >= 0)
        {
            const int mkId = selectedMarkerId_;
            selectedMarkerId_ = -1;
            listener_.markerDeleteRequested(mkId);
            repaint();
            return true;
        }
        if (!selectedClips_.empty())
        {
            const auto toDelete = selectedClips_;
            selectedClips_.clear();
            listener_.clipsDeleteRequested(toDelete);
            return true;
        }
    }

    const auto* pat = song_.findPattern(patternId_);
    const int totalSteps = pat != nullptr ? pat->lengthSteps() : kStepsPerBar;
    const int numTracks = pat != nullptr ? static_cast<int>(pat->tracks.size()) : 0;

    // Arrow keys navigate grid cursor
    if (cursorTrack_ >= 0 && cursorStep_ >= 0 && selectedClips_.empty())
    {
        const int stepDelta = std::max(1, rasterSteps_);
        if (key.getKeyCode() == juce::KeyPress::leftKey)
        {
            cursorStep_ = std::max(0, cursorStep_ - stepDelta);
            listener_.gridCellClicked(cursorTrack_, cursorStep_);
            repaint();
            return true;
        }
        if (key.getKeyCode() == juce::KeyPress::rightKey)
        {
            cursorStep_ = std::min(std::max(0, totalSteps - stepDelta), cursorStep_ + stepDelta);
            listener_.gridCellClicked(cursorTrack_, cursorStep_);
            repaint();
            return true;
        }
        if (key.getKeyCode() == juce::KeyPress::upKey)
        {
            cursorTrack_ = std::max(0, cursorTrack_ - 1);
            listener_.gridCellClicked(cursorTrack_, cursorStep_);
            repaint();
            return true;
        }
        if (key.getKeyCode() == juce::KeyPress::downKey)
        {
            cursorTrack_ = std::min(std::max(0, numTracks - 1), cursorTrack_ + 1);
            listener_.gridCellClicked(cursorTrack_, cursorStep_);
            repaint();
            return true;
        }
        if (key.getKeyCode() == juce::KeyPress::returnKey)
        {
            listener_.gridCellDoubleClicked(cursorTrack_, cursorStep_);
            return true;
        }
    }

    const auto mods = key.getModifiers();
    const bool isCmdOrCtrl = mods.isCommandDown() || mods.isCtrlDown();

    // Arrow keys or Tab navigate between clips when clips are selected
    if (!selectedClips_.empty() && !isCmdOrCtrl && pat != nullptr)
    {
        const ClipId currentId = selectedClips_.back();
        int curTrack = -1;
        const Clip* curClip = nullptr;
        for (int t = 0; t < numTracks; ++t)
        {
            for (const auto& c : pat->tracks[static_cast<std::size_t>(t)].clips)
            {
                if (c.id == currentId)
                {
                    curTrack = t;
                    curClip = &c;
                    break;
                }
            }
            if (curTrack >= 0)
                break;
        }

        if (curClip != nullptr)
        {
            if (key.getKeyCode() == juce::KeyPress::tabKey)
            {
                std::vector<ClipId> allClips;
                for (const auto& tr : pat->tracks)
                    for (const auto& c : tr.clips)
                        allClips.push_back(c.id);

                if (!allClips.empty())
                {
                    auto it = std::find(allClips.begin(), allClips.end(), currentId);
                    int nextIdx = 0;
                    if (it != allClips.end())
                    {
                        const int idx = static_cast<int>(std::distance(allClips.begin(), it));
                        if (mods.isShiftDown())
                            nextIdx = (idx - 1 + static_cast<int>(allClips.size())) % static_cast<int>(allClips.size());
                        else
                            nextIdx = (idx + 1) % static_cast<int>(allClips.size());
                    }
                    setSelectedClip(allClips[static_cast<std::size_t>(nextIdx)]);
                    listener_.clipClicked(allClips[static_cast<std::size_t>(nextIdx)]);
                    return true;
                }
            }

            if (key.getKeyCode() == juce::KeyPress::leftKey)
            {
                const auto& tr = pat->tracks[static_cast<std::size_t>(curTrack)];
                const Clip* prevClip = nullptr;
                for (const auto& c : tr.clips)
                {
                    if (c.startStep < curClip->startStep)
                    {
                        if (prevClip == nullptr || c.startStep > prevClip->startStep)
                            prevClip = &c;
                    }
                }
                if (prevClip != nullptr)
                {
                    setSelectedClip(prevClip->id);
                    listener_.clipClicked(prevClip->id);
                    return true;
                }
            }

            if (key.getKeyCode() == juce::KeyPress::rightKey)
            {
                const auto& tr = pat->tracks[static_cast<std::size_t>(curTrack)];
                const Clip* nextClip = nullptr;
                for (const auto& c : tr.clips)
                {
                    if (c.startStep > curClip->startStep)
                    {
                        if (nextClip == nullptr || c.startStep < nextClip->startStep)
                            nextClip = &c;
                    }
                }
                if (nextClip != nullptr)
                {
                    setSelectedClip(nextClip->id);
                    listener_.clipClicked(nextClip->id);
                    return true;
                }
            }

            if (key.getKeyCode() == juce::KeyPress::upKey && curTrack > 0)
            {
                const auto& upperTr = pat->tracks[static_cast<std::size_t>(curTrack - 1)];
                const Clip* best = nullptr;
                int bestDist = 1000000;
                for (const auto& c : upperTr.clips)
                {
                    const int dist = std::abs(c.startStep - curClip->startStep);
                    if (dist < bestDist)
                    {
                        bestDist = dist;
                        best = &c;
                    }
                }
                if (best != nullptr)
                {
                    setSelectedClip(best->id);
                    listener_.clipClicked(best->id);
                    return true;
                }
            }

            if (key.getKeyCode() == juce::KeyPress::downKey && curTrack < numTracks - 1)
            {
                const auto& lowerTr = pat->tracks[static_cast<std::size_t>(curTrack + 1)];
                const Clip* best = nullptr;
                int bestDist = 1000000;
                for (const auto& c : lowerTr.clips)
                {
                    const int dist = std::abs(c.startStep - curClip->startStep);
                    if (dist < bestDist)
                    {
                        bestDist = dist;
                        best = &c;
                    }
                }
                if (best != nullptr)
                {
                    setSelectedClip(best->id);
                    listener_.clipClicked(best->id);
                    return true;
                }
            }
        }
    }

    if (selectedClips_.empty() && key.getKeyCode() == juce::KeyPress::tabKey && pat != nullptr)
    {
        for (const auto& tr : pat->tracks)
        {
            if (!tr.clips.empty())
            {
                setSelectedClip(tr.clips.front().id);
                listener_.clipClicked(tr.clips.front().id);
                return true;
            }
        }
    }

    if (!selectedClips_.empty() && vkbMods.isShiftDown() && !isCmdOrCtrl && !vkbMods.isAltDown() &&
        (key.isKeyCode('R') || key.getKeyCode() == 'r' || key.getKeyCode() == 'R'))
    {
        if (selectedClips_.size() == 1)
            listener_.clipReverseRequested(selectedClips_.front());
        else
            listener_.clipsReverseRequested(selectedClips_);
        return true;
    }

    if (!isCmdOrCtrl && (key.isKeyCode('S') || key.getKeyCode() == 's' || key.getKeyCode() == 'S'))
    {
        if (!selectedClips_.empty())
        {
            const double splitPos = (playheadStep_ > 0.0)
                                        ? playheadStep_
                                        : ((lastClickedStepOnClip_ > 0.0) ? lastClickedStepOnClip_
                                                                          : static_cast<double>(cursorStep_));
            listener_.clipSplitRequested(selectedClips_, splitPos);
            return true;
        }
    }

    if (!isCmdOrCtrl && (key.isKeyCode('J') || key.getKeyCode() == 'j' || key.getKeyCode() == 'J'))
    {
        if (selectedClips_.size() >= 2)
        {
            listener_.clipsJoinRequested(selectedClips_);
            return true;
        }
    }

    if (!isCmdOrCtrl && (key.isKeyCode('M') || key.getKeyCode() == 'm' || key.getKeyCode() == 'M'))
    {
        const double mStep = (playheadStep_ >= 0.0) ? playheadStep_ : std::max(0.0, static_cast<double>(cursorStep_));
        listener_.markerAddRequested(mStep);
        return true;
    }

    if (!isCmdOrCtrl && (key.getTextCharacter() == '[' || key.getKeyCode() == '['))
    {
        listener_.tabLoopToMarkerSection(-1);
        return true;
    }

    if (!isCmdOrCtrl && (key.getTextCharacter() == ']' || key.getKeyCode() == ']'))
    {
        listener_.tabLoopToMarkerSection(1);
        return true;
    }

    const bool isPlus =
        !isCmdOrCtrl && (key.getTextCharacter() == '+' || key.getKeyCode() == juce::KeyPress::numberPadAdd ||
                         key.isKeyCode('+') || (key.getKeyCode() == '=' && !mods.isAltDown()));
    const bool isMinus =
        !isCmdOrCtrl && (key.getTextCharacter() == '-' || key.getKeyCode() == juce::KeyPress::numberPadSubtract ||
                         key.isKeyCode('-') || key.getKeyCode() == '-');

    if (!selectedClips_.empty() && (isPlus || isMinus))
    {
        listener_.clipsTransposeDelta(selectedClips_, isPlus ? 1 : -1);
        return true;
    }

    if (isCmdOrCtrl)
    {
        if (key.isKeyCode('A'))
        {
            selectedClips_.clear();
            if (pat != nullptr)
            {
                for (const auto& track : pat->tracks)
                    for (const auto& c : track.clips)
                        selectedClips_.push_back(c.id);
            }
            cursorTrack_ = -1;
            cursorStep_ = -1;
            repaint();
            return true;
        }

        if (!selectedClips_.empty())
        {
            if (key.isKeyCode('C'))
            {
                listener_.clipCopyRequested(selectedClips_.back());
                return true;
            }
            if (key.isKeyCode('X'))
            {
                if (selectedClips_.size() == 1)
                {
                    listener_.clipCutRequested(selectedClips_.front());
                }
                else
                {
                    listener_.clipCopyRequested(selectedClips_.back());
                    const auto toDelete = selectedClips_;
                    selectedClips_.clear();
                    listener_.clipsDeleteRequested(toDelete);
                }
                return true;
            }
            if (key.isKeyCode('D'))
            {
                listener_.clipDuplicateRequested(selectedClips_.back());
                return true;
            }
        }

        if (key.isKeyCode('V'))
        {
            listener_.clipPasteRequested(cursorTrack_, cursorStep_);
            return true;
        }
    }

    return false;
}

} // namespace trami
