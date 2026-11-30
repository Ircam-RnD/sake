#include "SakeEvaluator.h"

namespace
{
    // clang-format off
    enum ColumnId
    {
          result = 1
        , rank
        , maxRank
        , score
        , query
    };
    // clang-format on

    juce::String getResultText(Sake::Evaluation::QueryResult const& result)
    {
        if(!result.isValid())
        {
            return juce::translate("Invalid");
        }
        return result.isSuccess ? juce::translate("Success") : juce::translate("Failure");
    }

    juce::String getReferenceDescription(Sake::Evaluation::Reference const& reference)
    {
        juce::StringArray parts{reference.collection, reference.document, reference.section};
        parts.removeEmptyStrings();
        return parts.joinIntoString(" > ");
    }

    // The details of the result of a query: the expected sections, the errors, the best relevant chunk, and the chunks
    // returned by the search
    juce::String getDetails(Sake::Evaluation::QueryResult const& result)
    {
        juce::StringArray lines{result.query.query, ""};
        if(!result.errors.isEmpty())
        {
            lines.add(juce::translate("Errors:"));
            for(auto const& error : result.errors)
            {
                lines.add("- " + error);
            }
            lines.add("");
        }
        if(result.isNegative())
        {
            lines.add(juce::translate("Expected: no chunk (negative query)"));
        }
        else
        {
            lines.add(juce::translate("Expected before the rank RANK:").replace("RANK", juce::String(result.query.maxRank)));
            for(auto const& reference : result.query.relevant)
            {
                lines.add("- " + getReferenceDescription(reference));
            }
        }
        if(!result.query.notRelevant.empty())
        {
            lines.add(juce::translate("Not relevant:"));
            for(auto const& reference : result.query.notRelevant)
            {
                lines.add("- " + getReferenceDescription(reference));
            }
        }
        lines.add("");
        if(result.relevant.has_value())
        {
            auto const& diagnostic = *result.relevant;
            auto const rank = diagnostic.stage == Sake::Rag::Stage::accepted ? juce::translate("rank RANK").replace("RANK", juce::String(diagnostic.rank)) : Sake::Application::getStageText(diagnostic.stage);
            lines.add(juce::translate("Best relevant chunk: CHUNK").replace("CHUNK", diagnostic.chunk.id));
            lines.add("  " + juce::translate("RANK, score SCORE, distance DISTANCE").replace("RANK", rank).replace("SCORE", juce::String(diagnostic.score, 3)).replace("DISTANCE", juce::String(diagnostic.distance, 3)));
        }
        if(result.notRelevant.has_value())
        {
            auto const& diagnostic = *result.notRelevant;
            lines.add(juce::translate("Best non-relevant chunk: CHUNK (rank RANK, score SCORE)").replace("CHUNK", diagnostic.chunk.id).replace("RANK", juce::String(diagnostic.rank)).replace("SCORE", juce::String(diagnostic.score, 3)));
        }
        if(result.chunks.empty())
        {
            lines.add(juce::translate("No chunk is returned."));
        }
        else
        {
            lines.add(juce::translate("Returned chunks:"));
            for(auto i = 0_z; i < result.chunks.size(); ++i)
            {
                auto const& chunk = result.chunks.at(i);
                lines.add(juce::String(i + 1_z) + ". " + chunk.chunk.id + " (" + juce::String(chunk.score, 3) + ")");
            }
        }
        return lines.joinIntoString("\n");
    }

    juce::String formatPercent(float value)
    {
        return juce::String(juce::roundToInt(value * 100.0f)) + "%";
    }
} // namespace

