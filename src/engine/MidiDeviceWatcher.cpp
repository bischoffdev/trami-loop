#include "engine/MidiDeviceWatcher.h"

#include <atomic>
#include <utility>

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <CoreMIDI/CoreMIDI.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#endif

namespace trami
{

#if defined(__APPLE__)

struct MidiDeviceWatcher::Impl
{
    MIDIClientRef client = 0;
    std::atomic<bool> active{false};
    std::function<void()> callback;

    explicit Impl(std::function<void()> cb)
        : callback(std::move(cb))
    {
        if (!callback)
            return;

        CFStringRef clientName = CFSTR("TramiLoop MIDI Device Watcher");
        auto* self = this;
        const OSStatus status = MIDIClientCreateWithBlock(
            clientName,
            &client,
            ^(const MIDINotification* notification)
            {
                if (notification == nullptr || !self->active.load(std::memory_order_acquire))
                    return;

                switch (notification->messageID)
                {
                    case kMIDIMsgObjectAdded:
                    case kMIDIMsgObjectRemoved:
                    case kMIDIMsgPropertyChanged:
                    case kMIDIMsgSetupChanged:
                        if (self->callback)
                            self->callback();
                        break;
                    case kMIDIMsgThruConnectionsChanged:
                    case kMIDIMsgSerialPortOwnerChanged:
                    case kMIDIMsgIOError:
                    default:
                        break;
                }
            });

        if (status == noErr && client != 0)
            active.store(true, std::memory_order_release);
    }

    ~Impl()
    {
        active.store(false, std::memory_order_release);
        if (client != 0)
        {
            MIDIClientDispose(client);
            client = 0;
        }
    }
};

#elif defined(_WIN32)

struct MidiDeviceWatcher::Impl
{
    HCMNOTIFICATION registration = nullptr;
    std::atomic<bool> active{false};
    std::function<void()> callback;

    static DWORD CALLBACK onMidiPortInterfaceChange(HCMNOTIFICATION,
                                                    PVOID context,
                                                    CM_NOTIFY_ACTION action,
                                                    PCM_NOTIFY_EVENT_DATA,
                                                    DWORD)
    {
        if (action == CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL ||
            action == CM_NOTIFY_ACTION_DEVICEINTERFACEREMOVAL)
        {
            if (auto* self = static_cast<Impl*>(context))
            {
                if (self->active.load(std::memory_order_acquire) && self->callback)
                    self->callback();
            }
        }
        return ERROR_SUCCESS;
    }

    explicit Impl(std::function<void()> cb)
        : callback(std::move(cb))
    {
        if (!callback)
            return;

        CM_NOTIFY_FILTER filter{};
        filter.cbSize = sizeof(filter);
        filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
        filter.u.DeviceInterface.ClassGuid = DEVINTERFACE_MIDI_INPUT;

        active.store(true, std::memory_order_release);
        if (CM_Register_Notification(&filter, this, &Impl::onMidiPortInterfaceChange, &registration) != CR_SUCCESS)
        {
            registration = nullptr;
            active.store(false, std::memory_order_release);
        }
    }

    ~Impl()
    {
        active.store(false, std::memory_order_release);
        if (registration != nullptr)
        {
            CM_Unregister_Notification(registration);
            registration = nullptr;
        }
    }
};

#else

struct MidiDeviceWatcher::Impl
{
    std::atomic<bool> active{false};
    explicit Impl(std::function<void()>) {}
};

#endif

MidiDeviceWatcher::MidiDeviceWatcher(std::function<void()> onDevicesChanged)
    : impl_(std::make_unique<Impl>(std::move(onDevicesChanged)))
{
}

MidiDeviceWatcher::~MidiDeviceWatcher() = default;

bool MidiDeviceWatcher::isActive() const noexcept
{
    return impl_ != nullptr && impl_->active.load(std::memory_order_acquire);
}

} // namespace trami
