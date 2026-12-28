#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <mach/mach.h>
#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>

#include "CameraDescriptor.h"
#include "CaptureStore.h"
#include "CsvResultWriter.h"
#include "CurrentBasis.h"
#include "FakeCameraGateway.h"
#include "FakeCaptureObserver.h"
#include "FakeClock.h"
#include "FakeLogger.h"
#include "FakeSessionObserver.h"
#include "ICaptureStore.h"
#include "ImageFiles.h"
#include "InspectionItem.h"
#include "InspectionResult.h"
#include "InspectionSession.h"
#include "LiveCapture.h"
#include "LocalTime.h"
#include "MapCompare.h"
#include "Mode.h"
#include "Notice.h"
#include "NutImage.h"
#include "NutReference.h"
#include "Reference.h"
#include "ReferenceCreation.h"
#include "ReferenceFiles.h"
#include "ReferenceShelf.h"
#include "Reinspection.h"
#include "ResultExport.h"
#include "SampleItems.h"
#include "SampleResults.h"
#include "SettingsFile.h"
#include "SettingsKeeper.h"
#include "StorageFailure.h"
#include "TempFolder.h"
#include "VirtualLight.h"

using testing::AllOf;
using testing::Each;
using testing::ElementsAre;
using testing::Field;
using testing::Optional;
using testing::Property;
using testing::SizeIs;
using testing::UnorderedElementsAre;
using testing::UnorderedElementsAreArray;

static constexpr LocalTime NOW{.iYear = 2026, .iMonth = 12, .iDay = 28, .iHour = 9, .iMinute = 30, .iSecond = 5, .iUtcOffsetMinutes = 540};
static const CameraDescriptor CAMERA{.sSerialNumber = "SERIAL1", .sModelName = "MODEL-12", .sTableName = "12MP_2"};
static const std::string REFERENCE_NAME = "금속 너트";

// So many images are captured with a real camera to see whether the live mode is complete, from docs/inspection/spec.md, section 9.2.
static constexpr size_t IMAGE_COUNT = 10;

/** @brief Gives the image that the camera captures for a request, whose number counts from 1. */
using ImageSource = std::function<cv::Mat(size_t number)>;

namespace
{
/**
 * @brief Captured images in files, on a disk that has just enough space for the next one. What the disk of this computer has does not matter.
 */
class CRoomyCaptureStore final : public ICaptureStore
{
public:
    /**
     * @param capturesFolder Full path of the storage place.
     */
    explicit CRoomyCaptureStore(const std::filesystem::path& capturesFolder)
        : m_store{capturesFolder}
    {
    }

    [[nodiscard]] uint64_t GetAvailableBytes() const override
    {
        return CLiveCapture::MINIMUM_FREE_BYTES;
    }

    [[nodiscard]] std::expected<std::filesystem::path, StorageFailure> CreateFolder(const LocalTime& startedAt, const std::string& sCameraName) override
    {
        return m_store.CreateFolder(startedAt, sCameraName);
    }

    [[nodiscard]] std::expected<std::filesystem::path, StorageFailure> Save(const std::filesystem::path& folder, const std::string& sSerialNumber, size_t number, const cv::Mat& image) override
    {
        return m_store.Save(folder, sSerialNumber, number, image);
    }

private:
    CCaptureStore m_store;
};

/**
 * @brief The live mode of the program, put together as `main.cpp` does it but with a camera in memory and without the screen and its threads.
 */
class CLiveProgram final
{
public:
    /**
     * @param programFolder Full path of the folder that the program keeps its files in.
     * @param capturesFolder Full path of the folder that the images go to.
     */
    CLiveProgram(const std::filesystem::path& programFolder, const std::filesystem::path& capturesFolder)
        : m_captureStore{capturesFolder},
          m_referenceFiles{programFolder},
          m_settingsFile{programFolder},
          m_resultWriter{programFolder / "results"}
    {
    }

    /**
     * @brief Capture images as the start button does, and request a stop while the last one is on its way.
     * @param count Number of images.
     * @param giveImage Called while the camera captures an image.
     * @return How many images the list got, and the problem if one ended the capture.
     */
    CaptureOutcome Capture(size_t count, const ImageSource& giveImage)
    {
        std::stop_source stopSource;
        m_gateway.SetAnswers({.onWait = [&](size_t number) {
            if (number == count)
            {
                stopSource.request_stop();
            }

            return giveImage(number);
        }});
        return m_liveCapture.Run(CAMERA, m_captureObserver, stopSource.get_token());
    }

