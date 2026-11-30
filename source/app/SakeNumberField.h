#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace Sake
{
    namespace Application
    {
        //! @brief A field that edits a number (like the NumberField of Partiels)
        //! @details The editor only accepts the characters of a number (the digits, the decimal separator if the
        //! interval is not an integer, and the minus sign if the range has negative values; a comma is replaced by a
        //! point). When the edition ends, the value is rounded to the interval and clipped to the range, and the text
        //! shows the value again (an empty or invalid text restores the previous value).
        class NumberField final
        : public juce::Label
        , private juce::TextEditor::InputFilter
        {
        public:
            //! @brief Creates the field (between the lowest and the highest double values, without interval)
            NumberField();
            ~NumberField() override = default;

            //! @brief Sets the range and the interval of the values
            //! @param range The range of the values
            //! @param interval The interval between two values (1 for integers, 0 for any value)
            void setRange(juce::Range<double> const& range, double interval);
            //! @brief Sets the value (rounded to the interval and clipped to the range)
            //! @param value The value
            //! @param notification Whether onValueChanged is called if the value changes
            void setValue(double value, juce::NotificationType notification);
            //! @brief Gets the value
            double getValue() const noexcept;

            //! @brief Called when the user changes the value
            std::function<void(double)> onValueChanged = nullptr;
            //! @brief Called when the return key ends the edition (after the value has been updated), but not when the
            //! edition ends because the field loses the focus
            std::function<void()> onReturnKey = nullptr;

            // juce::Label
            juce::TextEditor* createEditorComponent() override;
            void editorShown(juce::TextEditor* textEditor) override;
            void textWasEdited() override;
            void textEditorReturnKeyPressed(juce::TextEditor& textEditor) override;
            void lookAndFeelChanged() override;

        private:
            // juce::TextEditor::InputFilter
            juce::String filterNewText(juce::TextEditor& textEditor, juce::String const& newInput) override;

            //! @brief Gets the value rounded to the interval and clipped to the range
            double getCorrespondingValue(double value) const;
            //! @brief Gets the text of a value (without the trailing zeros of the decimals)
            juce::String getTextFromValue(double value) const;

            double mValue = 0.0;
            juce::Range<double> mRange{std::numeric_limits<double>::lowest(), std::numeric_limits<double>::max()};
            double mInterval = 0.0;
            int mNumDecimals = 8;

            //! @brief Records whether the last key pressed in the editor is the return key (the key listeners receive
            //! the keys before the editor, which handles the return key)
            class ReturnKeyListener final
            : public juce::KeyListener
            {
            public:
                // juce::KeyListener
                bool keyPressed(juce::KeyPress const& key, juce::Component* originatingComponent) override;

                bool isReturnKeyPressed = false;
            };

            ReturnKeyListener mReturnKeyListener;

            JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NumberField)
        };
    } // namespace Application
} // namespace Sake
