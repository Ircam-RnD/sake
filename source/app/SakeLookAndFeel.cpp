#include "SakeLookAndFeel.h"
#include "SakeNativeWindow.h"

namespace
{
    // The radius of the corners of the controls
    auto constexpr cornerSize = 6.0f;

    // The thickness of the focus ring, drawn in the margin of the controls
    auto constexpr focusThickness = 1.5f;

    // Gets the area of a control inside its bounds (without the margin of the focus ring)
    juce::Rectangle<float> getFieldArea(int width, int height)
    {
        return juce::Rectangle<int>(width, height).toFloat().reduced(static_cast<float>(Sake::Application::LookAndFeel::focusMargin));
    }

    // The property that marks the primary buttons
    auto constexpr primaryProperty = "sakePrimary";

    // The property that stores the position of the knob of a switch (0 when off, 1 when on), and the duration of its
    // move from one side to the other in milliseconds
    auto constexpr switchPositionProperty = "sakeSwitchPosition";
    auto constexpr switchDuration = 140.0;

    // The colours of a mode
    struct Palette
    {
        juce::Colour background;
        juce::Colour surface;
        juce::Colour control;
        juce::Colour border;
        juce::Colour text;
        juce::Colour secondaryText;
        juce::Colour accent;
        juce::Colour accentText;
        juce::Colour success;
        juce::Colour warning;
        juce::Colour error;
    };

    Palette getPalette(bool dark)
    {
        if(dark)
        {
            return {juce::Colour(0xff1c1c21), juce::Colour(0xff26262c), juce::Colour(0xff33333a), juce::Colour(0xff3f3f48), juce::Colour(0xfff1f1f4), juce::Colour(0xff9b9ba6), juce::Colour(0xff7c86f2), juce::Colours::white, juce::Colour(0xff4cc47a), juce::Colour(0xffe8a93a), juce::Colour(0xfff06a6a)};
        }
        return {juce::Colour(0xfff4f4f7), juce::Colours::white, juce::Colour(0xffe9e9ee), juce::Colour(0xffd6d6de), juce::Colour(0xff1d1d22), juce::Colour(0xff6b6b76), juce::Colour(0xff4c57d1), juce::Colours::white, juce::Colour(0xff23914c), juce::Colour(0xffc07a00), juce::Colour(0xffd43a3a)};
    }

    // Converts a text to uppercase, including the accented Latin letters (juce::String::toUpperCase depends on the C
    // locale, which only converts the ASCII letters), so that the translated headers keep their accents
    juce::String toUpperCase(juce::String const& text)
    {
        // The lowercase letters of Latin Extended-A follow their uppercase letter, at an odd or an even position
        auto const isLowerExtendedA = [](juce::uint32 character)
        {
            if(character >= 0x100u && character < 0x138u)
            {
                return character % 2u == 1u && character != 0x131u; // Ā ā ... Ķ ķ (except the dotless ı)
            }
            if(character > 0x138u && character < 0x149u)
            {
                return character % 2u == 0u; // Ĺ ĺ ... Ň ň
            }
            if(character > 0x149u && character < 0x178u)
            {
                return character % 2u == 1u; // Ŋ ŋ ... Œ œ ... Ŷ ŷ
            }
            if(character > 0x178u && character < 0x17fu)
            {
                return character % 2u == 0u; // Ź ź ... Ž ž
            }
            return false;
        };

        juce::String result;
        result.preallocateBytes(text.getNumBytesAsUTF8());
        for(auto const character : text)
        {
            auto const code = static_cast<juce::uint32>(character);
            if(code >= 0xe0u && code <= 0xfeu && code != 0xf7u)
            {
                result += static_cast<juce::juce_wchar>(code - 0x20u); // à -> À (Latin-1 Supplement)
            }
            else if(code == 0xffu)
            {
                result += static_cast<juce::juce_wchar>(0x178u); // ÿ -> Ÿ
            }
            else if(isLowerExtendedA(code))
            {
                result += static_cast<juce::juce_wchar>(code - 1u);
            }
            else
            {
                result += juce::CharacterFunctions::toUpperCase(character);
            }
        }
        return result;
    }

    bool isPrimary(juce::Component const& component)
    {
        return static_cast<bool>(component.getProperties().getWithDefault(primaryProperty, false));
    }
} // namespace

Sake::Application::LookAndFeel::LookAndFeel()
{
    setColours(juce::Desktop::getInstance().isDarkModeActive());
    juce::Desktop::getInstance().addDarkModeSettingListener(this);
    juce::Desktop::getInstance().addFocusChangeListener(this);
}

Sake::Application::LookAndFeel::~LookAndFeel()
{
    stopTimer();
    juce::Desktop::getInstance().removeFocusChangeListener(this);
    juce::Desktop::getInstance().removeDarkModeSettingListener(this);
}