    /**
     * @brief Make a reference.
     * @param mode Mode that gets the reference.
     * @param sName Name of the reference.
     * @param normalFolder Full path of the folder with the normal images.
     * @return The new reference, or why there is none.
     */
    [[nodiscard]] std::expected<ReferenceCreated, ReferenceCreationFailure> MakeReference(Mode mode, const std::string& sName, const std::filesystem::path& normalFolder)
    {
        return m_referenceCreation.Run(mode, sName, normalFolder, [](size_t, size_t) {}, {});
    }

    /**
     * @brief Read the reference that a mode uses now.
     * @param mode Mode that the reference was made in.
     * @return The same object until the mode gets another one, or `nullptr` when it has none.
     */
    [[nodiscard]] std::shared_ptr<const CReference> GetReference(Mode mode) const noexcept
    {
        return m_references.Get(mode);
    }

    /** @brief Judge every captured image again with the reference of now. */
    [[nodiscard]] bool Reinspect()
    {
        return m_liveReinspection.Run([](size_t, size_t) {}, {});
    }

    /**
     * @brief Save the results of the list.
     * @return Full path of the new file, or a notice when it could not be written.
     */
    [[nodiscard]] std::expected<std::filesystem::path, Notice> SaveResults()
    {
        return m_liveExport.Run();
    }

    /**
     * @brief Read the list.
     * @return Every line in its order.
     */
    [[nodiscard]] const std::vector<InspectionItem>& GetItems() const noexcept
    {
        return m_liveSession.GetItems();
    }

    /**
     * @brief Read the log.
     * @return Every line in its order.
     */
    [[nodiscard]] std::vector<std::string> GetLogLines() const
    {
        return m_logger.GetLines();
    }

    /** @brief Tell whether the light is on. */
    [[nodiscard]] bool IsLightOn() const noexcept
    {
        return m_light.IsOn();
    }

private:
    // Each member uses only those above it, which therefore live longer.
    CFakeLogger m_logger;
    const CFakeClock m_clock{NOW};
    std::vector<std::string> m_calls; ///< What the fakes write down, which these tests do not need
    CFakeCameraGateway m_gateway{m_calls};
    CFakeCaptureObserver m_captureObserver{m_calls};
    CVirtualLight m_light;
    CRoomyCaptureStore m_captureStore;
    const CImageFiles m_imageFiles;
    CReferenceFiles m_referenceFiles;
    CSettingsFile m_settingsFile;
    CCsvResultWriter m_resultWriter;
    CFakeSessionObserver m_screenList;

    CSettingsKeeper m_settings{m_settingsFile, m_logger};
    CReferenceShelf m_references{m_referenceFiles, m_logger};
    CInspectionSession m_liveSession{m_screenList};
    const CCurrentBasis m_liveBasis{Mode::Live, m_references, m_settings};

    CReferenceCreation m_referenceCreation{m_imageFiles, m_imageFiles, m_references, m_clock, m_logger};
    CLiveCapture m_liveCapture{m_liveSession, m_liveBasis, {.camera = m_gateway, .light = m_light, .store = m_captureStore, .clock = m_clock, .logger = m_logger}};
    CReinspection m_liveReinspection{m_liveSession, m_liveBasis, m_imageFiles, m_logger};
    CResultExport m_liveExport{m_liveSession, m_resultWriter, m_clock, m_logger};
};
} // namespace

/** @brief Make a small image that is gray all over. */
static cv::Mat MakeGrayImage(size_t brightness)
{
    return cv::Mat(48, 64, CV_8UC1, cv::Scalar{static_cast<double>(brightness)});
}

/** @brief Read every file of a folder, by its name. */
static std::map<std::string, std::string> ReadFiles(const std::filesystem::path& folder)
{
    std::map<std::string, std::string> files;
    for (const std::string& sName : ListNames(folder))
    {
        files[sName] = ReadText(folder / sName);
    }
    return files;
}

/** @brief Describe parts that each get another verdict: a nut with a dark spot, a normal nut and a bar. */
static std::vector<NutImage> DescribePartsOfEveryKind()
{
    NutImage stainedNut = DescribeNut();
    stainedNut.stains = {{.center = {155.0, 0.0}, .radius = 25.0}};
    NutImage bar = DescribeNut();
    bar.subject = NutSubject::OtherObject;
    return {stainedNut, DescribeNut(), bar};
}

