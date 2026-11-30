#include "SakeNumberField.h"
#include "SakeLookAndFeel.h"

Sake::Application::NumberField::NumberField()
{
    setEditable(true, false, false);
    setJustificationType(juce::Justification::centredLeft);
    setMinimumHorizontalScale(1.0f);
    setKeyboardType(juce::TextInputTarget::VirtualKeyboardType::decimalKeyboard);
    setValue(0.0, juce::dontSendNotification);
    lookAndFeelChanged();
}

void Sake::Application::NumberField::setRange(juce::Range<double> const& range, double interval)
{
    jassert(interval >= 0.0);
    mRange = range;
    mInterval = std::max(interval, 0.0);
    // The number of decimals of the interval (8 without interval, like Partiels)
    mNumDecimals = 8;
    if(mInterval > 0.0)
    {
        auto digits = std::llround(mInterval * std::pow(10.0, 8.0));
        while(mNumDecimals > 0 && digits % 10 == 0)
        {
            --mNumDecimals;
            digits /= 10;
        }
    }
    setValue(mValue, juce::dontSendNotification);
}

double Sake::Application::NumberField::getCorrespondingValue(double value) const
{
    if(!std::isfinite(value))
    {
        return mValue;
    }
    if(mInterval > 0.0)
    {
        value = std::round((value - mRange.getStart()) / mInterval) * mInterval + mRange.getStart();
    }
    return mRange.clipValue(value);
}

juce::String Sake::Application::NumberField::getTextFromValue(double value) const
{
    if(mNumDecimals == 0)
    {
        return juce::String(std::llround(value));
    }
    auto text = juce::String(value, mNumDecimals);
    if(text.containsChar('.'))
    {
        text = text.trimCharactersAtEnd("0").trimCharactersAtEnd(".");
    }
    return text == "-0" ? juce::String("0") : text;
}

void Sake::Application::NumberField::setValue(double value, juce::NotificationType notification)
{
    value = getCorrespondingValue(value);
    auto const hasChanged = std::abs(value - mValue) > std::numeric_limits<double>::epsilon();
    mValue = value;
    setText(getTextFromValue(value), juce::dontSendNotification);
    if(hasChanged && notification != juce::dontSendNotification && onValueChanged != nullptr)
    {
        onValueChanged(mValue);
    }
}

double Sake::Application::NumberField::getValue() const noexcept
{
    return mValue;
}

juce::TextEditor* Sake::Application::NumberField::createEditorComponent()
{
    auto* textEditor = juce::Label::createEditorComponent();
    if(textEditor != nullptr)
    {
        textEditor->setInputFilter(this, false);
        textEditor->setMultiLine(false);
        mReturnKeyListener.isReturnKeyPressed = false;
        textEditor->addKeyListener(&mReturnKeyListener);
        LookAndFeel::alignEditor(*this, *textEditor);
    }
    return textEditor;
}

void Sake::Application::NumberField::editorShown(juce::TextEditor* textEditor)
{
    juce::Label::editorShown(textEditor);
    if(textEditor != nullptr)
    {
        textEditor->selectAll();
    }
}

void Sake::Application::NumberField::textWasEdited()
{
    // An empty text (or a text that is not a number) restores the previous value
    auto const text = getText().trim();
    auto const isNumber = text.isNotEmpty() && text.containsAnyOf("0123456789");
    setValue(isNumber ? text.getDoubleValue() : mValue, juce::sendNotificationSync);
}

bool Sake::Application::NumberField::ReturnKeyListener::keyPressed(juce::KeyPress const& key, [[maybe_unused]] juce::Component* originatingComponent)
{
    isReturnKeyPressed = key == juce::KeyPress::returnKey;
    return false;
}

void Sake::Application::NumberField::textEditorReturnKeyPressed(juce::TextEditor& textEditor)
{
    // juce::Label also ends the edition with this method when the editor loses the focus, and when the user clicks
    // elsewhere while it edits (the label is modal, see juce::Label::inputAttemptWhenModal): only the return key calls
    // onReturnKey
    auto const isReturnKey = std::exchange(mReturnKeyListener.isReturnKeyPressed, false);
    juce::WeakReference<juce::Component> deletionChecker(this);
    juce::Label::textEditorReturnKeyPressed(textEditor);
    if(isReturnKey && deletionChecker != nullptr && onReturnKey != nullptr)
    {
        onReturnKey();
    }
}

void Sake::Application::NumberField::lookAndFeelChanged()
{
    // The field looks like a text editor
    auto& currentLookAndFeel = getLookAndFeel();
    setColour(juce::Label::backgroundColourId, currentLookAndFeel.findColour(juce::TextEditor::backgroundColourId));
    setColour(juce::Label::outlineColourId, currentLookAndFeel.findColour(juce::TextEditor::outlineColourId));
    setColour(juce::Label::textColourId, currentLookAndFeel.findColour(juce::TextEditor::textColourId));
    setColour(juce::Label::backgroundWhenEditingColourId, currentLookAndFeel.findColour(juce::TextEditor::backgroundColourId));
    setColour(juce::Label::outlineWhenEditingColourId, currentLookAndFeel.findColour(juce::TextEditor::focusedOutlineColourId));
    juce::Label::lookAndFeelChanged();
}

juce::String Sake::Application::NumberField::filterNewText([[maybe_unused]] juce::TextEditor& textEditor, juce::String const& newInput)
{
    juce::String allowed("0123456789");
    if(mNumDecimals > 0)
    {
        allowed << ".";
    }
    if(mRange.getStart() < 0.0)
    {
        allowed << "-";
    }
    // The comma is the decimal separator of many languages
    auto const input = mNumDecimals > 0 ? newInput.replaceCharacter(',', '.') : newInput;
    if(!input.containsOnly(allowed))
    {
        getLookAndFeel().playAlertSound();
    }
    return input.retainCharacters(allowed);
}