bool Sake::Application::LookAndFeel::isFocusVisible(juce::Component& component)
{
    if(!component.hasKeyboardFocus(false) || component.isMouseButtonDown())
    {
        return false;
    }
    auto const* lookAndFeel = dynamic_cast<LookAndFeel*>(&component.getLookAndFeel());
    return lookAndFeel == nullptr || lookAndFeel->mIsFocusFromKeyboard;
}

void Sake::Application::LookAndFeel::globalFocusChanged(juce::Component* focusedComponent)
{
    // The focus is shown only if it moves to another component with the tab key (the listeners are called
    // asynchronously, while the key is still down): a click, or a component that gets the focus back (for instance
    // when a menu or a tooltip closes), does not show it
    if(focusedComponent != mFocusedComponent.getComponent())
    {
        mIsFocusFromKeyboard = juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::tabKey);
    }
    if(mFocusedComponent != nullptr)
    {
        mFocusedComponent->repaint();
    }
    mFocusedComponent = focusedComponent;
    if(focusedComponent != nullptr)
    {
        focusedComponent->repaint();
    }
}

bool Sake::Application::LookAndFeel::isDark() const noexcept
{
    return mIsDark;
}

void Sake::Application::LookAndFeel::setPrimary(juce::Button& button)
{
    button.getProperties().set(primaryProperty, true);
    button.repaint();
}

void Sake::Application::LookAndFeel::drawFocusRing(juce::Graphics& g, juce::Rectangle<float> const& area, float radius, juce::Colour const& colour)
{
    g.setColour(colour.withAlpha(0.5f));
    g.drawRoundedRectangle(area.expanded(focusThickness), radius + focusThickness, focusThickness);
}

void Sake::Application::LookAndFeel::alignEditor(juce::Label& label, juce::TextEditor& editor)
{
    editor.setJustification(label.getJustificationType());
    editor.setBorder(label.getLookAndFeel().getLabelBorderSize(label));
    editor.setIndents(0, 0);
}

void Sake::Application::LookAndFeel::darkModeSettingChanged()
{
    auto const dark = juce::Desktop::getInstance().isDarkModeActive();
    if(dark == mIsDark)
    {
        return;
    }
    setColours(dark);
    // The components copy some colours (for instance the text of the editors), so they are notified of the change
    for(auto i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
    {
        if(auto* component = juce::Desktop::getInstance().getComponent(i))
        {
            component->sendLookAndFeelChange();
            component->repaint();
        }
    }
}

void Sake::Application::LookAndFeel::timerCallback()
{
    // The knobs move toward their state at a constant speed, so that a move interrupted by a new click takes a partial
    // duration
    auto const now = juce::Time::getMillisecondCounterHiRes();
    auto const step = std::max((now - mLastAnimationTime) / switchDuration, 0.0);
    mLastAnimationTime = now;
    std::erase_if(mAnimatedSwitches, [step](auto& button)
                  {
                      if(button == nullptr)
                      {
                          return true;
                      }
                      auto& properties = button->getProperties();
                      auto const target = button->getToggleState() ? 1.0 : 0.0;
                      auto const position = static_cast<double>(properties.getWithDefault(switchPositionProperty, target));
                      auto const newPosition = std::clamp(target, position - step, position + step);
                      properties.set(switchPositionProperty, newPosition);
                      button->repaint();
                      return std::abs(newPosition - target) <= 0.0;
                  });
    if(mAnimatedSwitches.empty())
    {
        stopTimer();
    }
}

void Sake::Application::LookAndFeel::setColours(bool dark)
{
    mIsDark = dark;
    auto const palette = getPalette(dark);
    // clang-format off
    setColourScheme(
    {
          palette.background    // windowBackground
        , palette.surface       // widgetBackground
        , palette.surface       // menuBackground
        , palette.border        // outline
        , palette.text          // defaultText
        , palette.accent        // defaultFill
        , palette.accentText    // highlightedText
        , palette.accent        // highlightedFill
        , palette.text          // menuText
    });
    // clang-format on

    setColour(secondaryTextColourId, palette.secondaryText);
    setColour(accentColourId, palette.accent);
    setColour(surfaceColourId, palette.surface);
    setColour(borderColourId, palette.border);
    setColour(successColourId, palette.success);
    setColour(warningColourId, palette.warning);
    setColour(errorColourId, palette.error);

    setColour(juce::ResizableWindow::backgroundColourId, palette.background);
    setColour(juce::DocumentWindow::backgroundColourId, palette.background);
    setColour(juce::TextButton::buttonColourId, palette.control);
    setColour(juce::TextButton::buttonOnColourId, palette.accent);
    setColour(juce::TextButton::textColourOffId, palette.text);
    setColour(juce::TextButton::textColourOnId, palette.accentText);
    setColour(juce::ToggleButton::textColourId, palette.text);
    setColour(juce::ToggleButton::tickColourId, palette.accent);
    setColour(juce::ToggleButton::tickDisabledColourId, palette.border);
    setColour(juce::TextEditor::backgroundColourId, palette.surface);
    setColour(juce::TextEditor::textColourId, palette.text);
    setColour(juce::TextEditor::outlineColourId, palette.border);
    setColour(juce::TextEditor::focusedOutlineColourId, palette.accent);
    setColour(juce::TextEditor::highlightColourId, palette.accent.withAlpha(0.3f));
    setColour(juce::TextEditor::highlightedTextColourId, palette.text);
    setColour(juce::CaretComponent::caretColourId, palette.accent);
    setColour(juce::Label::textColourId, palette.text);
    setColour(juce::Label::textWhenEditingColourId, palette.text);
    setColour(juce::ComboBox::backgroundColourId, palette.surface);
    setColour(juce::ComboBox::textColourId, palette.text);
    setColour(juce::ComboBox::outlineColourId, palette.border);
    setColour(juce::ComboBox::arrowColourId, palette.secondaryText);
    setColour(juce::ComboBox::focusedOutlineColourId, palette.accent);
    // The background of the menus is not opaque, so that their windows are transparent outside their rounded corners
    setColour(juce::PopupMenu::backgroundColourId, palette.surface.withAlpha(0.99f));
    setColour(juce::PopupMenu::textColourId, palette.text);
    setColour(juce::PopupMenu::headerTextColourId, palette.secondaryText);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, palette.accent);
    setColour(juce::PopupMenu::highlightedTextColourId, palette.accentText);
    setColour(juce::ListBox::backgroundColourId, palette.surface);
    setColour(juce::ListBox::outlineColourId, palette.border);
    setColour(juce::ListBox::textColourId, palette.text);
    setColour(juce::TableHeaderComponent::backgroundColourId, palette.surface);
    setColour(juce::TableHeaderComponent::textColourId, palette.secondaryText);
    setColour(juce::TableHeaderComponent::outlineColourId, palette.border);
    setColour(juce::TableHeaderComponent::highlightColourId, palette.control);
    setColour(juce::ScrollBar::thumbColourId, palette.secondaryText.withAlpha(0.5f));
    setColour(juce::ScrollBar::trackColourId, juce::Colours::transparentBlack);
    setColour(juce::PropertyComponent::backgroundColourId, palette.surface);
    setColour(juce::PropertyComponent::labelTextColourId, palette.text);
    setColour(juce::BooleanPropertyComponent::backgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::BooleanPropertyComponent::outlineColourId, juce::Colours::transparentBlack);
    setColour(juce::TextPropertyComponent::backgroundColourId, palette.surface);
    setColour(juce::TextPropertyComponent::outlineColourId, palette.border);
    setColour(juce::TextPropertyComponent::textColourId, palette.text);
    setColour(juce::TooltipWindow::backgroundColourId, dark ? palette.control : palette.surface);
    setColour(juce::TooltipWindow::textColourId, palette.text);
    setColour(juce::TooltipWindow::outlineColourId, juce::Colours::transparentBlack);
    setColour(juce::ProgressBar::backgroundColourId, palette.control);
    setColour(juce::ProgressBar::foregroundColourId, palette.accent);
    setColour(juce::HyperlinkButton::textColourId, palette.accent);
}

