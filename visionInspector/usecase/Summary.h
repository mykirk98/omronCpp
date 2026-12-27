#pragma once

#include <compare>
#include <cstddef>
#include <map>
#include <optional>
#include <span>

#include "InspectionItem.h"
#include "InspectionResult.h"

/**
 * @brief How many images of a group are NG.
 */
struct Rate
{
    size_t count = 0; ///< Images that are NG
    size_t total = 0; ///< Every image of the group
};

/**
 * @brief How the images of a list were judged. Without a reference there are no rates, and a rate without any image to divide by is missing too.
 */
struct Summary
{
    size_t imageCount = 0;            ///< Every image of the list
    size_t inspectedCount = 0;        ///< Images with a verdict, including the unreadable ones
    size_t okCount = 0;               ///< Images that are OK
    size_t ngCount = 0;               ///< Images that are NG
    size_t notJudgedCount = 0;        ///< Images that could be read but not judged
    size_t withoutReferenceCount = 0; ///< Images in `notJudgedCount` that were inspected without a reference
    size_t unreadableCount = 0;       ///< Images that could not be read
    std::optional<Rate> caught;       ///< Defective parts that are NG, among those that were inspected and could be read
    std::optional<Rate> falseAlarm;   ///< Good parts that are NG, among those that were inspected and could be read
};

/**
 * @brief Sum up a list of images.
 * @param items Lines of the list.
 * @return Counts and rates of these lines.
 */
[[nodiscard]] Summary Summarize(std::span<const InspectionItem> items);

/**
 * @brief The counts of a list that changes line by line. Its summary does not take longer for a longer list.
 */
class CSummaryCounter final
{
public:
    /**
     * @brief Count a line.
     * @param item Line of the list.
     */
    void Add(const InspectionItem& item);

    /**
     * @brief Stop counting a line, such as one that is about to change.
     * @param item Line as it was when it was added.
     * @throws std::invalid_argument When no line like this one is counted.
     */
    void Remove(const InspectionItem& item);

    /**
     * @brief Sum up the counted lines.
     * @return Counts and rates, the same as `Summarize` gives for these lines.
     */
    [[nodiscard]] Summary GetSummary() const;

private:
    /** @brief Everything about a line that matters to a summary. */
    struct LineKind
    {
        std::optional<Truth> truth;            ///< What the part really is, or nothing when that is not known
        std::optional<Verdict> verdict;        ///< Verdict, or nothing before the inspection
        std::optional<NotJudgedReason> reason; ///< Why the image was not judged, or nothing

        auto operator<=>(const LineKind&) const = default;
    };

    [[nodiscard]] static LineKind GetKind(const InspectionItem& item) noexcept;

    template <typename Condition>
    [[nodiscard]] size_t CountLines(Condition condition) const;
    [[nodiscard]] size_t CountVerdict(Verdict verdict) const;
    [[nodiscard]] std::optional<Rate> GetNgRate(Truth truth) const;

    std::map<LineKind, size_t> m_lineCounts; ///< Only kinds with at least one line
};
