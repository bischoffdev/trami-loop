#include <juce_gui_basics/juce_gui_basics.h>

#import <Cocoa/Cocoa.h>

namespace trami
{

void setProcessHeadlessBackgroundMac()
{
    @autoreleasepool
    {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
    }
}

juce::Image captureNativeComponentSnapshotMac(juce::Component& comp)
{
    auto* peer = comp.getPeer();
    if (peer == nullptr)
        return {};

    NSView* peerView = reinterpret_cast<NSView*>(peer->getNativeHandle());
    if (peerView == nil)
        return {};

    NSWindow* window = [peerView window];
    NSView* targetView = (window != nil && [window contentView] != nil) ? [window contentView] : peerView;
    const NSRect bounds = [targetView bounds];
    if (bounds.size.width < 4.0 || bounds.size.height < 4.0)
        return {};

    NSBitmapImageRep* rep = [targetView bitmapImageRepForCachingDisplayInRect:bounds];
    if (rep == nil)
        return {};

    [targetView cacheDisplayInRect:bounds toBitmapImageRep:rep];

    const int w = static_cast<int>([rep pixelsWide]);
    const int h = static_cast<int>([rep pixelsHigh]);
    if (w <= 0 || h <= 0)
        return {};

    juce::Image img(juce::Image::ARGB, w, h, true);
    juce::Image::BitmapData dst(img, juce::Image::BitmapData::writeOnly);

    const NSInteger bps = [rep bitsPerSample];
    const NSInteger spp = [rep samplesPerPixel];
    const unsigned char* srcData = [rep bitmapData];
    const NSInteger srcStride = [rep bytesPerRow];

    if (srcData != nullptr && bps == 8 && (spp == 3 || spp == 4))
    {
        for (int y = 0; y < h; ++y)
        {
            const unsigned char* row = srcData + static_cast<std::size_t>(y) * static_cast<std::size_t>(srcStride);
            for (int x = 0; x < w; ++x)
            {
                const unsigned char* px = row + static_cast<std::size_t>(x) * static_cast<std::size_t>(spp);
                const juce::uint8 r = px[0];
                const juce::uint8 g = px[1];
                const juce::uint8 b = px[2];
                const juce::uint8 a = (spp >= 4) ? px[3] : 255;
                dst.setPixelColour(x, y, juce::Colour::fromRGBA(r, g, b, a));
            }
        }
        return img;
    }

    return {};
}

} // namespace trami
