#include "engine/MidiRemoteMapper.h"

#include <algorithm>

namespace trami
{

namespace
{
struct ActionMeta
{
    MidiRemoteAction action;
    const char* id;
    const char* displayName;
    bool continuous;
};

constexpr std::array<ActionMeta, MidiRemoteMapper::kNumActions> kActionTable = {{
    {MidiRemoteAction::PlayToggle,              "play_toggle",        "Play / Pause",             false},
    {MidiRemoteAction::Play,                    "play",               "Play",                     false},
    {MidiRemoteAction::Stop,                    "stop",               "Stop",                     false},
    {MidiRemoteAction::RecordToggle,            "record_toggle",      "Record",                   false},
    {MidiRemoteAction::Rewind,                  "rewind",             "Return to Start (Rewind)", false},
    {MidiRemoteAction::LoopToggle,              "loop_toggle",        "Toggle Loop",              false},
    {MidiRemoteAction::MetronomeToggle,         "metronome_toggle",   "Toggle Metronome",         false},
    {MidiRemoteAction::CountInToggle,           "count_in_toggle",    "Toggle Pre-Count",         false},
    {MidiRemoteAction::Undo,                    "undo",               "Undo",                     false},
    {MidiRemoteAction::Redo,                    "redo",               "Redo",                     false},
    {MidiRemoteAction::PrevTrack,               "prev_track",         "Select Previous Track",    false},
    {MidiRemoteAction::NextTrack,               "next_track",         "Select Next Track",        false},
    {MidiRemoteAction::SelectedTrackMuteToggle, "sel_track_mute",     "Selected Track Mute",      false},
    {MidiRemoteAction::SelectedTrackSoloToggle, "sel_track_solo",     "Selected Track Solo",      false},
    {MidiRemoteAction::SelectedTrackArmToggle,  "sel_track_arm",      "Selected Track Record Arm",false},
    {MidiRemoteAction::SelectedTrackVolume,     "sel_track_volume",   "Selected Track Volume",    true},
    {MidiRemoteAction::SelectedTrackPan,        "sel_track_pan",      "Selected Track Pan",       true},
    {MidiRemoteAction::MasterVolume,            "master_volume",      "Master Volume",            true},
}};
} // namespace

MidiRemoteMapper::MidiRemoteMapper() noexcept
{
    for (auto& b : bindings_)
        b.store(0u, std::memory_order_relaxed);
}

const char* MidiRemoteMapper::actionId(MidiRemoteAction action) noexcept
{
    const int idx = static_cast<int>(action);
    if (idx >= 0 && idx < kNumActions)
        return kActionTable[static_cast<std::size_t>(idx)].id;
    return "unknown";
}

const char* MidiRemoteMapper::actionDisplayName(MidiRemoteAction action) noexcept
{
    const int idx = static_cast<int>(action);
    if (idx >= 0 && idx < kNumActions)
        return kActionTable[static_cast<std::size_t>(idx)].displayName;
    return "Unknown";
}

std::optional<MidiRemoteAction> MidiRemoteMapper::actionFromId(const std::string& id) noexcept
{
    for (const auto& m : kActionTable)
    {
        if (id == m.id)
            return m.action;
    }
    return std::nullopt;
}

bool MidiRemoteMapper::isContinuousAction(MidiRemoteAction action) noexcept
{
    const int idx = static_cast<int>(action);
    if (idx >= 0 && idx < kNumActions)
        return kActionTable[static_cast<std::size_t>(idx)].continuous;
    return false;
}

std::string MidiRemoteMapper::formatBindingLabel(const MidiRemoteBinding& b)
{
    std::string out;
    if (b.statusType == 0x90)
    {
        static constexpr const char* kNoteNames[12] = {
            "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
        };
        const int note = static_cast<int>(b.number & 0x7F);
        const int octave = (note / 12) - 1;
        out = std::string("Note ") + kNoteNames[note % 12] + std::to_string(octave);
    }
    else
    {
        out = "CC " + std::to_string(static_cast<int>(b.number & 0x7F));
    }

    if (b.channel >= 1 && b.channel <= 16)
        out += " (Ch " + std::to_string(static_cast<int>(b.channel)) + ")";
    else
        out += " (Omni)";
    return out;
}

std::uint32_t MidiRemoteMapper::packBinding(std::uint8_t statusType, std::uint8_t channel, std::uint8_t number) noexcept
{
    const std::uint8_t normType = (statusType == 0x80 || statusType == 0x90) ? 0x90 : 0xB0;
    const std::uint8_t normCh = (channel <= 16) ? channel : 0;
    const std::uint8_t normNum = static_cast<std::uint8_t>(number & 0x7F);
    return kAssignedBit |
           (static_cast<std::uint32_t>(normType) << 16) |
           (static_cast<std::uint32_t>(normCh) << 8) |
           static_cast<std::uint32_t>(normNum);
}

MidiRemoteBinding MidiRemoteMapper::unpackBinding(MidiRemoteAction action, std::uint32_t word) noexcept
{
    MidiRemoteBinding b;
    b.action = action;
    b.statusType = static_cast<std::uint8_t>((word >> 16) & 0xFFu);
    b.channel = static_cast<std::uint8_t>((word >> 8) & 0xFFu);
    b.number = static_cast<std::uint8_t>(word & 0x7Fu);
    return b;
}

void MidiRemoteMapper::setBinding(const MidiRemoteBinding& binding) noexcept
{
    const int targetIdx = static_cast<int>(binding.action);
    if (targetIdx < 0 || targetIdx >= kNumActions)
        return;

    const std::uint32_t packed = packBinding(binding.statusType, binding.channel, binding.number);
    const auto unpacked = unpackBinding(binding.action, packed);

    // Ensure 1-to-1 hardware control mapping: unassign any other action using the same message & channel
    for (int i = 0; i < kNumActions; ++i)
    {
        if (i == targetIdx)
            continue;
        const std::uint32_t existing = bindings_[static_cast<std::size_t>(i)].load(std::memory_order_relaxed);
        if ((existing & kAssignedBit) == 0)
            continue;
        const auto eb = unpackBinding(static_cast<MidiRemoteAction>(i), existing);
        const bool sameMsg = (eb.statusType == unpacked.statusType && eb.number == unpacked.number);
        const bool chOverlap = (eb.channel == 0 || unpacked.channel == 0 || eb.channel == unpacked.channel);
        if (sameMsg && chOverlap)
            bindings_[static_cast<std::size_t>(i)].store(0u, std::memory_order_release);
    }

    bindings_[static_cast<std::size_t>(targetIdx)].store(packed, std::memory_order_release);
    bindingRevision_.fetch_add(1, std::memory_order_acq_rel);
}

void MidiRemoteMapper::clearBinding(MidiRemoteAction action) noexcept
{
    const int idx = static_cast<int>(action);
    if (idx < 0 || idx >= kNumActions)
        return;
    bindings_[static_cast<std::size_t>(idx)].store(0u, std::memory_order_release);
    bindingRevision_.fetch_add(1, std::memory_order_acq_rel);
}

void MidiRemoteMapper::clearAllBindings() noexcept
{
    for (auto& b : bindings_)
        b.store(0u, std::memory_order_release);
    bindingRevision_.fetch_add(1, std::memory_order_acq_rel);
}

std::optional<MidiRemoteBinding> MidiRemoteMapper::bindingFor(MidiRemoteAction action) const noexcept
{
    const int idx = static_cast<int>(action);
    if (idx < 0 || idx >= kNumActions)
        return std::nullopt;
    const std::uint32_t word = bindings_[static_cast<std::size_t>(idx)].load(std::memory_order_acquire);
    if ((word & kAssignedBit) == 0)
        return std::nullopt;
    return unpackBinding(action, word);
}

std::vector<MidiRemoteBinding> MidiRemoteMapper::allBindings() const
{
    std::vector<MidiRemoteBinding> out;
    for (int i = 0; i < kNumActions; ++i)
    {
        if (auto b = bindingFor(static_cast<MidiRemoteAction>(i)))
            out.push_back(*b);
    }
    return out;
}

void MidiRemoteMapper::setAllBindings(const std::vector<MidiRemoteBinding>& list) noexcept
{
    for (auto& b : bindings_)
        b.store(0u, std::memory_order_release);
    for (const auto& item : list)
        setBinding(item);
    bindingRevision_.fetch_add(1, std::memory_order_acq_rel);
}

void MidiRemoteMapper::armLearn(MidiRemoteAction action) noexcept
{
    const int idx = static_cast<int>(action);
    if (idx >= 0 && idx < kNumActions)
        learningAction_.store(idx, std::memory_order_release);
}

std::optional<MidiRemoteAction> MidiRemoteMapper::learningAction() const noexcept
{
    const int idx = learningAction_.load(std::memory_order_acquire);
    if (idx >= 0 && idx < kNumActions)
        return static_cast<MidiRemoteAction>(idx);
    return std::nullopt;
}

void MidiRemoteMapper::pushEvent(MidiRemoteAction action, float value) noexcept
{
    while (eventWriteFlag_.test_and_set(std::memory_order_acquire))
    {
    }
    const std::size_t head = eventHead_.load(std::memory_order_relaxed);
    const std::size_t next = (head + 1) & kEventQueueMask;
    if (next != eventTail_.load(std::memory_order_acquire))
    {
        eventRing_[head] = MidiRemoteEvent{action, value};
        eventHead_.store(next, std::memory_order_release);
    }
    eventWriteFlag_.clear(std::memory_order_release);
}

bool MidiRemoteMapper::popPendingEvent(MidiRemoteEvent& out) noexcept
{
    const std::size_t tail = eventTail_.load(std::memory_order_relaxed);
    const std::size_t head = eventHead_.load(std::memory_order_acquire);
    if (tail == head)
        return false;
    out = eventRing_[tail];
    eventTail_.store((tail + 1) & kEventQueueMask, std::memory_order_release);
    return true;
}

void MidiRemoteMapper::clearPendingEvents() noexcept
{
    eventTail_.store(eventHead_.load(std::memory_order_acquire), std::memory_order_release);
}

bool MidiRemoteMapper::processSysEx(const std::uint8_t* data, int size) noexcept
{
    if (!mmcEnabled_.load(std::memory_order_relaxed) || data == nullptr || size < 4)
        return false;

    // JUCE MidiMessage::getSysExData() may omit surrounding F0 / F7, while raw bytes include F0 .. F7.
    // Accept both forms of Universal Real-Time MMC: [F0] 7F <deviceId> 06 <subCommand> ... [F7]
    int offset = 0;
    if (data[0] == 0xF0)
        offset = 1;

    if (size - offset < 4)
        return false;
    if (data[offset] != 0x7F || data[offset + 2] != 0x06)
        return false;

    const std::uint8_t cmd = data[offset + 3];
    switch (cmd)
    {
        case 0x01: // MMC Stop
            pushEvent(MidiRemoteAction::Stop, 1.0f);
            return true;
        case 0x02: // MMC Play
        case 0x03: // MMC Deferred Play
            pushEvent(MidiRemoteAction::Play, 1.0f);
            return true;
        case 0x05: // MMC Rewind
            pushEvent(MidiRemoteAction::Rewind, 1.0f);
            return true;
        case 0x06: // MMC Record Strobe / Punch In
        case 0x07: // MMC Record Exit / Punch Out
            pushEvent(MidiRemoteAction::RecordToggle, 1.0f);
            return true;
        case 0x44: // MMC Locate (if locate 00:00:00:00 -> Rewind)
            pushEvent(MidiRemoteAction::Rewind, 1.0f);
            return true;
        default:
            return false;
    }
}

bool MidiRemoteMapper::processChannelMessage(std::uint8_t status, std::uint8_t data1, std::uint8_t data2) noexcept
{
    const std::uint8_t type = status & 0xF0u;
    if (type != 0x80u && type != 0x90u && type != 0xB0u)
        return false;

    const std::uint8_t channel = static_cast<std::uint8_t>((status & 0x0Fu) + 1u);
    const std::uint8_t num = static_cast<std::uint8_t>(data1 & 0x7Fu);
    const std::uint8_t val = static_cast<std::uint8_t>(data2 & 0x7Fu);
    const bool isNoteMsg = (type == 0x80u || type == 0x90u);
    const bool isNoteOn = (type == 0x90u && val > 0);
    const std::uint8_t matchType = isNoteMsg ? 0x90u : 0xB0u;

    // 1. Check active MIDI Learn first
    const int learnIdx = learningAction_.load(std::memory_order_acquire);
    if (learnIdx >= 0 && learnIdx < kNumActions)
    {
        const auto targetAction = static_cast<MidiRemoteAction>(learnIdx);
        const bool continuous = isContinuousAction(targetAction);

        // Continuous faders/knobs only learn CC messages; trigger buttons learn CC (press val > 0) or Note-On
        const bool acceptForLearn = continuous
                                        ? (type == 0xB0u)
                                        : ((type == 0xB0u && val > 0) || isNoteOn);
        if (acceptForLearn)
        {
            learningAction_.store(-1, std::memory_order_release);
            setBinding(MidiRemoteBinding{targetAction, matchType, channel, num});
            return true;
        }
        // Swallow the button release of a just-pressed control while still waiting, if applicable
        if (isNoteMsg && !isNoteOn)
            return true;
    }

    // 2. Match against configured bindings
    for (int i = 0; i < kNumActions; ++i)
    {
        const std::uint32_t word = bindings_[static_cast<std::size_t>(i)].load(std::memory_order_acquire);
        if ((word & kAssignedBit) == 0)
            continue;

        const auto b = unpackBinding(static_cast<MidiRemoteAction>(i), word);
        if (b.statusType != matchType || b.number != num)
            continue;
        if (b.channel != 0 && b.channel != channel)
            continue;

        const auto action = static_cast<MidiRemoteAction>(i);
        if (isContinuousAction(action))
        {
            if (type == 0xB0u)
                pushEvent(action, static_cast<float>(val) / 127.0f);
        }
        else if (isNoteMsg)
        {
            // Trigger only on Note-On, but consume Note-Off too so mapped pad/button never leaks to synth
            if (isNoteOn)
                pushEvent(action, 1.0f);
        }
        else if (type == 0xB0u)
        {
            // Momentary CC buttons send >= 64 (typically 127) on press and 0 on release; consume both!
            if (val >= 64)
                pushEvent(action, 1.0f);
        }
        return true;
    }

    return false;
}

} // namespace trami
