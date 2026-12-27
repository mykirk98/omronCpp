#include "InspectionLog.h"

#include <exception>
#include <string>
#include <utility>

#include "ILogger.h"
#include "LogEvent.h"
#include "Reference.h"
#include "Sensitivity.h"
#include "VerdictBasis.h"

CInspectionLog::CInspectionLog(ILogger& logger, std::string sName, const LogField& about, const VerdictBasis& basis)
    : m_logger{logger},
      m_sName{std::move(sName)}
{
    LogEvent(m_logger, LogLevel::Info, m_sName + "_started",
             {about,
              {.key = "sensitivity", .sValue = std::to_string(basis.sensitivity.GetLevel())},
              {.key = "reference", .sValue = basis.pReference ? basis.pReference->GetData().sName : std::string{}}});
}

CInspectionLog::~CInspectionLog()
{
    try
    {
        LogEvent(m_logger, LogLevel::Info, m_sName + "_finished", {{.key = "count", .sValue = std::to_string(m_inspectedCount)}});
    }
    catch (const std::exception&)
    {
        // Only a lack of memory gets here. The line is lost, because an exception that leaves a destructor ends the program.
    }
}

void CInspectionLog::CountImage() noexcept
{
    ++m_inspectedCount;
}
