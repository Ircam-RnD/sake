#include "SakeSearchTester.h"
#include <numeric>

namespace
{
    // clang-format off
    enum ColumnId
    {
          rank = 1
        , score
        , distance
        , stage
        , chunk
    };
    // clang-format on
} // namespace

Sake::Application::SearchTester::SearchTester(Service& service)
: mService(service)
{
    mQuery.setTextToShowWhenEmpty(juce::translate("Type a query, for instance: How do I export the results?"), juce::Colours::grey);
    mQuery.onReturnKey = [this]()
    {
        search();
    };
    addAndMakeVisible(mQuery);

    mSearchButton.setButtonText(juce::translate("Search"));
    mSearchButton.onClick = [this]()
    {
        search();
    };
    addAndMakeVisible(mSearchButton);

    addAndMakeVisible(mStatus);

    // The rows can be sorted by rank (the order of the search), score, distance, or stage
    auto& header = mTable.getHeader();
    auto const columnFlags = juce::TableHeaderComponent::visible | juce::TableHeaderComponent::resizable;
    auto const sortableFlags = columnFlags | juce::TableHeaderComponent::sortable;
    header.addColumn(juce::translate("Rank"), ColumnId::rank, 56, 48, 80, sortableFlags);
    header.addColumn(juce::translate("Score"), ColumnId::score, 64, 48, 100, sortableFlags);
    header.addColumn(juce::translate("Distance"), ColumnId::distance, 76, 48, 100, sortableFlags);
    header.addColumn(juce::translate("Stage"), ColumnId::stage, 180, 80, 300, sortableFlags);
    header.addColumn(juce::translate("Chunk"), ColumnId::chunk, 400, 100, 2000, columnFlags);
    header.setSortColumnId(ColumnId::rank, true);
    mTable.setModel(this);
    addAndMakeVisible(mTable);

    // The URI of the selected chunk and its content rendered as Markdown
    mUri.setReadOnly(true);
    mUri.setCaretVisible(false);
    addAndMakeVisible(mUri);
    addAndMakeVisible(mContent);

    update();
}

Sake::Application::SearchTester::~SearchTester()
{
    if(mThread.joinable())
    {
        mThread.join();
    }
}

void Sake::Application::SearchTester::resized()
{
    static auto constexpr spacing = 6;
    auto bounds = getLocalBounds().reduced(8);

    auto row = bounds.removeFromTop(26);
    mSearchButton.setBounds(row.removeFromRight(90));
    row.removeFromRight(spacing);
    mQuery.setBounds(row);
    bounds.removeFromTop(spacing);

    mStatus.setBounds(bounds.removeFromTop(22));
    bounds.removeFromTop(spacing);

    auto content = bounds.removeFromBottom(bounds.getHeight() * 2 / 5);
    mUri.setBounds(content.removeFromTop(24));
    content.removeFromTop(spacing);
    mContent.setBounds(content);
    bounds.removeFromBottom(spacing);
    mTable.setBounds(bounds);
}

void Sake::Application::SearchTester::update()
{
    auto const status = mService.getStatus();
    if(mIsSearching)
    {
        mStatus.setText(juce::translate("Searching..."), juce::dontSendNotification);
    }
    else if(status.state != Service::State::ready)
    {
        mStatus.setText(status.getDescription(), juce::dontSendNotification);
    }
    else if(mResultText.isNotEmpty())
    {
        mStatus.setText(mResultText, juce::dontSendNotification);
    }
    else
    {
        mStatus.setText(status.getDescription(), juce::dontSendNotification);
    }
    mSearchButton.setEnabled(!mIsSearching);
}