void Sake::Application::LookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button, juce::Colour const& backgroundColour, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    auto const area = getFieldArea(button.getWidth(), button.getHeight());
    auto const primary = isPrimary(button) || button.getToggleState();
    auto colour = primary ? findColour(accentColourId) : backgroundColour;
    if(!button.isEnabled())
    {
        colour = colour.withMultipliedAlpha(0.5f);
    }
    else if(shouldDrawButtonAsDown)
    {
        colour = mIsDark ? colour.brighter(0.25f) : colour.darker(0.15f);
    }
    else if(shouldDrawButtonAsHighlighted)
    {
        colour = mIsDark ? colour.brighter(0.12f) : colour.darker(0.06f);
    }
    g.setColour(colour);
    g.fillRoundedRectangle(area, cornerSize);
    if(!primary)
    {
        g.setColour(findColour(borderColourId).withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.5f));
        g.drawRoundedRectangle(area.reduced(0.5f), cornerSize, 1.0f);
    }
    if(isFocusVisible(button) && button.isEnabled())
    {
        drawFocusRing(g, area, cornerSize, findColour(accentColourId));
    }
}

void Sake::Application::LookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& button, [[maybe_unused]] bool shouldDrawButtonAsHighlighted, [[maybe_unused]] bool shouldDrawButtonAsDown)
{
    auto const primary = isPrimary(button) || button.getToggleState();
    auto const colour = primary ? findColour(juce::TextButton::textColourOnId) : findColour(juce::TextButton::textColourOffId);
    g.setColour(colour.withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.5f));
    g.setFont(getTextButtonFont(button, button.getHeight()));
    g.drawFittedText(button.getButtonText(), button.getLocalBounds().reduced(8 + focusMargin, focusMargin), juce::Justification::centred, 1);
}