/**
 * @brief Write down what a result file has to contain, from docs/inspection/spec.md, section 7.
 * @param folder Full path of the folder with the images.
 * @param judgements The cells of each image from the verdict on.
 * @return Bytes of the file.
 */
static std::string MakeResultText(const std::filesystem::path& folder, const std::vector<std::string>& judgements)
{
    std::string sText = "\xEF\xBB\xBFnumber,image,verdict,reason,defect_count,truth,sensitivity,reference\n";
    for (size_t index = 0; index < judgements.size(); ++index)
    {
        const size_t number = index + 1;
        sText += std::format("{},{}/SERIAL1-{}.bmp,{}\n", number, folder.string(), number, judgements[index]);
    }
    return sText;
}

/** @brief Pick the log lines about single images, which are the only ones with a number. */
static std::vector<std::string> PickImageLines(const std::vector<std::string>& lines)
{
    std::vector<std::string> picked;
    std::ranges::copy_if(lines, std::back_inserter(picked), [](const std::string& sLine) { return sLine.contains(" number="); });
    return picked;
}

/** @brief Read how many bytes of memory this process uses right now. */
static int64_t GetUsedMemory()
{
    task_vm_info_data_t info{};
    mach_msg_type_number_t size = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &size) != KERN_SUCCESS)
    {
        throw std::runtime_error{"Cannot read the memory of this process"};
    }

    return static_cast<int64_t>(info.phys_footprint);
}

/** @brief A program without a reference, and a folder for its files and for the images. */
class CLiveModeTest : public testing::Test
{
protected:
    /** @brief Capture parts, one image of each. */
    CaptureOutcome CaptureParts(const std::vector<NutImage>& parts)
    {
        return m_program.Capture(parts.size(), [&parts](size_t number) { return DrawNutImage(parts.at(number - 1)); });
    }

    const CTempFolder m_folder;
    const std::filesystem::path m_programFolder = m_folder.GetPath() / "VisionInspector";
    const std::filesystem::path m_capturesFolder = m_folder.GetPath() / "captures";
    const std::filesystem::path m_firstFolder = m_capturesFolder / "2026-12-28_09-30-05" / "12MP_2";    ///< Images of the first capture
    const std::filesystem::path m_secondFolder = m_capturesFolder / "2026-12-28_09-30-05-2" / "12MP_2"; ///< Images of the second one
    CLiveProgram m_program{m_programFolder, m_capturesFolder};
};

// The first goal of docs/inspection/spec.md, section 9.2.
TEST_F(CLiveModeTest, shouldSaveEveryImageOfTheList)
{
    const CaptureOutcome outcome = m_program.Capture(IMAGE_COUNT, MakeGrayImage);

    EXPECT_FALSE(outcome.notice.has_value());
    const std::vector<InspectionItem>& items = m_program.GetItems();
    ASSERT_THAT(items, SizeIs(IMAGE_COUNT));
    EXPECT_THAT(ListNames(m_firstFolder), UnorderedElementsAreArray(GetNames(items)));
    for (size_t index = 0; index < items.size(); ++index)
    {
        SCOPED_TRACE(items[index].file);
        EXPECT_TRUE(AreSame(cv::imread(items[index].file.string(), cv::IMREAD_UNCHANGED), MakeGrayImage(index + 1)));
    }
}

// The second goal of docs/inspection/spec.md, section 9.2.
TEST_F(CLiveModeTest, shouldKeepTheImagesOfTheCaptureBefore)
{
    m_program.Capture(IMAGE_COUNT, MakeGrayImage);
    const std::map<std::string, std::string> firstFiles = ReadFiles(m_firstFolder);

    m_program.Capture(3, [](size_t number) { return MakeGrayImage(100 + number); });

    EXPECT_THAT(firstFiles, SizeIs(IMAGE_COUNT));
    EXPECT_EQ(ReadFiles(m_firstFolder), firstFiles);
    const auto isInSecondFolder = [this](const std::string& sName) { return Field(&InspectionItem::file, m_secondFolder / sName); };
    EXPECT_THAT(m_program.GetItems(), ElementsAre(isInSecondFolder("SERIAL1-1.bmp"), isInSecondFolder("SERIAL1-2.bmp"), isInSecondFolder("SERIAL1-3.bmp")));
    EXPECT_THAT(ListNames(m_secondFolder), UnorderedElementsAre("SERIAL1-1.bmp", "SERIAL1-2.bmp", "SERIAL1-3.bmp"));
}

