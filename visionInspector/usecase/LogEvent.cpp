#include "LogEvent.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

/** @brief Put a value in quotes, with every line break written as `\n`. */
static std::string Quote(std::string_view value)
{
    std::string sQuoted = "\"";
    for (size_t i = 0; i < value.size(); ++i)
    {
        const char c = value[i];
        if (c == '\\' || c == '"')
        {
            sQuoted.append({'\\', c});
        }
        else if (c == '\n' || c == '\r')
        {
            sQuoted += "\\n";
            // `\r\n` is one line break.
            if (value.substr(i).starts_with("\r\n"))
            {
                ++i;
            }
        }
        else
        {
            sQuoted += c;
        }
    }

    return sQuoted + '"';
}

/** @brief Write a value so that a reader finds its end and it stays on one line. */
static std::string FormatValue(const std::string& sValue)
{
    const bool bNeedsQuotes = sValue.empty() || sValue.find_first_of(" \t\r\n\"=") != std::string::npos;
    return bNeedsQuotes ? Quote(sValue) : sValue;
}

void LogEvent(ILogger& logger, LogLevel level, std::string_view event, const std::vector<LogField>& fields)
{
    std::string sMessage{event};
    for (const LogField& field : fields)
    {
        sMessage.append(" ").append(field.key).append("=").append(FormatValue(field.sValue));
    }

    logger.Log(level, sMessage);
}
