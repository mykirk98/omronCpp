#include "SampleItems.h"

#include <utility>

InspectionItem MakeItem(const std::string& sName, std::optional<Truth> truth, std::optional<CInspectionResult> result)
{
    return InspectionItem{.file = "/images/" + sName, .sName = sName, .truth = truth, .capturedAt = std::nullopt, .result = std::move(result)};
}

InspectionItem MakeItemFor(const std::filesystem::path& file)
{
    return InspectionItem{.file = file, .sName = file.filename().string(), .truth = std::nullopt, .capturedAt = std::nullopt, .result = std::nullopt};
}

std::vector<std::optional<CInspectionResult>> GetResults(const std::vector<InspectionItem>& items)
{
    std::vector<std::optional<CInspectionResult>> results;
    for (const InspectionItem& item : items)
    {
        results.push_back(item.result);
    }

    return results;
}