Sake::Application::Evaluator::Evaluator(Service& service)
: mService(service)
{
    mCollectionLabel.setText(juce::translate("Collection"), juce::dontSendNotification);
    addAndMakeVisible(mCollectionLabel);

    mCollections.setTextWhenNoChoicesAvailable(juce::translate("No collection available"));
    mCollections.onChange = [this]()
    {
        update();
    };
    addAndMakeVisible(mCollections);

    mEvaluateButton.setButtonText(juce::translate("Evaluate"));
    mEvaluateButton.setTooltip(juce::translate("Evaluates the judged queries of the collection (queries.json) with the models and the options of the settings"));
    mEvaluateButton.onClick = [this]()
    {
        evaluate();
    };
    addAndMakeVisible(mEvaluateButton);

    mCopyButton.setButtonText(juce::translate("Copy the Report"));
    mCopyButton.setTooltip(juce::translate("Copies the report of the evaluation in Markdown, like sake-cli eval"));
    mCopyButton.onClick = [this]()
    {
        if(mReport.has_value())
        {
            juce::SystemClipboard::copyTextToClipboard(Evaluation::toMarkdown(*mReport));
        }
    };
    addAndMakeVisible(mCopyButton);

    addAndMakeVisible(mStatus);

    auto& header = mTable.getHeader();
    auto const columnFlags = juce::TableHeaderComponent::visible | juce::TableHeaderComponent::resizable;
    header.addColumn(juce::translate("Result"), ColumnId::result, 72, 48, 120, columnFlags);
    header.addColumn(juce::translate("Rank"), ColumnId::rank, 48, 40, 80, columnFlags);
    header.addColumn(juce::translate("Max. Rank"), ColumnId::maxRank, 72, 40, 100, columnFlags);
    header.addColumn(juce::translate("Score"), ColumnId::score, 64, 48, 100, columnFlags);
    header.addColumn(juce::translate("Query"), ColumnId::query, 400, 100, 2000, columnFlags);
    mTable.setModel(this);
    addAndMakeVisible(mTable);

    mDetails.setMultiLine(true, true);
    mDetails.setReadOnly(true);
    mDetails.setScrollbarsShown(true);
    mDetails.setCaretVisible(false);
    addAndMakeVisible(mDetails);

    update();
}

Sake::Application::Evaluator::~Evaluator()
{
    mShouldAbort.store(true);
    if(mThread.joinable())
    {
        mThread.join();
    }
}

void Sake::Application::Evaluator::resized()
{
    static auto constexpr spacing = 6;
    auto bounds = getLocalBounds().reduced(8);

    auto row = bounds.removeFromTop(26);
    mCopyButton.setBounds(row.removeFromRight(130));
    row.removeFromRight(spacing);
    mEvaluateButton.setBounds(row.removeFromRight(90));
    row.removeFromRight(spacing);
    mCollectionLabel.setBounds(row.removeFromLeft(juce::GlyphArrangement::getStringWidthInt(mCollectionLabel.getFont(), mCollectionLabel.getText()) + 12));
    mCollections.setBounds(row);
    bounds.removeFromTop(spacing);

    mStatus.setBounds(bounds.removeFromTop(22));
    bounds.removeFromTop(spacing);

    mDetails.setBounds(bounds.removeFromBottom(bounds.getHeight() * 2 / 5));
    bounds.removeFromBottom(spacing);
    mTable.setBounds(bounds);
}