juce::Font Sake::Application::LookAndFeel::getTextButtonFont(juce::TextButton& button, int buttonHeight)
{
    return juce::Font(juce::FontOptions(std::clamp(static_cast<float>(buttonHeight) * 0.6f, 13.0f, 14.0f), isPrimary(button) ? juce::Font::bold : juce::Font::plain));
}

void Sake::Application::LookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button, bool shouldDrawButtonAsHighlighted, [[maybe_unused]] bool shouldDrawButtonAsDown)
{
    // A switch followed by the text of the button, or aligned with the right side of the button without text (inside
    // the margin of its focus ring)
    static auto constexpr switchWidth = 28.0f;
    static auto constexpr switchHeight = 16.0f;
    auto const bounds = button.getLocalBounds().toFloat();
    auto const switchX = button.getButtonText().isEmpty() ? bounds.getRight() - static_cast<float>(focusMargin) - switchWidth : bounds.getX() + static_cast<float>(focusMargin);
    auto const track = juce::Rectangle<float>(switchWidth, switchHeight).withPosition(switchX, bounds.getCentreY() - switchHeight / 2.0f);
    auto const alpha = button.isEnabled() ? 1.0f : 0.5f;

    // The knob is drawn at its current position, and starts to move toward its state if it is elsewhere (the first
    // drawing of a switch places the knob without animation)
    auto& properties = button.getProperties();
    auto const target = button.getToggleState() ? 1.0 : 0.0;
    if(!properties.contains(switchPositionProperty))
    {
        properties.set(switchPositionProperty, target);
    }
    auto const position = static_cast<double>(properties[switchPositionProperty]);
    if(std::abs(position - target) > 0.0 && std::find(mAnimatedSwitches.cbegin(), mAnimatedSwitches.cend(), &button) == mAnimatedSwitches.cend())
    {
        if(mAnimatedSwitches.empty())
        {
            mLastAnimationTime = juce::Time::getMillisecondCounterHiRes();
            startTimerHz(60);
        }
        mAnimatedSwitches.push_back(&button);
    }
    // An ease in and out of the position
    auto const ratio = static_cast<float>(position * position * (3.0 - 2.0 * position));

    auto trackColour = findColour(borderColourId).interpolatedWith(findColour(accentColourId), ratio);
    if(shouldDrawButtonAsHighlighted && button.isEnabled())
    {
        trackColour = mIsDark ? trackColour.brighter(0.15f) : trackColour.darker(0.08f);
    }
    g.setColour(trackColour.withMultipliedAlpha(alpha));
    g.fillRoundedRectangle(track, switchHeight / 2.0f);
    auto const knobSize = switchHeight - 4.0f;
    auto const knobX = track.getX() + 2.0f + (track.getWidth() - knobSize - 4.0f) * ratio;
    auto const knob = juce::Rectangle<float>(knobSize, knobSize).withPosition(knobX, track.getY() + 2.0f);
    g.setColour(juce::Colours::black.withAlpha(0.15f * alpha));
    g.fillEllipse(knob.translated(0.0f, 0.5f));
    g.setColour(juce::Colours::white.withMultipliedAlpha(alpha));
    g.fillEllipse(knob);
    if(isFocusVisible(button))
    {
        drawFocusRing(g, track, switchHeight / 2.0f, findColour(accentColourId));
    }

    auto const text = button.getButtonText();
    if(text.isNotEmpty())
    {
        g.setColour(button.findColour(juce::ToggleButton::textColourId).withMultipliedAlpha(alpha));
        g.setFont(juce::FontOptions(14.0f));
        g.drawFittedText(text, bounds.withTrimmedLeft(switchWidth + 10.0f).toNearestInt(), juce::Justification::centredLeft, 2);
    }
}

void Sake::Application::LookAndFeel::drawLabel(juce::Graphics& g, juce::Label& label)
{
    // The editable labels (for instance the texts and the numbers of the properties) look like the text editors
    auto const field = getFieldArea(label.getWidth(), label.getHeight());
    auto const alpha = label.isEnabled() ? 1.0f : 0.5f;
    auto const background = label.findColour(juce::Label::backgroundColourId);
    auto const outline = label.findColour(juce::Label::outlineColourId);
    if(!background.isTransparent())
    {
        g.setColour(background.withMultipliedAlpha(alpha));
        g.fillRoundedRectangle(field, cornerSize);
    }
    if(!label.isBeingEdited())
    {
        g.setColour(label.findColour(juce::Label::textColourId).withMultipliedAlpha(alpha));
        g.setFont(getLabelFont(label));
        auto const textArea = getLabelBorderSize(label).subtractedFrom(label.getLocalBounds());
        g.drawFittedText(label.getText(), textArea, label.getJustificationType(), std::max(1, static_cast<int>(static_cast<float>(textArea.getHeight()) / getLabelFont(label).getHeight())), label.getMinimumHorizontalScale());
    }
    if(!outline.isTransparent())
    {
        g.setColour(outline.withMultipliedAlpha(alpha));
        g.drawRoundedRectangle(field.reduced(0.5f), cornerSize, 1.0f);
    }
}

