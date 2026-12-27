#include "AppFolders.h"

#include <cstdlib>
#include <filesystem>
#include <optional>

// The places are those of docs/inspection/data-model.md, section 1, and docs/inspection/spec.md, sections 5.4 and 7.
std::optional<AppFolders> ResolveAppFolders()
{
    const char* const pszHome = std::getenv("HOME");
    if (pszHome == nullptr)
    {
        return std::nullopt;
    }

    const std::filesystem::path home{pszHome};
    if (!home.is_absolute()) // An empty path is not absolute either.
    {
        return std::nullopt;
    }

    const std::filesystem::path program = home / "Documents" / "VisionInspector";
    return AppFolders{
        .program = program,
        .results = program / "results",
        .logs = program / "logs",
        .captures = home / "Pictures" / "SentechExperiments",
    };
}