void Sake::Application::Evaluator::update()
{
    // The collections of the directories, enabled or not: those without judged queries cannot be evaluated
    auto const collections = mService.getCollections();
    auto const hasEvaluableCollection = std::any_of(collections.cbegin(), collections.cend(), [](auto const& collection)
                                                    {
                                                        return collection.getQueriesFile().existsAsFile();
                                                    });
    juce::StringArray ids;
    for(auto const& collection : collections)
    {
        ids.add(collection.getId());
    }
    if(ids != mCollectionIds)
    {
        auto const selectedId = mCollectionIds[mCollections.getSelectedItemIndex()];
        mCollectionIds = ids;
        mCollections.clear(juce::dontSendNotification);
        for(auto i = 0_z; i < collections.size(); ++i)
        {
            auto const& collection = collections.at(i);
            auto const hasQueries = collection.getQueriesFile().existsAsFile();
            auto const itemId = static_cast<int>(i) + 1;
            mCollections.addItem(hasQueries ? collection.getTitle() : juce::translate("TITLE (no judged query)").replace("TITLE", collection.getTitle()), itemId);
            mCollections.setItemEnabled(itemId, hasQueries);
        }
        auto const index = mCollectionIds.indexOf(selectedId);
        if(index >= 0)
        {
            mCollections.setSelectedItemIndex(index, juce::dontSendNotification);
        }
        else
        {
            // The first collection that can be evaluated
            for(auto i = 0_z; i < collections.size(); ++i)
            {
                if(collections.at(i).getQueriesFile().existsAsFile())
                {
                    mCollections.setSelectedItemIndex(static_cast<int>(i), juce::dontSendNotification);
                    break;
                }
            }
        }
        // The box tells when no collection can be evaluated (the collections without judged queries are disabled),
        // and a single collection cannot be chosen
        mCollections.setTextWhenNothingSelected(hasEvaluableCollection ? juce::translate("Select a collection") : juce::translate("No collection available"));
        mCollections.setEnabled(mCollections.getNumItems() > 1);
    }

    auto const status = mService.getStatus();
    auto const hasModels = mService.getEngine() != nullptr;
    if(mIsEvaluating)
    {
        mStatus.setText(juce::translate("Evaluating..."), juce::dontSendNotification);
    }
    else if(mResultText.isNotEmpty())
    {
        mStatus.setText(mResultText, juce::dontSendNotification);
    }
    else if(!hasModels)
    {
        mStatus.setText(status.getDescription(), juce::dontSendNotification);
    }
    else if(!hasEvaluableCollection)
    {
        mStatus.setText(juce::translate("No collection has judged queries (queries.json): the collections of the repository and of the local directories can have them, the MCP sources cannot."), juce::dontSendNotification);
    }
    else
    {
        mStatus.setText(juce::translate("Select a collection with judged queries (queries.json) and evaluate it."), juce::dontSendNotification);
    }
    auto const selectedIndex = mCollections.getSelectedItemIndex();
    auto const canEvaluate = selectedIndex >= 0 && mCollections.isItemEnabled(mCollections.getItemId(selectedIndex));
    mEvaluateButton.setEnabled(!mIsEvaluating && hasModels && canEvaluate);
    mCopyButton.setEnabled(!mIsEvaluating && mReport.has_value());
}

void Sake::Application::Evaluator::evaluate()
{
    auto const collectionId = mCollectionIds[mCollections.getSelectedItemIndex()];
    if(mIsEvaluating || collectionId.isEmpty())
    {
        return;
    }
    if(mThread.joinable())
    {
        mThread.join();
    }
    mIsEvaluating = true;
    mResultText.clear();
    update();
    mShouldAbort.store(false);
    // The evaluator aborts and waits for the thread before it is deleted, but the call can happen after
    mThread = std::thread([safeThis = juce::Component::SafePointer<Evaluator>(this), &service = mService, &shouldAbort = mShouldAbort, collectionId]()
                          {
                              std::optional<Evaluation::Report> report;
                              juce::String error;
                              auto const start = juce::Time::getMillisecondCounterHiRes();
                              try
                              {
                                  report = service.evaluate(collectionId, [&]()
                                                            {
                                                                return shouldAbort.load();
                                                            });
                              }
                              catch(std::exception const& exception)
                              {
                                  error = juce::String::fromUTF8(exception.what());
                              }
                              auto const durationMs = juce::Time::getMillisecondCounterHiRes() - start;
                              juce::MessageManager::callAsync([safeThis, result = std::move(report), error, durationMs]() mutable
                                                              {
                                                                  if(safeThis != nullptr)
                                                                  {
                                                                      safeThis->showReport(std::move(result), error, durationMs);
                                                                  }
                                                              });
                          });
}