void Sake::Application::LookAndFeel::fillTextEditorBackground(juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    // The editors of the labels without outline have no rounded corners, whereas the editors of the fields (the labels
    // with an outline, for instance the numbers and the texts of the properties) keep the shape of the field
    auto const* label = dynamic_cast<juce::Label*>(editor.getParentComponent());
    if(label != nullptr && label->findColour(juce::Label::outlineColourId).isTransparent())
    {
        g.fillAll(editor.findColour(juce::TextEditor::backgroundColourId));
        return;
    }
    g.setColour(editor.findColour(juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle(getFieldArea(width, height), cornerSize);
}

void Sake::Application::LookAndFeel::drawTextEditorOutline(juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    auto const* label = dynamic_cast<juce::Label*>(editor.getParentComponent());
    if(!editor.isEnabled() || (label != nullptr && label->findColour(juce::Label::outlineColourId).isTransparent()))
    {
        return;
    }
    auto const field = getFieldArea(width, height);
    g.setColour(editor.findColour(juce::TextEditor::outlineColourId));
    g.drawRoundedRectangle(field.reduced(0.5f), cornerSize, 1.0f);
    if(editor.hasKeyboardFocus(true) && !editor.isReadOnly())
    {
        drawFocusRing(g, field, cornerSize, editor.findColour(juce::TextEditor::focusedOutlineColourId));
    }
}

void Sake::Application::LookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, [[maybe_unused]] bool isButtonDown, [[maybe_unused]] int buttonX, [[maybe_unused]] int buttonY, [[maybe_unused]] int buttonW, [[maybe_unused]] int buttonH, juce::ComboBox& box)
{
    auto const field = getFieldArea(width, height);
    auto const alpha = box.isEnabled() ? 1.0f : 0.5f;
    g.setColour(box.findColour(juce::ComboBox::backgroundColourId).withMultipliedAlpha(alpha));
    g.fillRoundedRectangle(field, cornerSize);
    g.setColour(box.findColour(juce::ComboBox::outlineColourId).withMultipliedAlpha(alpha));
    g.drawRoundedRectangle(field.reduced(0.5f), cornerSize, 1.0f);
    if(isFocusVisible(box))
    {
        drawFocusRing(g, field, cornerSize, box.findColour(juce::ComboBox::focusedOutlineColourId));
    }

    // A chevron if the box has a choice
    if(box.getNumItems() <= 1)
    {
        return;
    }
    auto const centre = juce::Point<float>(static_cast<float>(width) - 14.0f, static_cast<float>(height) / 2.0f);
    juce::Path chevron;
    chevron.startNewSubPath(centre.x - 4.0f, centre.y - 2.0f);
    chevron.lineTo(centre.x, centre.y + 2.0f);
    chevron.lineTo(centre.x + 4.0f, centre.y - 2.0f);
    g.setColour(box.findColour(juce::ComboBox::arrowColourId).withMultipliedAlpha(alpha));
    g.strokePath(chevron, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void Sake::Application::LookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    label.setBounds(4, 1, box.getWidth() - 30, box.getHeight() - 2);
    label.setFont(getComboBoxFont(box));
}

void Sake::Application::LookAndFeel::drawPopupMenuBackground(juce::Graphics& g, int width, int height)
{
    // The translucent tint of the panel over the native blur of the desktop (macOS), or an opaque surface
    auto const bounds = juce::Rectangle<int>(width, height).toFloat();
    g.setColour(mHasMenuVibrancy ? findColour(juce::ResizableWindow::backgroundColourId).withMultipliedAlpha(vibrancyTintAlpha) : findColour(juce::PopupMenu::backgroundColourId).withAlpha(1.0f));
    g.fillRoundedRectangle(bounds, cornerSize);
    g.setColour(findColour(borderColourId));
    g.drawRoundedRectangle(bounds.reduced(0.5f), cornerSize, 1.0f);
}

void Sake::Application::LookAndFeel::preparePopupMenuWindow(juce::Component& newWindow)
{
    // The window of the menu is already on the desktop and is not opaque (see PopupMenu::backgroundColourId)
    mHasMenuVibrancy = NativeWindow::applyVibrancy(newWindow, cornerSize);
    newWindow.repaint();
}

juce::Font Sake::Application::LookAndFeel::getPopupMenuFont()
{
    // The size of the texts of the panel, like the native menus
    return juce::Font(juce::FontOptions(13.0f));
}

int Sake::Application::LookAndFeel::getPopupMenuBorderSize()
{
    // The items are inside the rounded corners
    return 4;
}

void Sake::Application::LookAndFeel::drawMenuItem(juce::Graphics& g, juce::LookAndFeel& lookAndFeel, juce::Rectangle<float> const& area, MenuItemAppearance const& item)
{
    static auto constexpr radius = 4.0f;
    static auto constexpr indent = 8.0f;
    auto const isHighlighted = item.isEnabled && item.isHighlighted;
    if(isHighlighted)
    {
        g.setColour(lookAndFeel.findColour(juce::PopupMenu::highlightedBackgroundColourId));
        g.fillRoundedRectangle(area, radius);
    }
    auto const alpha = item.isEnabled ? 1.0f : 0.5f;
    auto const textColour = isHighlighted ? lookAndFeel.findColour(juce::PopupMenu::highlightedTextColourId) : lookAndFeel.findColour(item.isEmphasized ? static_cast<int>(accentColourId) : static_cast<int>(juce::Label::textColourId));
    auto const detailColour = isHighlighted ? textColour : lookAndFeel.findColour(item.detailColourId);
    auto textArea = area.reduced(indent, 0.0f).toNearestInt();
    g.setFont(lookAndFeel.getPopupMenuFont());
    if(item.detail.isNotEmpty())
    {
        g.setColour(detailColour.withMultipliedAlpha(alpha));
        g.drawText(item.detail, textArea, juce::Justification::centredRight, false);
        textArea.removeFromRight(juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), item.detail) + static_cast<int>(indent));
    }
    g.setColour(textColour.withMultipliedAlpha(alpha));
    g.drawFittedText(item.text, textArea, juce::Justification::centredLeft, 1);
}

