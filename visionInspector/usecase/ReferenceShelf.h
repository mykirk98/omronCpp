#pragma once

#include <expected>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "Mode.h"
#include "Reference.h"
#include "ReferenceInfo.h"

class ILogger;
class IReferenceRepository;

/**
 * @brief The references in use, at most one for each mode. A reference that was given out stays valid after another one takes its place.
 */
class CReferenceShelf final
{
public:
    /**
     * @param repository Keeps the references for the next start; must outlive this object.
     * @param logger Gets a line for every reference that cannot be read; must outlive this object.
     */
    CReferenceShelf(IReferenceRepository& repository, ILogger& logger);

    /**
     * @brief Load the saved reference of a mode in place of the one in use.
     * @param mode Mode that the reference was made in.
     * @return False when it cannot be read, which is logged and leaves the mode without a reference; true also when none was saved.
     */
    [[nodiscard]] bool Load(Mode mode);

    /**
     * @brief Read the reference that a mode uses now.
     * @param mode Mode that the reference was made in.
     * @return The same object until the reference is loaded or replaced, or `nullptr` when the mode has none.
     */
    [[nodiscard]] std::shared_ptr<const CReference> Get(Mode mode) const noexcept;

    /**
     * @brief Read what the screen shows about the reference that a mode uses now.
     * @param mode Mode that the reference was made in.
     * @return Name, number of images and time of the reference, or nothing when the mode has none.
     */
    [[nodiscard]] std::optional<ReferenceInfo> GetInfo(Mode mode) const;

    /**
     * @brief Save a new reference of a mode and use it from then on, or keep the one before when it cannot be saved.
     * @param mode Mode that the reference was made in.
     * @param reference Reference that takes the place of the one before.
     * @return Nothing, or the cause when it cannot be saved, which the caller logs.
     */
    [[nodiscard]] std::expected<void, std::string> Replace(Mode mode, CReference reference);

private:
    IReferenceRepository& m_repository;
    ILogger& m_logger;
    std::map<Mode, std::shared_ptr<const CReference>> m_references; ///< A mode without a reference is not in it
};
