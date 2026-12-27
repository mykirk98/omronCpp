#include "ReferenceCreation.h"

#include <algorithm>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <format>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <opencv2/core.hpp>

#include "IClock.h"
#include "IImageFolder.h"
#include "IImageReader.h"
#include "ILogger.h"
#include "ImageList.h"
#include "LogEvent.h"
#include "Mode.h"
#include "Progress.h"
#include "Reference.h"
#include "ReferenceBuilder.h"
#include "ReferenceInfo.h"
#include "ReferenceShelf.h"

namespace
{
/**
 * @brief The images of one reference, read twice into its builder. They are read one at a time, because together they could fill the memory.
 */
class CTwoReadings final
{
public:
    /**
     * @param files Full paths of the images.
     * @param reader Reads the images.
     * @param onProgress Told after every image, where one reading counts as half.
     * @param logger Gets a line when an image has another size.
     * @param stopToken Checked at every image.
     */
    CTwoReadings(const std::vector<std::filesystem::path>& files, const IImageReader& reader, const ProgressCallback& onProgress, ILogger& logger, std::stop_token stopToken)
        : m_files{files},
          m_reader{reader},
          m_onProgress{onProgress},
          m_logger{logger},
          m_stopToken{std::move(stopToken)}
    {
    }

    /**
     * @brief Give a builder all that it needs for its last calculation.
     * @param builder New builder.
     * @return Nothing, or why no reference can be made.
     */
    [[nodiscard]] std::expected<void, ReferenceCreationFailure> ReadInto(CReferenceBuilder& builder)
    {
        m_onProgress(0, m_files.size());
        if (const std::expected<void, ReferenceCreationFailure> surveyed = Survey(builder); !surveyed)
        {
            return surveyed;
        }

        const std::expected<std::vector<size_t>, ReferenceBuildFailure> usable = builder.FindParts(m_stopToken);
        // Only a stop makes it fail.
        return usable ? Add(builder, *usable) : std::unexpected{CreationCancelled{}};
    }

private:
    /** @brief Do the first reading. */
    [[nodiscard]] std::expected<void, ReferenceCreationFailure> Survey(CReferenceBuilder& builder)
    {
        for (size_t index = 0; index < m_files.size(); ++index)
        {
            const std::optional<cv::Mat> image = m_reader.Read(m_files[index]);
            if (m_stopToken.stop_requested())
            {
                return std::unexpected{CreationCancelled{}};
            }

            if (image)
            {
                if (!builder.Survey(index, *image))
                {
                    return std::unexpected{ReportOtherSize(m_files[index], image->size())};
                }

                m_imageSize = image->size();
            }

            m_onProgress((index + 1) / 2, m_files.size());
        }

        return {};
    }

    /** @brief Do the second reading, which passes the images that are not usable without reading them. */
    [[nodiscard]] std::expected<void, ReferenceCreationFailure> Add(CReferenceBuilder& builder, const std::vector<size_t>& usable) const
    {
        for (size_t index = 0; index < m_files.size(); ++index)
        {
            const std::optional<cv::Mat> image = std::ranges::binary_search(usable, index) ? m_reader.Read(m_files[index]) : std::nullopt;
            if (m_stopToken.stop_requested())
            {
                return std::unexpected{CreationCancelled{}};
            }

            if (image)
            {
                // Somebody may have replaced the file since the first reading.
                if (image->size() != m_imageSize)
                {
                    return std::unexpected{ReportOtherSize(m_files[index], image->size())};
                }

                builder.Add(index, *image);
            }

            m_onProgress((m_files.size() + index + 1) / 2, m_files.size());
        }

        return {};
    }

    [[nodiscard]] ImageSizeDiffers ReportOtherSize(const std::filesystem::path& file, cv::Size size) const
    {
        LogEvent(m_logger, LogLevel::Warn, "image_size_differs",
                 {{.key = "file", .sValue = file.string()},
                  {.key = "cause", .sValue = std::format("{}x{} instead of {}x{}", size.width, size.height, m_imageSize.width, m_imageSize.height)}});
        return ImageSizeDiffers{.file = file};
    }

    const std::vector<std::filesystem::path>& m_files;
    const IImageReader& m_reader;
    const ProgressCallback& m_onProgress;
    ILogger& m_logger;
    const std::stop_token m_stopToken;
    cv::Size m_imageSize;
};
} // namespace

/** @brief Find the images of a folder, and tell of a stop even when it came after the search last asked. */
static std::expected<FolderFiles, ListFailure> FindImages(const IImageFolder& lister, const std::filesystem::path& folder, const std::stop_token& stopToken)
{
    if (stopToken.stop_requested())
    {
        return std::unexpected{ListStopped{}};
    }

    std::expected<FolderFiles, ListFailure> found = images::Find(lister, folder, stopToken);
    return stopToken.stop_requested() ? std::unexpected{ListStopped{}} : std::move(found);
}

