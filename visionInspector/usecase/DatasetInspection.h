#pragma once

#include <optional>
#include <stop_token>

#include "Notice.h"

class CCurrentBasis;
class CInspectionSession;
class IImageReader;
class ILogger;

/**
 * @brief What came of an inspection of the list.
 */
struct InspectionOutcome
{
    bool bCompleted = false;      ///< Every image of the list has a verdict; `false` when a stop left some without one
    std::optional<Notice> notice; ///< `ImagesUnreadable` when the list is completed and some of its images could not be read
};

/**
 * @brief The inspection of the images of the dataset mode, one after another. It goes on where it was stopped.
 */
class CDatasetInspection final
{
public:
    /**
     * @param session List of the dataset mode; must outlive this object.
     * @param basis What the images are judged with; must outlive this object.
     * @param reader Reads the images; must outlive this object.
     * @param logger Gets a line when `Run` begins and when it ends, however it ends, and one about unreadable images; must outlive this object.
     */
    CDatasetInspection(CInspectionSession& session, const CCurrentBasis& basis, const IImageReader& reader, ILogger& logger);

    /**
     * @brief Inspect the images that have no verdict yet, in the order of the list, or start over when all have one or when another basis made them.
     * @param stopToken Checked before every image; a stop requested before the call leaves the list as it is.
     * @return Whether the list is completed, and how many of its images could not be read.
     */
    [[nodiscard]] InspectionOutcome Run(std::stop_token stopToken);

private:
    CInspectionSession& m_session;
    const CCurrentBasis& m_basis;
    const IImageReader& m_reader;
    ILogger& m_logger;
};