// The third goal of docs/inspection/spec.md, section 9.2.
TEST_F(CLiveModeTest, shouldLogThatTheLightIsOnFromBeforeTheRequestUntilTheImageIsThere)
{
    std::vector<bool> lightStates;
    m_program.Capture(IMAGE_COUNT, [this, &lightStates](size_t number) {
        lightStates.push_back(m_program.IsLightOn());
        return MakeGrayImage(number);
    });

    std::vector<std::string> expectedLines;
    for (size_t number = 1; number <= IMAGE_COUNT; ++number)
    {
        for (const std::string_view event : {"light_on", "image_requested", "image_received", "light_off"})
        {
            expectedLines.push_back(std::format("[info] {} number={}", event, number));
        }
    }
    EXPECT_EQ(PickImageLines(m_program.GetLogLines()), expectedLines);
    // The light really was as the log tells.
    EXPECT_THAT(lightStates, AllOf(SizeIs(IMAGE_COUNT), Each(true)));
    EXPECT_FALSE(m_program.IsLightOn());
}

TEST_F(CLiveModeTest, shouldJudgeOnlyWithAReferenceOfItsOwn)
{
    // In a capture of their own, because a reference made from defective parts too would let their defects pass.
    CaptureParts(DescribeNormalNuts());
    ASSERT_TRUE(m_program.MakeReference(Mode::Dataset, "dataset", m_firstFolder).has_value());
    const std::shared_ptr<const CReference> pDatasetReference = m_program.GetReference(Mode::Dataset);

    CaptureParts(DescribePartsOfEveryKind());
    EXPECT_THAT(GetResults(m_program.GetItems()), ElementsAre(NO_REFERENCE, NO_REFERENCE, NO_REFERENCE));

    ASSERT_TRUE(m_program.MakeReference(Mode::Live, REFERENCE_NAME, m_firstFolder).has_value());
    EXPECT_TRUE(m_program.Reinspect());

    const auto hasVerdict = [](Verdict verdict) { return Optional(Property(&CInspectionResult::GetVerdict, verdict)); };
    EXPECT_THAT(GetResults(m_program.GetItems()), ElementsAre(hasVerdict(Verdict::Ng), hasVerdict(Verdict::Ok), PART_NOT_FOUND));
    EXPECT_EQ(m_program.GetReference(Mode::Dataset), pDatasetReference);
}

TEST_F(CLiveModeTest, shouldSaveTheResultsBeforeAndAfterJudgingAgain)
{
    CaptureParts(DescribeNormalNuts());
    CaptureParts(DescribePartsOfEveryKind());

    const std::string sNotJudged = "NOT_JUDGED,NO_REFERENCE,0,,5,";
    EXPECT_EQ(ReadText(m_program.SaveResults().value()), MakeResultText(m_secondFolder, {sNotJudged, sNotJudged, sNotJudged}));

    ASSERT_TRUE(m_program.MakeReference(Mode::Live, REFERENCE_NAME, m_firstFolder).has_value());
    EXPECT_TRUE(m_program.Reinspect());

    EXPECT_EQ(ReadText(m_program.SaveResults().value()), MakeResultText(m_secondFolder, {"NG,,1,,5," + REFERENCE_NAME, "OK,,0,,5," + REFERENCE_NAME, "NOT_JUDGED,PART_NOT_FOUND,0,,5," + REFERENCE_NAME}));
}

// The limit of docs/inspection/spec.md, section 6.3.
TEST_F(CLiveModeTest, shouldNotNeedMoreMemoryForMoreImages)
{
    static constexpr size_t FEW = 100;
    static constexpr size_t MANY = 500;
    static constexpr int64_t LIMIT = 100'000'000;
    // The pixels of the images between the two take almost four times the limit.
    cv::Mat image(480, 640, CV_8UC3);
    cv::randu(image, 0, 256);

    // By the number of finished images. Looked at during the capture, because what holds images only until its end counts too.
    std::vector<int64_t> usedMemory;
    m_program.Capture(MANY + 1, [&image, &usedMemory](size_t) {
        usedMemory.push_back(GetUsedMemory());
        return image.clone();
    });

    EXPECT_LE(usedMemory.at(MANY) - usedMemory.at(FEW), LIMIT);
}
