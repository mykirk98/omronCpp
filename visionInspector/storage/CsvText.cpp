#include "CsvText.h"

#include <string>
#include <string_view>

std::string csv::FormatCell(std::string_view value)
{
    if (value.find_first_of(",\"\r\n") == std::string_view::npos)
    {
        return std::string{value};
    }

    std::string sQuoted = "\"";
    for (const char c : value)
    {
        // Two quotes stand for one inside a value.
        sQuoted.append(c == '"' ? 2 : 1, c);
    }

    return sQuoted + '"';
}