void Sake::Application::SearchTester::search()
{
    // A search requested during a search starts once the search ends, so that the results always match the query
    if(mIsSearching)
    {
        mHasPendingSearch = true;
        return;
    }
    auto const query = mQuery.getText().trim();
    if(query.isEmpty())
    {
        return;
    }
    // The options of the searches of the service (the default parameters of the retrieval)
    auto const options = mService.getSearchOptions();
    auto const engine = mService.getEngine();
    if(engine == nullptr || mService.getStatus().state != Service::State::ready)
    {
        mResultText.clear();
        update();
        return;
    }

    if(mThread.joinable())
    {
        mThread.join();
    }
    mIsSearching = true;
    update();
    // The engine is shared, so that it remains valid if the settings change during the search
    mThread = std::thread([safeThis = juce::Component::SafePointer<SearchTester>(this), engine, query, options]()
                          {
                              std::vector<Rag::Diagnostic> diagnostics;
                              juce::String error;
                              auto const start = juce::Time::getMillisecondCounterHiRes();
                              try
                              {
                                  diagnostics = engine->searchWithDiagnostics(query, options, nullptr);
                              }
                              catch(std::exception const& exception)
                              {
                                  error = juce::String::fromUTF8(exception.what());
                              }
                              auto const durationMs = juce::Time::getMillisecondCounterHiRes() - start;
                              // The tester waits for the thread before it is deleted, but the call can happen after
                              juce::MessageManager::callAsync([safeThis, results = std::move(diagnostics), error, durationMs]() mutable
                                                              {
                                                                  if(safeThis != nullptr)
                                                                  {
                                                                      safeThis->showResults(std::move(results), error, durationMs);
                                                                  }
                                                              });
                          });
}

void Sake::Application::SearchTester::showResults(std::vector<Rag::Diagnostic> diagnostics, juce::String const& error, double durationMs)
{
    mIsSearching = false;
    mDiagnostics.clear();
    mOrder.clear();
    auto numResults = 0_z;
    for(auto& diagnostic : Rag::sortDiagnostics(std::move(diagnostics)))
    {
        // The chunks that are not candidates are only diagnosed when they are selected
        if(diagnostic.stage != Rag::Stage::rejectedByNumCandidates)
        {
            numResults += diagnostic.stage == Rag::Stage::accepted ? 1_z : 0_z;
            mDiagnostics.push_back(std::move(diagnostic));
        }
    }
    if(error.isNotEmpty())
    {
        mResultText = juce::translate("The search failed: MESSAGE").replace("MESSAGE", error);
    }
    else
    {
        mResultText = juce::translate("NUM returned chunks and NUMDISCARDED discarded candidates (DURATION ms)").replace("NUMDISCARDED", juce::String(mDiagnostics.size() - numResults)).replace("NUM", juce::String(numResults)).replace("DURATION", juce::String(juce::roundToInt(durationMs)));
    }
    mTable.deselectAllRows();
    mUri.clear();
    mUri.setTooltip({});
    mContent.setMarkdown({});
    sortRows();
    if(!mDiagnostics.empty())
    {
        mTable.selectRow(0);
    }
    update();
    if(std::exchange(mHasPendingSearch, false))
    {
        search();
    }
}

void Sake::Application::SearchTester::sortRows()
{
    auto const* selected = getDiagnostic(mTable.getSelectedRow());
    auto const selectedId = selected != nullptr ? selected->chunk.id : juce::String();

    // The order of the search (by rank, then the discarded candidates) is the order of the diagnostics, and the other
    // columns are sorted from the most relevant value (the highest score, the shortest distance, the first stage) when
    // the order is forwards
    auto const& header = mTable.getHeader();
    auto const columnId = header.getSortColumnId();
    auto const isForwards = header.isSortedForwards();
    mOrder.resize(mDiagnostics.size());
    std::iota(mOrder.begin(), mOrder.end(), 0_z);
    std::stable_sort(mOrder.begin(), mOrder.end(), [&](size_t lhs, size_t rhs)
                     {
                         auto const& first = mDiagnostics.at(lhs);
                         auto const& second = mDiagnostics.at(rhs);
                         switch(static_cast<ColumnId>(columnId))
                         {
                             case ColumnId::score:
                             {
                                 return first.score > second.score;
                             }
                             case ColumnId::distance:
                             {
                                 return first.distance < second.distance;
                             }
                             case ColumnId::stage:
                             {
                                 return static_cast<int>(first.stage) < static_cast<int>(second.stage);
                             }
                             case ColumnId::rank:
                             case ColumnId::chunk:
                                 break;
                         }
                         return lhs < rhs;
                     });
    if(!isForwards)
    {
        std::reverse(mOrder.begin(), mOrder.end());
    }

    mTable.updateContent();
    mTable.repaint();
    for(auto row = 0_z; row < mOrder.size(); ++row)
    {
        if(selectedId.isNotEmpty() && mDiagnostics.at(mOrder.at(row)).chunk.id == selectedId)
        {
            mTable.selectRow(static_cast<int>(row));
            break;
        }
    }
}

