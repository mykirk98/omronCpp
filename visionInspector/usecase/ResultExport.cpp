#include "ResultExport.h"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

#include "IClock.h"
#include "ILogger.h"
#include "IResultWriter.h"
#include "InspectionItem.h"
#include "InspectionResult.h"
#include "InspectionSession.h"
#include "LogEvent.h"
#include "Notice.h"
#include "Reference.h"
#include "Sensitivity.h"
#include "StorageFailure.h"
#include "VerdictBasis.h"

/** @brief Make the line of an inspected image, whose number is its position in the list plus 1. */
static ResultRow MakeRow(size_t index, const InspectionItem& item, const CInspectionResult& result, const VerdictBasis& basis)
{
    return ResultRow{.number = index + 1,
                     .image = item.file,
                     .verdict = result.GetVerdict(),
                     .reason = result.GetReason(),
                     .defectCount = result.GetRegions().size(),
                     .truth = item.truth,
                     .iSensitivity = basis.sensitivity.GetLevel(),
                     .sReferenceName = basis.pReference ? basis.pReference->GetData().sName : std::string{}};
}

/** @brief Make a line for every inspected image, in the order of the list. */
static std::vector<ResultRow> MakeRows(const CInspectionSession& session)
{
    const std::vector<InspectionItem>& items = session.GetItems();
    std::vector<ResultRow> rows;
    for (size_t index = 0; index < items.size(); ++index)
    {
        const InspectionItem& item = items[index];
        if (item.result)
        {
            rows.push_back(MakeRow(index, item, *item.result, session.GetBasis().value()));
        }
    }

    return rows;
}

CResultExport::CResultExport(const CInspectionSession& session, IResultWriter& writer, const IClock& clock, ILogger& logger)
    : m_session{session},
      m_writer{writer},
      m_clock{clock},
      m_logger{logger}
{
}

std::expected<std::filesystem::path, Notice> CResultExport::Run()
{
    const std::vector<ResultRow> rows = MakeRows(m_session);
    const std::expected<std::filesystem::path, StorageFailure> file = m_writer.Write(m_clock.Now(), rows);
    if (!file)
    {
        const ResultNotSaved notice{.folder = file.error().folder};
        LogNotice(m_logger, notice, file.error().sCause);
        return std::unexpected{notice};
    }

    LogEvent(m_logger, LogLevel::Info, "results_saved", {{.key = "file", .sValue = file->string()}, {.key = "count", .sValue = std::to_string(rows.size())}});
    return *file;
}
