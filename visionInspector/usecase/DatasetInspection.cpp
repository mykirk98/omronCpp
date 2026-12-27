#include "DatasetInspection.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

#include "CurrentBasis.h"
#include "IImageReader.h"
#include "InspectionItem.h"
#include "InspectionLog.h"
#include "InspectionResult.h"
#include "InspectionSession.h"
#include "Judge.h"
#include "LogEvent.h"
#include "Notice.h"
#include "Summary.h"
#include "VerdictBasis.h"

/** @brief Make and log the notice about the unreadable images of a list in which every image has a verdict, if there are any. */
static std::optional<Notice> ReportUnreadableImages(const CInspectionSession& session, ILogger& logger)
{
    const std::vector<InspectionItem>& items = session.GetItems();
    const auto firstUnreadable = std::ranges::find_if(items, [](const InspectionItem& item) { return item.result && item.result->GetVerdict() == Verdict::Unreadable; });
    if (firstUnreadable == items.end())
    {
        return std::nullopt;
    }

    const Summary summary = session.GetSummary();
    const ImagesUnreadable notice{.unreadableCount = summary.unreadableCount, .inspectedCount = summary.inspectedCount - summary.unreadableCount};
    LogNotice(logger, notice, "missing or broken files, the first is " + firstUnreadable->file.string());
    return notice;
}

CDatasetInspection::CDatasetInspection(CInspectionSession& session, const CCurrentBasis& basis, const IImageReader& reader, ILogger& logger)
    : m_session{session},
      m_basis{basis},
      m_reader{reader},
      m_logger{logger}
{
}

InspectionOutcome CDatasetInspection::Run(std::stop_token stopToken)
{
    const VerdictBasis basis = m_basis.Get();
    const std::vector<InspectionItem>& items = m_session.GetItems();
    CInspectionLog log{m_logger, "inspection", {.key = "image_count", .sValue = std::to_string(items.size())}, basis};
    // Asked before `BeginRun`, which may remove the verdicts.
    if (stopToken.stop_requested())
    {
        return {};
    }

    for (size_t index = m_session.BeginRun(basis); index < items.size(); ++index)
    {
        if (stopToken.stop_requested())
        {
            return {};
        }

        m_session.SetResult(index, inspection::Judge(m_reader.Read(items[index].file), basis.pReference.get(), basis.sensitivity));
        log.CountImage();
    }

    return {.bCompleted = true, .notice = ReportUnreadableImages(m_session, m_logger)};
}
