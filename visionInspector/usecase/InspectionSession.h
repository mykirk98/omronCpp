#pragma once

#include <cstddef>
#include <optional>
#include <vector>

#include "InspectionItem.h"
#include "InspectionResult.h"
#include "Summary.h"
#include "VerdictBasis.h"

class ISessionObserver;

/**
 * @brief The list of images of one mode with their verdicts. It tells its observer about every change, after the change is complete.
 */
class CInspectionSession final
{
public:
    /**
     * @param observer Receives the changes; must outlive this object.
     */
    explicit CInspectionSession(ISessionObserver& observer);

    /**
     * @brief Start over with another list, whose verdicts have no basis.
     * @param items Lines of the new list.
     */
    void Replace(std::vector<InspectionItem> items);

    /**
     * @brief Find where the inspection goes on, and first remove every verdict when all images have one or when another basis made them.
     * @param basis What the coming verdicts are made with.
     * @return Position of the first image without a verdict, or the number of images when the list is empty.
     */
    [[nodiscard]] size_t BeginRun(const VerdictBasis& basis);

    /**
     * @brief Set the result of one image.
     * @param index Position of the image in the list, from 0.
     * @param result Result made with the basis of the list.
     * @throws std::out_of_range When the list has no such position.
     */
    void SetResult(size_t index, CInspectionResult result);

    /**
     * @brief Add a line to the end of the list.
     * @param item New line, whose result, if any, was made with the basis of the list.
     */
    void Append(InspectionItem item);

    /**
     * @brief Replace the results of all inspected images at once.
     * @param results New results, one for each inspected image, in the order of the list.
     * @param basis What the new results were made with.
     * @throws std::invalid_argument When there are more or fewer results than inspected images; the list stays as it was.
     */
    void ReplaceResults(std::vector<CInspectionResult> results, const VerdictBasis& basis);

    /**
     * @brief Read the list.
     * @return Every line in its order.
     */
    [[nodiscard]] const std::vector<InspectionItem>& GetItems() const noexcept;

    /**
     * @brief Read what the verdicts were made with.
     * @return The one basis of all verdicts, or nothing when no inspection began since the list was replaced.
     */
    [[nodiscard]] const std::optional<VerdictBasis>& GetBasis() const noexcept;

    /**
     * @brief Read the summary of the list.
     * @return Counts and rates of the list as it is now.
     */
    [[nodiscard]] Summary GetSummary() const;

private:
    /** @brief Change the result of a line and the counts along with it. */
    void ChangeResult(InspectionItem& item, std::optional<CInspectionResult> result);

    ISessionObserver& m_observer;
    std::vector<InspectionItem> m_items;
    std::optional<VerdictBasis> m_basis;
    CSummaryCounter m_counter; ///< Counts `m_items` and nothing else
};
