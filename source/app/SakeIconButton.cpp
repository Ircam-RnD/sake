#include "SakeIconButton.h"
#include "SakeLookAndFeel.h"

Sake::Application::IconButton::IconButton(juce::String const& name, void const* svgData, int svgSize)
: juce::Button(name)
, mDrawable(juce::Drawable::createFromImageData(svgData, static_cast<size_t>(svgSize)))
, mVBlankAttachment(this, [this](double timestamp)
                    {
                        // The ratio moves toward the target at a constant speed (like the icons of Partiels), so that
                        // a partial transition takes a partial duration
                        auto constexpr duration = 0.12;
                        auto const step = std::max(static_cast<float>((timestamp - mLastTimestamp) / duration), 0.0f);
                        mLastTimestamp = timestamp;
                        auto const ratio = std::clamp(mOverTarget, mOverRatio - step, mOverRatio + step);
                        if(std::abs(ratio - mOverRatio) > 0.0f)
                        {
                            mOverRatio = ratio;
                            repaint();
                        }
                    })
{
    jassert(mDrawable != nullptr);
    setTitle(name);
}

juce::Image Sake::Application::IconButton::getImage(int width, int height)
{
    if(mDrawable == nullptr || width <= 0 || height <= 0)
    {
        return {};
    }
    if(mImage.isValid() && mImage.getWidth() == width && mImage.getHeight() == height)
    {
        return mImage;
    }
    mImage = juce::Image(juce::Image::ARGB, width, height, true);
    juce::Graphics g(mImage);
    mDrawable->drawWithin(g, mImage.getBounds().toFloat(), juce::RectanglePlacement::centred, 1.0f);
    return mImage;
}

void Sake::Application::IconButton::paintButton(juce::Graphics& g, [[maybe_unused]] bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    auto const& currentLookAndFeel = getLookAndFeel();
    auto const isEnabled = juce::Button::isEnabled();
    // The icon is drawn inside the margin of the focus ring
    auto const bounds = getLocalBounds().toFloat().reduced(static_cast<float>(LookAndFeel::focusMargin));

    // The background fades in when the mouse is over the button
    auto const background = currentLookAndFeel.findColour(juce::TextButton::buttonColourId);
    auto const ratio = isEnabled ? (shouldDrawButtonAsDown ? 1.0f : mOverRatio) : 0.0f;
    if(ratio > 0.0f)
    {
        g.setColour(background.withMultipliedAlpha(ratio));
        g.fillRoundedRectangle(bounds, 6.0f);
    }

    // The icon is a mask filled with the colour of the state, in a square centred in the button (a button can be
    // narrower than its height)
    auto const side = std::min(bounds.getHeight() * 0.6f, bounds.getWidth());
    auto const area = bounds.withSizeKeepingCentre(side, side).toNearestInt();
    auto const scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    auto const image = getImage(juce::roundToInt(static_cast<float>(area.getWidth()) * scale), juce::roundToInt(static_cast<float>(area.getHeight()) * scale));
    if(!image.isValid())
    {
        return;
    }
    auto const normal = currentLookAndFeel.findColour(LookAndFeel::secondaryTextColourId);
    auto const over = currentLookAndFeel.findColour(juce::Label::textColourId);
    auto const colour = shouldDrawButtonAsDown ? currentLookAndFeel.findColour(LookAndFeel::accentColourId) : normal.interpolatedWith(over, ratio);
    g.setColour(colour.withMultipliedAlpha(isEnabled ? 1.0f : 0.5f));
    g.drawImageTransformed(image, juce::RectanglePlacement(juce::RectanglePlacement::stretchToFit).getTransformToFit(image.getBounds().toFloat(), area.toFloat()), true);

    if(LookAndFeel::isFocusVisible(*this) && isEnabled)
    {
        LookAndFeel::drawFocusRing(g, bounds, 6.0f, currentLookAndFeel.findColour(LookAndFeel::accentColourId));
    }
}

void Sake::Application::IconButton::mouseEnter(juce::MouseEvent const& event)
{
    mOverTarget = 1.0f;
    juce::Button::mouseEnter(event);
}

void Sake::Application::IconButton::mouseExit(juce::MouseEvent const& event)
{
    mOverTarget = 0.0f;
    juce::Button::mouseExit(event);
}