/** @brief Choose the images to use, which are all of them unless there are too many, and give their full paths. */
static std::vector<std::filesystem::path> ChooseImages(const std::filesystem::path& folder, const std::vector<std::filesystem::path>& found)
{
    static constexpr size_t LAST = CReferenceCreation::MAXIMUM_IMAGES - 1;

    const size_t count = std::min(found.size(), CReferenceCreation::MAXIMUM_IMAGES);
    std::vector<std::filesystem::path> files;
    files.reserve(count);
    for (size_t index = 0; index < count; ++index)
    {
        // The half of `LAST` makes the division round to the nearest number.
        const size_t position = count == found.size() ? index : (index * (found.size() - 1) + LAST / 2) / LAST;
        files.push_back(folder / found[position]);
    }

    return files;
}

static TooFewImages ReportTooFewImages(ILogger& logger, size_t usableCount, const std::string& sCause)
{
    LogEvent(logger, LogLevel::Warn, "too_few_images", {{.key = "usable_count", .sValue = std::to_string(usableCount)}, {.key = "cause", .sValue = sCause}});
    return TooFewImages{.usableCount = usableCount};
}

/** @brief Find the images to make a reference from, and log which folders were skipped or why there are no images. */
static std::expected<std::vector<std::filesystem::path>, ReferenceCreationFailure> FindImagesOrReport(const IImageFolder& lister, const std::filesystem::path& folder, ILogger& logger, const std::stop_token& stopToken)
{
    std::expected<FolderFiles, ListFailure> found = FindImages(lister, folder, stopToken);
    if (!found)
    {
        if (std::holds_alternative<ListStopped>(found.error()))
        {
            return std::unexpected{CreationCancelled{}};
        }

        return std::unexpected{ReportTooFewImages(logger, 0, "cannot read " + folder.string() + ": " + std::get<FolderUnreadable>(found.error()).sCause)};
    }

    images::LogSkippedFolders(logger, found->skippedFolders);
    if (found->files.empty())
    {
        return std::unexpected{ReportTooFewImages(logger, 0, "no image files in " + folder.string())};
    }

    return std::move(found->files);
}

CReferenceCreation::CReferenceCreation(const IImageFolder& lister, const IImageReader& reader, CReferenceShelf& references, const IClock& clock, ILogger& logger)
    : m_lister{lister},
      m_reader{reader},
      m_references{references},
      m_clock{clock},
      m_logger{logger}
{
}

std::optional<ReferenceImageCount> CReferenceCreation::CountImages(const std::filesystem::path& folder, std::stop_token stopToken) const
{
    const std::expected<FolderFiles, ListFailure> found = FindImages(m_lister, folder, stopToken);
    if (!found && std::holds_alternative<ListStopped>(found.error()))
    {
        return std::nullopt;
    }

    const size_t foundCount = found ? found->files.size() : 0;
    return ReferenceImageCount{.foundCount = foundCount, .usedCount = std::min(foundCount, MAXIMUM_IMAGES)};
}

std::expected<ReferenceCreated, ReferenceCreationFailure> CReferenceCreation::Run(Mode mode, const std::string& sName, const std::filesystem::path& folder, const ProgressCallback& onProgress, std::stop_token stopToken)
{
    if (sName.empty())
    {
        throw std::invalid_argument{"A reference needs a name."};
    }

    const std::expected<std::vector<std::filesystem::path>, ReferenceCreationFailure> found = FindImagesOrReport(m_lister, folder, m_logger, stopToken);
    if (!found)
    {
        return std::unexpected{found.error()};
    }

    const std::vector<std::filesystem::path> files = ChooseImages(folder, *found);
    CReferenceBuilder builder;
    if (const std::expected<void, ReferenceCreationFailure> read = CTwoReadings{files, m_reader, onProgress, m_logger, stopToken}.ReadInto(builder); !read)
    {
        return std::unexpected{read.error()};
    }

    std::expected<CReference, ReferenceBuildFailure> reference = builder.Finish(sName, m_clock.Now(), stopToken);
    // Asked again instead of looking for `Cancelled`, because the stop may have come after the calculation last asked.
    if (stopToken.stop_requested())
    {
        return std::unexpected{CreationCancelled{}};
    }

    if (!reference)
    {
        return std::unexpected{ReportTooFewImages(m_logger, reference.error().usableCount, std::format("fewer than {} usable images in {}", CReferenceBuilder::MINIMUM_IMAGES, folder.string()))};
    }

    return Save(mode, std::move(*reference), files.size());
}

std::expected<ReferenceCreated, ReferenceCreationFailure> CReferenceCreation::Save(Mode mode, CReference reference, size_t usedCount)
{
    if (const std::expected<void, std::string> saved = m_references.Replace(mode, std::move(reference)); !saved)
    {
        LogEvent(m_logger, LogLevel::Error, "reference_not_saved", {{.key = "mode", .sValue = std::string{GetModeName(mode)}}, {.key = "cause", .sValue = saved.error()}});
        return std::unexpected{ReferenceNotSaved{}};
    }

    const ReferenceInfo info = m_references.GetInfo(mode).value();
    const size_t excludedCount = usedCount - static_cast<size_t>(info.iImageCount);
    LogEvent(m_logger, LogLevel::Info, "reference_created",
             {{.key = "mode", .sValue = std::string{GetModeName(mode)}},
              {.key = "reference", .sValue = info.sName},
              {.key = "image_count", .sValue = std::to_string(info.iImageCount)},
              {.key = "excluded_count", .sValue = std::to_string(excludedCount)}});
    return ReferenceCreated{.info = info, .excludedCount = excludedCount};
}
