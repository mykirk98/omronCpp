#include "HomePath.h"

#include <string>
#include <string_view>

std::string path::ExpandHome(std::string_view rawPath, std::string_view homeDirectory)
{
    const bool bLeadingTilde = rawPath == "~" || rawPath.starts_with("~/");
    if (!bLeadingTilde)
    {
        return std::string{rawPath};
    }
    std::string sExpanded{homeDirectory};
    sExpanded.append(rawPath.substr(1));
    return sExpanded;
}
