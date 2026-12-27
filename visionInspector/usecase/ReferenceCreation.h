#pragma once

#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <variant>

#include "Mode.h"
#include "Progress.h"
#include "Reference.h"
#include "ReferenceInfo.h"

class CReferenceShelf;
class IClock;
class IImageFolder;
class IImageReader;
class ILogger;

/**
 * @brief How many images of a folder a reference would be made from.
 */
struct ReferenceImageCount
{
    size_t foundCount = 0; ///< Images in the folder
    size_t usedCount = 0;  ///< Images among them that would be read, at most `CReferenceCreation::MAXIMUM_IMAGES`
};

/**
 * @brief What a person gets to know about a reference that was just made.
 */
struct ReferenceCreated
{
    ReferenceInfo info;       ///< The new reference
    size_t excludedCount = 0; ///< Images left out because they could not be read or show no whole part
};

/**
 * @brief No reference was made because too few images could be used.
 */
struct TooFewImages
{
    size_t usableCount = 0; ///< Images that could be used
};

/**
 * @brief No reference was made because the images are not all of one size.
 */
struct ImageSizeDiffers
{
    std::filesystem::path file; ///< Full path of the first image whose size differs from the images before it
};

/**
 * @brief The new reference could not be written to the disk, so it is not used either.
 */
struct ReferenceNotSaved
{
};

/**
 * @brief No reference was made because somebody asked to stop.
 */
struct CreationCancelled
{
};

/**
 * @brief Why the reference of a mode was not replaced, with the values that a person sees.
 */
using ReferenceCreationFailure = std::variant<TooFewImages, ImageSizeDiffers, ReferenceNotSaved, CreationCancelled>;

/**
 * @brief The making of a reference from a folder of normal images. The mode keeps its old reference unless everything works.
 */
class CReferenceCreation final
{
public:
    /** @brief Most images that a reference is made from. */
    static constexpr size_t MAXIMUM_IMAGES = 300;

    /**
     * @param lister Lists the files of the folder; must outlive this object.
     * @param reader Reads the images; must outlive this object.
     * @param references Gets the new reference; must outlive this object.
     * @param clock Tells when the reference is made; must outlive this object.
     * @param logger Gets one line for each time that `Run` made a reference or failed, which a stop is not, and one when folders below could not be read; must outlive this object.
     */
    CReferenceCreation(const IImageFolder& lister, const IImageReader& reader, CReferenceShelf& references, const IClock& clock, ILogger& logger);

    /**
     * @brief Count the images of a folder without reading them.
     * @param folder Full path of the folder.
     * @param stopToken Checked at every file, so that a stop takes less than a second on a local disk.
     * @return Number of images, which is 0 when the folder cannot be read, or nothing after a stop.
     */
    [[nodiscard]] std::optional<ReferenceImageCount> CountImages(const std::filesystem::path& folder, std::stop_token stopToken) const;

    /**
     * @brief Make a reference from the images of a folder and use it for a mode from then on.
     * @param mode Mode whose reference is replaced.
     * @param sName Name that a person gave the reference, not empty.
     * @param folder Full path of the folder; when it has more than `MAXIMUM_IMAGES` images, evenly spread ones are used, with the first and the last.
     * @param onProgress Gets a number that grows from 0 to the number of used images, and reaches it when only the last calculation is left.
     * @param stopToken Checked until the reference is saved; a stop takes less than a second and leaves the old reference.
     * @return The new reference, or why the old one is still in use.
     * @throws std::invalid_argument The name is empty.
     */
    [[nodiscard]] std::expected<ReferenceCreated, ReferenceCreationFailure> Run(Mode mode, const std::string& sName, const std::filesystem::path& folder, const ProgressCallback& onProgress, std::stop_token stopToken);

private:
    /** @brief Save a new reference and use it, and log how it went. */
    [[nodiscard]] std::expected<ReferenceCreated, ReferenceCreationFailure> Save(Mode mode, CReference reference, size_t usedCount);

    const IImageFolder& m_lister;
    const IImageReader& m_reader;
    CReferenceShelf& m_references;
    const IClock& m_clock;
    ILogger& m_logger;
};
