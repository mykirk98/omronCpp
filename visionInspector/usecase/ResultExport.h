#pragma once

#include <expected>
#include <filesystem>

#include "Notice.h"

class CInspectionSession;
class IClock;
class ILogger;
class IResultWriter;

/**
 * @brief The export of the results of one list of images to a file. The list stays as it is.
 */
class CResultExport final
{
public:
    /**
     * @param session List whose results are saved.
     * @param writer Writes the file.
     * @param clock Tells when the results are saved.
     * @param logger Gets one line for each time that `Run` saved or failed.
     */
    CResultExport(const CInspectionSession& session, IResultWriter& writer, const IClock& clock, ILogger& logger);

    /**
     * @brief Save the inspected images of the list, each with its number there and with what it was judged by.
     * @return Full path of the new file, or `ResultNotSaved` when it could not be written.
     * @throws std::bad_optional_access When an image has a result although the list has no basis.
     */
    [[nodiscard]] std::expected<std::filesystem::path, Notice> Run();

private:
    const CInspectionSession& m_session;
    IResultWriter& m_writer;
    const IClock& m_clock;
    ILogger& m_logger;
};
