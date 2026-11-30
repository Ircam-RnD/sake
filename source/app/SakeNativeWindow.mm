#include "SakeNativeWindow.h"
#import <AppKit/AppKit.h>

namespace
{
    // The mask of the rounded corners, stretched between its insets to the size of the view
    NSImage* createMask(CGFloat radius)
    {
        auto const edge = 2.0 * radius + 1.0;
        auto* image = [NSImage imageWithSize:NSMakeSize(edge, edge)
                                     flipped:NO
                              drawingHandler:^BOOL(NSRect rect) {
                                [[NSColor blackColor] set];
                                [[NSBezierPath bezierPathWithRoundedRect:rect xRadius:radius yRadius:radius] fill];
                                return YES;
                              }];
        [image setCapInsets:NSEdgeInsetsMake(radius, radius, radius, radius)];
        [image setResizingMode:NSImageResizingModeStretch];
        return image;
    }
} // namespace

bool Sake::Application::NativeWindow::applyVibrancy(juce::Component& window, float cornerSize)
{
    auto* peer = window.getPeer();
    if(peer == nullptr)
    {
        return false;
    }
    auto* view = static_cast<NSView*>(peer->getNativeHandle());
    auto* nativeWindow = view != nil ? [view window] : nil;
    if(nativeWindow == nil)
    {
        return false;
    }
    if([[nativeWindow contentView] isKindOfClass:[NSVisualEffectView class]])
    {
        return true;
    }

    // The effect view replaces the view of JUCE as the content of the window, and contains it (the peer keeps its own
    // reference to its view and only moves the window)
    auto* effectView = [[NSVisualEffectView alloc] initWithFrame:[[nativeWindow contentView] frame]];
    [effectView setMaterial:NSVisualEffectMaterialPopover];
    [effectView setBlendingMode:NSVisualEffectBlendingModeBehindWindow];
    [effectView setState:NSVisualEffectStateActive];
    [effectView setMaskImage:createMask(static_cast<CGFloat>(cornerSize))];
    [effectView setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
    [view retain];
    [nativeWindow setContentView:effectView];
    [view setFrame:[effectView bounds]];
    [view setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
    [effectView addSubview:view];
    [view release];
    [effectView release];
    // The shadow follows the rounded corners of the mask
    [nativeWindow invalidateShadow];
    return true;
}

void Sake::Application::NativeWindow::setBelowMenus(juce::Component& window)
{
    if(auto* peer = window.getPeer())
    {
        auto* view = static_cast<NSView*>(peer->getNativeHandle());
        if(auto* nativeWindow = view != nil ? [view window] : nil)
        {
            [nativeWindow setLevel:NSFloatingWindowLevel];
        }
    }
}