void Sake::Application::LookAndFeel::getIdealPopupMenuItemSize(juce::String const& text, bool isSeparator, [[maybe_unused]] int standardMenuItemHeight, int& idealWidth, int& idealHeight)
{
    // The items have the height of the rows of the panel, with room for their detail on the right
    if(isSeparator)
    {
        idealWidth = 50;
        idealHeight = 9;
        return;
    }
    idealHeight = menuItemHeight;
    idealWidth = juce::GlyphArrangement::getStringWidthInt(getPopupMenuFont(), text) + 64;
}

void Sake::Application::LookAndFeel::drawPopupMenuItem(juce::Graphics& g, juce::Rectangle<int> const& area, bool isSeparator, bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu, juce::String const& text, juce::String const& shortcutKeyText, [[maybe_unused]] juce::Drawable const* icon, juce::Colour const* textColour)
{
    // The items are drawn like the rows of the panel: the separators like its separators, and the shortcut, the arrow
    // of a submenu, or the tick on the right
    auto const itemArea = area.toFloat().reduced(2.0f, 0.0f);
    if(isSeparator)
    {
        g.setColour(findColour(borderColourId));
        g.fillRect(itemArea.reduced(8.0f, 0.0f).withSizeKeepingCentre(itemArea.getWidth() - 16.0f, 1.0f));
        return;
    }
    MenuItemAppearance item;
    item.text = text;
    if(shortcutKeyText.isNotEmpty())
    {
        item.detail = shortcutKeyText;
    }
    else if(hasSubMenu)
    {
        item.detail = juce::String(juce::CharPointer_UTF8("\xe2\x80\xba"));
    }
    else if(isTicked)
    {
        item.detail = juce::String(juce::CharPointer_UTF8("\xe2\x9c\x93"));
        item.detailColourId = juce::Label::textColourId;
    }
    item.isEnabled = isActive;
    item.isHighlighted = isHighlighted;
    // An item with a colour is emphasized (for instance an available release)
    item.isEmphasized = textColour != nullptr;
    drawMenuItem(g, *this, itemArea, item);
}

int Sake::Application::LookAndFeel::getCallOutBoxBorderSize([[maybe_unused]] juce::CallOutBox const& box)
{
    // A thin margin around the content (the boxes edit a single setting)
    return 8;
}

juce::PopupMenu::Options Sake::Application::LookAndFeel::getOptionsForComboBoxPopupMenu(juce::ComboBox& box, juce::Label& label)
{
    // The menu is aligned with the right side of the field of the box (and is at least as wide as the field)
    auto const field = box.getScreenBounds().reduced(focusMargin);
    auto menuWidth = field.getWidth();
    if(auto const* menu = box.getRootMenu())
    {
        for(juce::PopupMenu::MenuItemIterator iterator(*menu); iterator.next();)
        {
            auto const& item = iterator.getItem();
            auto itemWidth = 0;
            auto itemHeight = 0;
            getIdealPopupMenuItemSize(item.text, item.isSeparator, -1, itemWidth, itemHeight);
            menuWidth = std::max(menuWidth, itemWidth);
        }
    }
    auto const target = juce::Rectangle<int>(field.getRight() - menuWidth, field.getY(), menuWidth, field.getHeight());
    return juce::LookAndFeel_V4::getOptionsForComboBoxPopupMenu(box, label).withTargetScreenArea(target).withMinimumWidth(menuWidth);
}