void Sake::Application::Evaluator::showReport(std::optional<Evaluation::Report> report, juce::String const& error, double durationMs)
{
    mIsEvaluating = false;
    mReport = std::move(report);
    if(error.isNotEmpty() || !mReport.has_value())
    {
        mResultText = juce::translate("The evaluation failed: MESSAGE").replace("MESSAGE", error);
    }
    else
    {
        auto const& result = *mReport;
        juce::StringArray parts;
        parts.add(juce::translate("NUMSUCCESS / NUMQUERIES queries succeed").replace("NUMSUCCESS", juce::String(result.numSuccess)).replace("NUMQUERIES", juce::String(result.results.size())));
        if(result.numInvalid > 0_z)
        {
            parts.add(juce::translate("NUM invalid").replace("NUM", juce::String(result.numInvalid)));
        }
        if(result.numPositive > 0_z)
        {
            parts.add("Hit@1 " + formatPercent(result.hitAt1));
            parts.add("MRR " + juce::String(result.meanReciprocalRank, 2));
        }
        if(result.numNegative > 0_z)
        {
            parts.add(juce::translate("false positives PERCENT").replace("PERCENT", formatPercent(result.falsePositiveRate)));
        }
        mResultText = parts.joinIntoString(", ") + " (" + juce::translate("DURATION s").replace("DURATION", juce::String(durationMs / 1000.0, 1)) + ")";
    }
    mTable.deselectAllRows();
    mTable.updateContent();
    mTable.repaint();
    mDetails.clear();
    if(getNumRows() > 0)
    {
        mTable.selectRow(0);
    }
    update();
}

int Sake::Application::Evaluator::getNumRows()
{
    return mReport.has_value() ? static_cast<int>(mReport->results.size()) : 0;
}

void Sake::Application::Evaluator::paintRowBackground(juce::Graphics& g, int rowNumber, int width, int height, bool rowIsSelected)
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

void Sake::Application::Evaluator::paintCell(juce::Graphics& g, int rowNumber, int columnId, int width, int height, bool rowIsSelected)
{
    if(rowNumber < 0 || rowNumber >= getNumRows())
    {
        return;
    }
    auto const& result = mReport->results.at(static_cast<size_t>(rowNumber));
    auto const colour = rowIsSelected ? findColour(juce::TextEditor::highlightedTextColourId) : findColour(juce::ListBox::textColourId);
    g.setColour(colour);

    juce::String text;
    auto justification = juce::Justification::centredRight;
    auto const isReturned = result.relevant.has_value() && result.relevant->stage == Rag::Stage::accepted;
    switch(static_cast<ColumnId>(columnId))
    {
        case ColumnId::result:
        {
            text = getResultText(result);
            justification = juce::Justification::centredLeft;
            if(!rowIsSelected && !result.isSuccess)
            {
                g.setColour(result.isValid() ? juce::Colours::orangered : colour.withMultipliedAlpha(0.6f));
            }
            break;
        }
        case ColumnId::rank:
        {
            text = isReturned ? juce::String(result.relevant->rank) : "-";
            break;
        }
        case ColumnId::maxRank:
        {
            text = result.isNegative() ? "-" : juce::String(result.query.maxRank);
            break;
        }
        case ColumnId::score:
        {
            // The score of the best relevant chunk, or of the first chunk returned for a negative query
            if(result.relevant.has_value())
            {
                text = juce::String(result.relevant->score, 3);
            }
            else if(result.isNegative() && !result.chunks.empty())
            {
                text = juce::String(result.chunks.front().score, 3);
            }
            else
            {
                text = "-";
            }
            break;
        }
        case ColumnId::query:
        {
            text = result.query.query;
            justification = juce::Justification::centredLeft;
            break;
        }
    }
    g.drawText(text, 4, 0, width - 8, height, justification, true);
}

void Sake::Application::Evaluator::selectedRowsChanged(int lastRowSelected)
{
    if(lastRowSelected < 0 || lastRowSelected >= getNumRows())
    {
        mDetails.clear();
        return;
    }
    mDetails.setText(getDetails(mReport->results.at(static_cast<size_t>(lastRowSelected))), juce::dontSendNotification);
    mDetails.moveCaretToTop(false);
}

juce::String Sake::Application::Evaluator::getCellTooltip(int rowNumber, int columnId)
{
    if(rowNumber < 0 || rowNumber >= getNumRows())
    {
        return {};
    }
    auto const& result = mReport->results.at(static_cast<size_t>(rowNumber));
    if(columnId == ColumnId::result && !result.errors.isEmpty())
    {
        return result.errors.joinIntoString("\n");
    }
    return result.query.query;
}
