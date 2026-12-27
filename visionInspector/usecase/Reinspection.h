#pragma once

#include <stop_token>

#include "Progress.h"

class CCurrentBasis;
class CInspectionSession;
class IImageReader;
class ILogger;

/**
 * @brief The repeated judgement of the images of one mode that already have a verdict. The old verdicts stay until all new ones are made.
 */
class CReinspection final
{
public:
    /**
     * @param session List of the mode; must outlive this object.
     * @param basis What the images are judged with; must outlive this object.
     * @param reader Reads the images; must outlive this object.
     * @param logger Gets a line when `Run` begins and when it ends, however it ends; must outlive this object.
     */
    CReinspection(CInspectionSession& session, const CCurrentBasis& basis, const IImageReader& reader, ILogger& logger);

    /**
     * @brief Judge every inspected image again, then replace all their verdicts at once.
     * @param onProgress Gets 0 before the first image and one more after each, out of the number of inspected images; not called when there are none.
     * @param stopToken Checked before every image and before the verdicts are replaced; a stop leaves the list as it is.
     * @return `false` when a stop ended it and the old verdicts stayed.
     */
    [[nodiscard]] bool Run(const ProgressCallback& onProgress, std::stop_token stopToken);

private:
    CInspectionSession& m_session;
    const CCurrentBasis& m_basis;
    const IImageReader& m_reader;
    ILogger& m_logger;
};
