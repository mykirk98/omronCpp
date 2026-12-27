#pragma once

#include <expected>
#include <optional>
#include <string>

#include "Mode.h"
#include "Reference.h"

/**
 * @brief Keeps the reference of each mode after the program ends, for the next start.
 */
class IReferenceRepository
{
public:
    virtual ~IReferenceRepository() = default;

    IReferenceRepository(const IReferenceRepository&) = delete;
    IReferenceRepository& operator=(const IReferenceRepository&) = delete;
    IReferenceRepository(IReferenceRepository&&) = delete;
    IReferenceRepository& operator=(IReferenceRepository&&) = delete;

    /**
     * @brief Load the reference of a mode.
     * @param mode Mode that the reference was made in.
     * @return The reference, nothing when none was saved, or the cause for the log when it cannot be read.
     */
    [[nodiscard]] virtual std::expected<std::optional<CReference>, std::string> Load(Mode mode) const = 0;

    /**
     * @brief Save the reference of a mode in place of the one before, which stays when this fails.
     * @param mode Mode that the reference was made in.
     * @param reference Reference to save.
     * @return Nothing, or the cause for the log when it cannot be saved.
     */
    [[nodiscard]] virtual std::expected<void, std::string> Save(Mode mode, const CReference& reference) = 0;

protected:
    IReferenceRepository() = default;
};