void Sake::Application::LookAndFeel::drawCallOutBoxBackground([[maybe_unused]] juce::CallOutBox& box, juce::Graphics& g, juce::Path const& path, juce::Image& cachedImage)
{
    // An opaque surface with a border and a light shadow (the shadow is cached)
    if(cachedImage.isNull())
    {
        cachedImage = juce::Image(juce::Image::ARGB, box.getWidth(), box.getHeight(), true);
        juce::Graphics shadowGraphics(cachedImage);
        juce::DropShadow(juce::Colours::black.withAlpha(mIsDark ? 0.5f : 0.25f), 10, {0, 2}).drawForPath(shadowGraphics, path);
    }
    g.setColour(juce::Colours::black);
    g.drawImageAt(cachedImage, 0, 0);
    g.setColour(findColour(juce::ResizableWindow::backgroundColourId));
    g.fillPath(path);
    g.setColour(findColour(borderColourId));
    g.strokePath(path, juce::PathStrokeType(1.0f));
}

void Sake::Application::LookAndFeel::drawScrollbar(juce::Graphics& g, [[maybe_unused]] juce::ScrollBar& scrollbar, int x, int y, int width, int height, bool isScrollbarVertical, int thumbStartPosition, int thumbSize, bool isMouseOver, bool isMouseDown)
{
    auto const thumb = isScrollbarVertical ? juce::Rectangle<int>(x, thumbStartPosition, width, thumbSize) : juce::Rectangle<int>(thumbStartPosition, y, thumbSize, height);
    auto const colour = findColour(juce::ScrollBar::thumbColourId);
    g.setColour(isMouseDown ? colour.withMultipliedAlpha(1.6f) : (isMouseOver ? colour.withMultipliedAlpha(1.3f) : colour));
    auto const area = thumb.toFloat().reduced(2.0f);
    g.fillRoundedRectangle(area, std::min(area.getWidth(), area.getHeight()) / 2.0f);
}

int Sake::Application::LookAndFeel::getDefaultScrollbarWidth()
{
    return 10;
}

void Sake::Application::LookAndFeel::drawTableHeaderBackground(juce::Graphics& g, juce::TableHeaderComponent& header)
{
    g.fillAll(header.findColour(juce::TableHeaderComponent::backgroundColourId));
    g.setColour(header.findColour(juce::TableHeaderComponent::outlineColourId));
    g.fillRect(header.getLocalBounds().removeFromBottom(1));
}

