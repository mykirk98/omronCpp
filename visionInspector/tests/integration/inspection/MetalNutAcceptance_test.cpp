#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>
#include <opencv2/core/utility.hpp>
#include <opencv2/imgproc.hpp>

#include "ImageFiles.h"
#include "InspectionResult.h"
#include "Judge.h"
#include "LocalTime.h"
#include "Reference.h"
#include "ReferenceBuilder.h"
#include "Sensitivity.h"

using testing::IsEmpty;
using testing::Le;
using testing::PrintToString;
using testing::SizeIs;

static constexpr LocalTime CREATED_AT{.iYear = 2026, .iMonth = 12, .iDay = 28, .iHour = 9, .iMinute = 30, .iSecond = 5, .iUtcOffsetMinutes = 540};

// The goal of docs/inspection/spec.md, section 9.1.
static constexpr int LEAST_CAUGHT = 89;
static constexpr size_t MOST_FALSE_ALARMS = 2;

namespace
{
/** @brief An image of the dataset. */
struct DatasetImage
{
    std::string sName; ///< Path from the folder that was read, such as `scratch/020.png`
    cv::Mat pixels;    ///< Image as the program reads it
};

/** @brief How the verdicts of the test images compare with the folders that the images are in. */
struct Tally
{
    int iCaught = 0;                      ///< Defective parts that are NG
    std::vector<std::string> missed;      ///< Names of the defective parts that are not NG
    std::vector<std::string> falseAlarms; ///< Names of the good parts that are NG
};

/** @brief What docs/inspection/inspection-method.md, section 7, measured at a sensitivity. */
struct MeasuredRow
{
    int iLevel = 0;       ///< Level of the sensitivity
    int iCaught = 0;      ///< Defective parts that were NG
    int iFalseAlarms = 0; ///< Good parts that were NG
};
} // namespace

/** @brief Do the same work for every number below a count, on all processor cores at once. */
template <typename Work>
static void DoInParallel(size_t count, const Work& work)
{
    cv::parallel_for_(cv::Range{0, static_cast<int>(count)}, [&work](const cv::Range& range) {
        for (int iIndex = range.start; iIndex < range.end; ++iIndex)
        {
            work(static_cast<size_t>(iIndex));
        }
    });
}

/** @brief Find the folder of the MVTec AD dataset, which the repository may not contain. */
static std::optional<std::filesystem::path> FindDataset()
{
    const char* const pszFolder = std::getenv("MVTEC_AD_DIR");
    return pszFolder != nullptr && *pszFolder != '\0' ? std::optional<std::filesystem::path>{pszFolder} : std::nullopt;
}

static std::vector<std::filesystem::path> ListImages(const std::filesystem::path& folder)
{
    std::vector<std::filesystem::path> files;
    for (const std::filesystem::directory_entry& entry : std::filesystem::recursive_directory_iterator{folder})
    {
        if (entry.path().extension() == ".png")
        {
            files.push_back(entry.path());
        }
    }
    std::ranges::sort(files);
    return files;
}

static cv::Mat ReadImage(const std::filesystem::path& file)
{
    const std::optional<cv::Mat> image = CImageFiles{}.Read(file);
    if (!image.has_value())
    {
        throw std::runtime_error{"Cannot read " + file.string()};
    }
    return *image;
}

/** @brief Read every image below a folder of the dataset, in the order of the names. */
static std::vector<DatasetImage> ReadImages(const std::filesystem::path& folder)
{
    const std::vector<std::filesystem::path> files = ListImages(folder);
    std::vector<DatasetImage> images(files.size());
    DoInParallel(files.size(), [&](size_t index) {
        images[index] = {.sName = files[index].lexically_relative(folder).string(), .pixels = ReadImage(files[index])};
    });
    return images;
}