Sake::Rag::Diagnostic const* Sake::Application::SearchTester::getDiagnostic(int rowNumber) const
{
    if(rowNumber < 0 || static_cast<size_t>(rowNumber) >= mOrder.size())
    {
        return nullptr;
    }
    return &mDiagnostics.at(mOrder.at(static_cast<size_t>(rowNumber)));
}

void Sake::Application::SearchTester::sortOrderChanged([[maybe_unused]] int newSortColumnId, [[maybe_unused]] bool isForwards)
{
    sortRows();
}

int Sake::Application::SearchTester::getNumRows()
{
    return static_cast<int>(mOrder.size());
}

void Sake::Application::SearchTester::paintRowBackground(juce::Graphics& g, int rowNumber, int width, int height, bool rowIsSelected)
{
    if(rowIsSelected)
    {
        g.fillAll(findColour(juce::TextEditor::highlightColourId));
    }
    else if(rowNumber % 2 == 1)
    {
        g.setColour(findColour(juce::ListBox::textColourId).withAlpha(0.04f));
        g.fillRect(0, 0, width, height);
    }
}

void Sake::Application::SearchTester::paintCell(juce::Graphics& g, int rowNumber, int columnId, int width, int height, bool rowIsSelected)
{
    auto const* row = getDiagnostic(rowNumber);
    if(row == nullptr)
    {
        return;
    }
    auto const& diagnostic = *row;
    auto const isAccepted = diagnostic.stage == Rag::Stage::accepted;
    auto const colour = rowIsSelected ? findColour(juce::TextEditor::highlightedTextColourId) : findColour(juce::ListBox::textColourId);
    g.setColour(isAccepted || rowIsSelected ? colour : colour.withMultipliedAlpha(0.6f));

    juce::String text;
    auto justification = juce::Justification::centredRight;
    switch(static_cast<ColumnId>(columnId))
    {
        case ColumnId::rank:
        {
            text = isAccepted ? juce::String(diagnostic.rank) : "-";
            break;
        }
        case ColumnId::score:
        {
            text = juce::String(diagnostic.score, 3);
            break;
        }
        case ColumnId::distance:
        {
            text = juce::String(diagnostic.distance, 3);
            break;
        }
        case ColumnId::stage:
        {
            text = getStageText(diagnostic.stage);
            justification = juce::Justification::centredLeft;
            break;
        }
        case ColumnId::chunk:
        {
            text = getChunkDescription(diagnostic.chunk);
            justification = juce::Justification::centredLeft;
            break;
        }
    }
    g.drawText(text, 4, 0, width - 8, height, justification, true);
}

void Sake::Application::SearchTester::selectedRowsChanged(int lastRowSelected)
{
    auto const* diagnostic = getDiagnostic(lastRowSelected);
    if(diagnostic == nullptr)
    {
        mUri.clear();
        mUri.setTooltip({});
        mContent.setMarkdown({});
        return;
    }
    // The URI is decoded to be readable (load_docs also accepts it), its identifier is in the tooltip
    mUri.setText(juce::URL::removeEscapeChars(diagnostic->chunk.id), juce::dontSendNotification);
    mUri.setTooltip(juce::translate("The URI of the chunk (its identifier is CHKID)").replace("CHKID", diagnostic->chunk.id));
    mContent.setMarkdown(diagnostic->chunk.content);
}

juce::String Sake::Application::SearchTester::getCellTooltip(int rowNumber, int columnId)
{
    auto const* row = getDiagnostic(rowNumber);
    if(row == nullptr)
    {
        return {};
    }
    auto const& diagnostic = *row;
    if(columnId == ColumnId::stage)
    {
        return getStageText(diagnostic.stage);
    }
    return diagnostic.chunk.id;
}