void Sake::Application::LookAndFeel::drawTableHeaderColumn(juce::Graphics& g, juce::TableHeaderComponent& header, juce::String const& columnName, [[maybe_unused]] int columnId, int width, int height, bool isMouseOver, bool isMouseDown, int columnFlags)
{
    // Only the columns that can be sorted react to the mouse, and the sorted column shows its order
    auto const isSortable = (columnFlags & juce::TableHeaderComponent::sortable) != 0;
    if(isSortable && (isMouseDown || isMouseOver))
    {
        g.setColour(header.findColour(juce::TableHeaderComponent::highlightColourId).withAlpha(isMouseDown ? 0.8f : 0.5f));
        g.fillRect(0, 0, width, height - 1);
    }
    g.setColour(header.findColour(juce::TableHeaderComponent::outlineColourId));
    g.fillRect(width - 1, 4, 1, height - 9);
    auto textArea = juce::Rectangle<int>(6, 0, width - 12, height);
    auto const isSortedForwards = (columnFlags & juce::TableHeaderComponent::sortedForwards) != 0;
    auto const isSortedBackwards = (columnFlags & juce::TableHeaderComponent::sortedBackwards) != 0;
    g.setColour(header.findColour(juce::TableHeaderComponent::textColourId));
    if(isSortedForwards || isSortedBackwards)
    {
        auto const centre = textArea.removeFromRight(10).toFloat().getCentre();
        auto const direction = isSortedForwards ? 1.0f : -1.0f;
        juce::Path chevron;
        chevron.startNewSubPath(centre.x - 3.0f, centre.y - 1.5f * direction);
        chevron.lineTo(centre.x, centre.y + 1.5f * direction);
        chevron.lineTo(centre.x + 3.0f, centre.y - 1.5f * direction);
        g.strokePath(chevron, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.drawFittedText(columnName, textArea, juce::Justification::centredLeft, 1);
}

void Sake::Application::LookAndFeel::drawPropertyPanelSectionHeader(juce::Graphics& g, juce::String const& name, bool isOpen, int width, int height)
{
    auto const buttonSize = static_cast<float>(height) * 0.5f;
    auto const buttonIndent = (static_cast<float>(height) - buttonSize) * 0.5f;
    juce::Path chevron;
    auto const centre = juce::Point<float>(buttonIndent + buttonSize * 0.5f, static_cast<float>(height) * 0.5f);
    if(isOpen)
    {
        chevron.startNewSubPath(centre.x - 4.0f, centre.y - 2.0f);
        chevron.lineTo(centre.x, centre.y + 2.0f);
        chevron.lineTo(centre.x + 4.0f, centre.y - 2.0f);
    }
    else
    {
        chevron.startNewSubPath(centre.x - 2.0f, centre.y - 4.0f);
        chevron.lineTo(centre.x + 2.0f, centre.y);
        chevron.lineTo(centre.x - 2.0f, centre.y + 4.0f);
    }
    g.setColour(findColour(secondaryTextColourId));
    g.strokePath(chevron, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    auto const textX = juce::roundToInt(buttonIndent * 2.0f + buttonSize);
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.drawText(toUpperCase(name), textX, 0, std::max(width - textX - 4, 0), height, juce::Justification::centredLeft, true);
}

void Sake::Application::LookAndFeel::drawPropertyComponentBackground(juce::Graphics& g, int width, int height, juce::PropertyComponent& component)
{
    g.setColour(component.findColour(juce::PropertyComponent::backgroundColourId));
    g.fillRect(0, 0, width, height);
    g.setColour(findColour(borderColourId).withAlpha(0.6f));
    g.fillRect(12, height - 1, width - 12, 1);
}

void Sake::Application::LookAndFeel::drawPropertyComponentLabel(juce::Graphics& g, [[maybe_unused]] int width, int height, juce::PropertyComponent& component)
{
    auto const indent = 12;
    g.setColour(component.findColour(juce::PropertyComponent::labelTextColourId).withMultipliedAlpha(component.isEnabled() ? 1.0f : 0.6f));
    g.setFont(juce::FontOptions(14.0f));
    auto const textWidth = getPropertyComponentContentPosition(component).getX() - indent - 8;
    g.drawFittedText(component.getName(), indent, 0, textWidth, height, juce::Justification::centredLeft, 2, 1.0f);
}

juce::Rectangle<int> Sake::Application::LookAndFeel::getPropertyComponentContentPosition(juce::PropertyComponent& component)
{
    auto const textWidth = std::min(220, component.getWidth() * 2 / 5);
    return {textWidth, 4, component.getWidth() - textWidth - 8, component.getHeight() - 8};
}

juce::Rectangle<int> Sake::Application::LookAndFeel::getTooltipBounds(juce::String const& tipText, juce::Point<int> screenPos, juce::Rectangle<int> parentArea)
{
    juce::AttributedString text;
    text.append(tipText, juce::FontOptions(13.0f));
    juce::TextLayout layout;
    layout.createLayoutWithBalancedLineLengths(text, 360.0f);
    auto const width = static_cast<int>(layout.getWidth()) + 20;
    auto const height = static_cast<int>(layout.getHeight()) + 12;
    return juce::Rectangle<int>(screenPos.x > parentArea.getCentreX() ? screenPos.x - (width + 12) : screenPos.x + 24, screenPos.y > parentArea.getCentreY() ? screenPos.y - (height + 6) : screenPos.y + 6, width, height).constrainedWithin(parentArea);
}

void Sake::Application::LookAndFeel::drawTooltip(juce::Graphics& g, juce::String const& text, int width, int height)
{
    // The colours of the mode of the system, with a border
    auto const bounds = juce::Rectangle<int>(width, height).toFloat();
    g.setColour(findColour(juce::TooltipWindow::backgroundColourId));
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(findColour(borderColourId));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);
    juce::AttributedString attributed;
    attributed.setJustification(juce::Justification::centredLeft);
    attributed.append(text, juce::FontOptions(13.0f), findColour(juce::TooltipWindow::textColourId));
    juce::TextLayout layout;
    layout.createLayoutWithBalancedLineLengths(attributed, 360.0f);
    layout.draw(g, bounds.reduced(10.0f, 6.0f));
}

void Sake::Application::LookAndFeel::drawProgressBar(juce::Graphics& g, juce::ProgressBar& bar, int width, int height, double progress, juce::String const& textToShow)
{
    auto const bounds = juce::Rectangle<int>(width, height).toFloat();
    auto const track = bounds.withSizeKeepingCentre(bounds.getWidth(), std::min(6.0f, bounds.getHeight()));
    g.setColour(bar.findColour(juce::ProgressBar::backgroundColourId));
    g.fillRoundedRectangle(track, track.getHeight() / 2.0f);
    if(progress >= 0.0 && progress <= 1.0)
    {
        g.setColour(bar.findColour(juce::ProgressBar::foregroundColourId));
        g.fillRoundedRectangle(track.withWidth(track.getWidth() * static_cast<float>(progress)), track.getHeight() / 2.0f);
    }
    else
    {
        // An indeterminate progress: a segment that moves
        auto const position = static_cast<float>(juce::Time::getMillisecondCounter() % 1500u) / 1500.0f;
        auto const segment = track.getWidth() * 0.3f;
        g.setColour(bar.findColour(juce::ProgressBar::foregroundColourId));
        g.saveState();
        g.reduceClipRegion(track.toNearestInt());
        g.fillRoundedRectangle(track.withX(track.getX() - segment + (track.getWidth() + segment) * position).withWidth(segment), track.getHeight() / 2.0f);
        g.restoreState();
    }
    juce::ignoreUnused(textToShow);
}