static CReference MakeReference(const std::vector<DatasetImage>& images)
{
    CReferenceBuilder builder;
    for (size_t index = 0; index < images.size(); ++index)
    {
        if (!builder.Survey(index, images[index].pixels))
        {
            throw std::runtime_error{"The size of this image differs: " + images[index].sName};
        }
    }
    const std::vector<size_t> found = builder.FindParts({}).value();
    for (const size_t index : found)
    {
        builder.Add(index, images[index].pixels);
    }
    std::expected<CReference, ReferenceBuildFailure> reference = builder.Finish("metal_nut", CREATED_AT, {});
    if (!reference.has_value())
    {
        throw std::runtime_error{"Too few images could be used: " + std::to_string(reference.error().usableCount)};
    }
    return std::move(*reference);
}

/** @brief Give the reference of the normal images, which is made only once because that takes the longest. */
static const CReference& GetReference()
{
    static const CReference reference = MakeReference(ReadImages(FindDataset().value() / "metal_nut" / "train" / "good"));
    return reference;
}

static const std::vector<DatasetImage>& GetTestImages()
{
    static const std::vector<DatasetImage> images = ReadImages(FindDataset().value() / "metal_nut" / "test");
    return images;
}

/** @brief Judge every image, and give the results in the order of the images. */
static std::vector<CInspectionResult> JudgeAll(const std::vector<DatasetImage>& images, CSensitivity sensitivity)
{
    const CReference& reference = GetReference();
    std::vector<CInspectionResult> results(images.size(), CInspectionResult::Unreadable());
    DoInParallel(images.size(), [&](size_t index) { results[index] = inspection::Judge(images[index].pixels, &reference, sensitivity); });
    return results;
}

/** @brief Judge test images of the metal nut, and compare the verdicts with the truth. */
static Tally TallyVerdicts(const std::vector<DatasetImage>& images, CSensitivity sensitivity)
{
    const std::vector<CInspectionResult> results = JudgeAll(images, sensitivity);
    Tally tally;
    for (size_t index = 0; index < images.size(); ++index)
    {
        const std::string& sName = images[index].sName;
        const bool bGood = sName.starts_with("good/");
        const bool bNg = results[index].GetVerdict() == Verdict::Ng;
        if (bGood && bNg)
        {
            tally.falseAlarms.push_back(sName);
        }
        else if (!bGood && bNg)
        {
            ++tally.iCaught;
        }
        else if (!bGood)
        {
            tally.missed.push_back(sName);
        }
    }
    return tally;
}

/** @brief Turn every image clockwise by a multiple of 90 degrees. */
static std::vector<DatasetImage> TurnAll(std::vector<DatasetImage> images, cv::RotateFlags turn)
{
    for (DatasetImage& image : images)
    {
        cv::Mat turned;
        cv::rotate(image.pixels, turned, turn);
        image.pixels = turned;
    }
    return images;
}

static void ExpectGoal(const Tally& tally)
{
    EXPECT_GE(tally.iCaught, LEAST_CAUGHT) << "missed: " << PrintToString(tally.missed);
    EXPECT_THAT(tally.falseAlarms, SizeIs(Le(MOST_FALSE_ALARMS)));
}

/** @brief List the test images of every product of the dataset but the metal nut. */
static std::vector<std::filesystem::path> ListOtherProducts()
{
    std::vector<std::filesystem::path> files;
    for (const std::filesystem::directory_entry& product : std::filesystem::directory_iterator{FindDataset().value()})
    {
        if (product.is_directory() && product.path().filename() != "metal_nut")
        {
            const std::vector<std::filesystem::path> images = ListImages(product.path() / "test");
            files.insert(files.end(), images.begin(), images.end());
        }
    }
    return files;
}

/** @brief Judge an image after it was brought to the size of the images that the reference was made from. */
static CInspectionResult JudgeResized(const cv::Mat& image)
{
    const ReferenceData& reference = GetReference().GetData();
    cv::Mat resized;
    cv::resize(image, resized, {reference.iImageWidth, reference.iImageHeight}, 0.0, 0.0, cv::INTER_AREA);
    return inspection::Judge(resized, &GetReference(), {});
}

/** @brief The metal nut of the MVTec AD dataset, for which the method was made. Without the dataset, its tests are skipped. */
class CMetalNutAcceptanceTest : public testing::Test
{
protected:
    void SetUp() override
    {
        if (!FindDataset().has_value())
        {
            GTEST_SKIP() << "MVTEC_AD_DIR does not name the folder of the MVTec AD dataset.";
        }
    }
};

