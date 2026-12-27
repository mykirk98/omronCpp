#include "Reinspection.h"

#include <filesystem>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

#include "CurrentBasis.h"
#include "IImageReader.h"
#include "InspectionItem.h"
#include "InspectionLog.h"
#include "InspectionResult.h"
#include "InspectionSession.h"
#include "Judge.h"
#include "LogEvent.h"
#include "Progress.h"
#include "VerdictBasis.h"

/** @brief Find the images of a list that have a verdict, in the order of the list. */
static std::vector<std::filesystem::path> FindInspectedFiles(const std::vector<InspectionItem>& items)
{
    std::vector<std::filesystem::path> files;
    for (const InspectionItem& item : items)
    {
        if (item.result)
        {
            files.push_back(item.file);
        }
    }

    return files;
}

CReinspection::CReinspection(CInspectionSession& session, const CCurrentBasis& basis, const IImageReader& reader, ILogger& logger)
    : m_session{session},
      m_basis{basis},
      m_reader{reader},
      m_logger{logger}
{
}

bool CReinspection::Run(const ProgressCallback& onProgress, std::stop_token stopToken)
{
    const VerdictBasis basis = m_basis.Get();
    const std::vector<std::filesystem::path> files = FindInspectedFiles(m_session.GetItems());
    CInspectionLog log{m_logger, "reinspection", {.key = "image_count", .sValue = std::to_string(files.size())}, basis};
    if (stopToken.stop_requested())
    {
        return false;
    }

    if (files.empty())
    {
        return true;
    }

    onProgress(0, files.size());
    // Kept apart from the list, which must not change before the last image is judged.
    std::vector<CInspectionResult> results;
    results.reserve(files.size());
    for (const std::filesystem::path& file : files)
    {
        if (stopToken.stop_requested())
        {
            return false;
        }

        results.push_back(inspection::Judge(m_reader.Read(file), basis.pReference.get(), basis.sensitivity));
        log.CountImage();
        onProgress(results.size(), files.size());
    }

    // The stop may have come during the last image.
    if (stopToken.stop_requested())
    {
        return false;
    }

    m_session.ReplaceResults(std::move(results), basis);
    return true;
}
