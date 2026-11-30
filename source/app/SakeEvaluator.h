#pragma once

#include "SakeTable.h"
#include "SakeTooltipWindow.h"
#include "SakeWindow.h"
#include <SakeService.h>

namespace Sake
{
    namespace Application
    {
        //! @brief The evaluator: evaluates the judged queries (queries.json) of a collection, like sake-cli eval
        //! @details The collection is chosen among the collections of the directories of the settings, enabled or not,
        //! and is evaluated by the service with the models of the documentation and the options of the settings (see
        //! Service::evaluate). The table lists the queries with their results, the selected query shows the details of
        //! its result, and the report can be copied in Markdown. The evaluation runs on a background thread.
        class Evaluator final
        : public juce::Component
        , private juce::TableListBoxModel
        {
        public:
            //! @brief Creates the evaluator
            //! @param service The service (it must outlive the evaluator)
            explicit Evaluator(Service& service);
            //! @brief Aborts and waits for the evaluation in progress
            ~Evaluator() override;

            //! @brief Updates the collections and the state of the documentation shown (from the message thread)
            void update();

            // juce::Component
            void resized() override;

        private:
            // juce::TableListBoxModel
            int getNumRows() override;
            void paintRowBackground(juce::Graphics& g, int rowNumber, int width, int height, bool rowIsSelected) override;
            void paintCell(juce::Graphics& g, int rowNumber, int columnId, int width, int height, bool rowIsSelected) override;
            void selectedRowsChanged(int lastRowSelected) override;
            juce::String getCellTooltip(int rowNumber, int columnId) override;

            //! @brief Starts the evaluation of the selected collection
            void evaluate();
            //! @brief Shows the report of an evaluation (on the message thread)
            void showReport(std::optional<Evaluation::Report> report, juce::String const& error, double durationMs);

            Service& mService;
            TooltipWindow mTooltipWindow{*this};
            juce::Label mCollectionLabel;
            juce::ComboBox mCollections;
            juce::TextButton mEvaluateButton;
            juce::TextButton mCopyButton;
            juce::Label mStatus;
            Table mTable;
            juce::TextEditor mDetails;

            juce::StringArray mCollectionIds;
            std::optional<Evaluation::Report> mReport;
            juce::String mResultText;
            bool mIsEvaluating = false;
            std::atomic<bool> mShouldAbort{false};
            std::thread mThread;

            JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Evaluator)
        };
    } // namespace Application
} // namespace Sake
