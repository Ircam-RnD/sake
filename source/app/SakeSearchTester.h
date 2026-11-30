#pragma once

#include "SakeMarkdownView.h"
#include "SakeTable.h"
#include "SakeTooltipWindow.h"
#include "SakeWindow.h"
#include <SakeService.h>

namespace Sake
{
    namespace Application
    {
        //! @brief The search tester: searches the enabled documentation like search_docs and explains the ranking
        //! @details The table lists the chunks returned by the search, sorted by rank, and the candidates discarded by
        //! the thresholds, with their reranker scores, their embedding distances, and the stage at which they are
        //! discarded. The selected chunk shows its URI and its content. The search uses the options of the service (the
        //! default parameters of the retrieval, see Rag) and runs on a background thread with the engine of the
        //! service.
        class SearchTester final
        : public juce::Component
        , private juce::TableListBoxModel
        {
        public:
            //! @brief Creates the tester
            //! @param service The service (it must outlive the tester)
            explicit SearchTester(Service& service);
            //! @brief Waits for the end of the search in progress
            ~SearchTester() override;

            //! @brief Updates the state of the documentation shown (from the message thread)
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
            void sortOrderChanged(int newSortColumnId, bool isForwards) override;

            //! @brief Starts the search of the query
            void search();
            //! @brief Shows the results of a search (on the message thread)
            void showResults(std::vector<Rag::Diagnostic> diagnostics, juce::String const& error, double durationMs);
            //! @brief Sorts the rows according to the sorted column of the table (and keeps the selected chunk)
            void sortRows();
            //! @brief Gets the diagnostic shown in a row (nullptr if the row does not exist)
            Rag::Diagnostic const* getDiagnostic(int rowNumber) const;

            Service& mService;
            TooltipWindow mTooltipWindow{*this};
            juce::TextEditor mQuery;
            juce::TextButton mSearchButton;
            juce::Label mStatus;
            Table mTable;
            juce::TextEditor mUri;
            MarkdownView mContent;

            std::vector<Rag::Diagnostic> mDiagnostics; //!< The diagnostics in the order of Rag::sortDiagnostics
            std::vector<size_t> mOrder;                //!< The indices of the diagnostics in the order of the rows
            juce::String mResultText;
            bool mIsSearching = false;
            bool mHasPendingSearch = false;
            std::thread mThread;

            JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SearchTester)
        };
    } // namespace Application
} // namespace Sake