// When another test of this file fails, this one tells whether the reference is the cause.
TEST_F(CMetalNutAcceptanceTest, shouldMakeTheReferenceThatTheMethodDescribes)
{
    const ReferenceData& reference = GetReference().GetData();

    EXPECT_EQ(reference.iImageCount, 220);
    EXPECT_EQ(reference.iLevel, 67);
    EXPECT_NEAR(reference.scale, 0.990, 0.02 * 0.990);
    EXPECT_EQ(reference.iSymmetry, 4);
    EXPECT_EQ(reference.otherShapes.size(), 1U);
    EXPECT_NEAR(reference.limits[0], 4.15, 0.02 * 4.15);
    EXPECT_NEAR(reference.limits[1], 2.41, 0.02 * 2.41);
    EXPECT_NEAR(reference.limits[2], 4.00, 0.02 * 4.00);
}

TEST_F(CMetalNutAcceptanceTest, shouldFindThePartInEveryTestImage)
{
    const std::vector<DatasetImage>& images = GetTestImages();
    const std::vector<CInspectionResult> results = JudgeAll(images, {});

    std::vector<std::string> notJudged;
    for (size_t index = 0; index < images.size(); ++index)
    {
        if (results[index].GetVerdict() == Verdict::NotJudged)
        {
            notJudged.push_back(images[index].sName);
        }
    }

    EXPECT_EQ(images.size(), 115U);
    EXPECT_THAT(notJudged, IsEmpty());
}

TEST_F(CMetalNutAcceptanceTest, shouldCatchDefectsWithoutFalseAlarms)
{
    ExpectGoal(TallyVerdicts(GetTestImages(), {}));
}

TEST_F(CMetalNutAcceptanceTest, shouldCatchDefectsWhenThePartIsTurned)
{
    for (const cv::RotateFlags turn : {cv::ROTATE_90_CLOCKWISE, cv::ROTATE_180, cv::ROTATE_90_COUNTERCLOCKWISE})
    {
        // OpenCV numbers the turns by 90, 180 and 270 degrees from 0.
        SCOPED_TRACE(testing::Message{} << "turned by " << 90 * (turn + 1) << " degrees");
        ExpectGoal(TallyVerdicts(TurnAll(GetTestImages(), turn), {}));
    }
}

TEST_F(CMetalNutAcceptanceTest, shouldJudgeAsMeasuredAtEverySensitivity)
{
    static constexpr std::array<MeasuredRow, 10> MEASURED{{{1, 81, 0}, {2, 86, 0}, {3, 89, 0}, {4, 90, 0}, {5, 92, 0}, {6, 92, 2}, {7, 93, 4}, {8, 93, 5}, {9, 93, 10}, {10, 93, 13}}};
    for (const MeasuredRow& row : MEASURED)
    {
        SCOPED_TRACE(testing::Message{} << "sensitivity " << row.iLevel);
        const Tally tally = TallyVerdicts(GetTestImages(), CSensitivity::FromLevel(row.iLevel).value());

        EXPECT_NEAR(tally.iCaught, row.iCaught, 2) << "missed: " << PrintToString(tally.missed);
        EXPECT_NEAR(static_cast<int>(tally.falseAlarms.size()), row.iFalseAlarms, 2) << "false alarms: " << PrintToString(tally.falseAlarms);
    }
}

TEST_F(CMetalNutAcceptanceTest, shouldFindNoPartInImagesOfOtherProducts)
{
    const std::vector<std::filesystem::path> files = ListOtherProducts();
    std::vector<std::optional<NotJudgedReason>> reasons(files.size());
    DoInParallel(files.size(), [&](size_t index) { reasons[index] = JudgeResized(ReadImage(files[index])).GetReason(); });

    std::vector<std::string> found;
    for (size_t index = 0; index < files.size(); ++index)
    {
        if (reasons[index] != NotJudgedReason::PartNotFound)
        {
            found.push_back(files[index].string());
        }
    }

    EXPECT_EQ(files.size(), 1610U);
    EXPECT_THAT(found, IsEmpty());
}
