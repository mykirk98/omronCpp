#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "ILogger.h"

/**
 * @brief A value of a log line with its name.
 */
struct LogField
{
    std::string_view key; ///< Name in lower case with underscores, such as `cause`
    std::string sValue;   ///< Value as it is, which `LogEvent` quotes when needed
};

/**
 * @brief Log an event as one line in the form `event key=value key=value`, whatever the values hold.
 * @param logger Logger that gets the line.
 * @param level How much attention the event needs.
 * @param event Name in lower case with underscores, such as `results_saved`.
 * @param fields Values of the event, in the order of the line.
 */
void LogEvent(ILogger& logger, LogLevel level, std::string_view event, const std::vector<LogField>& fields = {});
