#include "CaptureStore.h"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <fstream>
#include <string>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>
#include <unistd.h>

#include "FullDisk.h"
#include "ImageFiles.h"
#include "LocalTime.h"
#include "MapCompare.h"
#include "StorageFailure.h"
#include "TempFolder.h"

using testing::ElementsAre;
using testing::IsEmpty;
using testing::StartsWith;
using testing::UnorderedElementsAre;

static constexpr LocalTime STARTED_AT{.iYear = 2026, .iMonth = 12, .iDay = 27, .iHour = 13, .iMinute = 3, .iSecond = 26, .iUtcOffsetMinutes = 540};

/** @brief Make an image of which no two parts look the same. */
static cv::Mat MakeImage(cv::Size size, int iType)
{
    cv::Mat image{size, iType};
    cv::randu(image, 0, 256);
    return image;
}

/** @brief Compare with what the disk of a folder says itself, which other programs change all the time. */
static void ExpectAvailableBytesOf(const std::filesystem::path& folder, const CCaptureStore& store)
{
    // Far more than changes between two looks, and far less than how much disks differ.
    static constexpr double TOLERANCE = 1e9;

    EXPECT_NEAR(static_cast<double>(store.GetAvailableBytes()), static_cast<double>(std::filesystem::space(folder).available), TOLERANCE) << folder;
}

class CCaptureStoreTest : public testing::Test
{
protected:
    const CTempFolder m_tempFolder;
    const std::filesystem::path m_folder = m_tempFolder.GetPath();
    const std::filesystem::path m_captures = m_folder / "Pictures" / "SentechExperiments";
    CCaptureStore m_store{m_captures};
};

TEST_F(CCaptureStoreTest, shouldSaveTheImagesInTheFolderOfTheirCapture)
{
    const std::filesystem::path folder = m_store.CreateFolder(STARTED_AT, "12MP_2").value();
    EXPECT_EQ(folder, m_captures / "2026-12-27_13-03-26" / "12MP_2");
    EXPECT_THAT(ListNames(folder), IsEmpty());

    EXPECT_EQ(m_store.Save(folder, "SERIAL1", 1, MakeImage({5, 3}, CV_8UC1)).value(), folder / "SERIAL1-1.bmp");
    EXPECT_EQ(m_store.Save(folder, "SERIAL1", 12, MakeImage({5, 3}, CV_8UC3)).value(), folder / "SERIAL1-12.bmp");

    EXPECT_THAT(ListNames(folder), UnorderedElementsAre("SERIAL1-1.bmp", "SERIAL1-12.bmp"));
    EXPECT_THAT(ReadText(folder / "SERIAL1-1.bmp"), StartsWith("BM"));
}

TEST_F(CCaptureStoreTest, shouldNameTheFolderOfACameraThatIsNotInTheTableAfterItsModel)
{
    EXPECT_EQ(m_store.CreateFolder(STARTED_AT, "MODEL-12 (SERIAL1)").value(), m_captures / "2026-12-27_13-03-26" / "MODEL-12 (SERIAL1)");

    EXPECT_THAT(ListNames(m_captures / "2026-12-27_13-03-26"), ElementsAre("MODEL-12 (SERIAL1)"));
}

TEST_F(CCaptureStoreTest, shouldNumberTheTimeInsteadOfUsingAFolderThatExists)
{
    const std::filesystem::path first = m_captures / "2026-12-27_13-03-26" / "12MP_2";
    std::filesystem::create_directories(first);
    std::ofstream{first / "SERIAL1-1.bmp"} << "the first";

    const std::filesystem::path second = m_store.CreateFolder(STARTED_AT, "12MP_2").value();
    EXPECT_EQ(second, m_captures / "2026-12-27_13-03-26-2" / "12MP_2");
    EXPECT_TRUE(m_store.Save(second, "SERIAL1", 1, MakeImage({5, 3}, CV_8UC1)));
    // The folder of a time belongs to one capture, so another camera does not go into it either.
    EXPECT_EQ(m_store.CreateFolder(STARTED_AT, "12MP_3").value(), m_captures / "2026-12-27_13-03-26-3" / "12MP_3");

    EXPECT_EQ(ReadText(first / "SERIAL1-1.bmp"), "the first");
    EXPECT_THAT(ListNames(first), ElementsAre("SERIAL1-1.bmp"));
    EXPECT_THAT(ListNames(m_captures / "2026-12-27_13-03-26"), ElementsAre("12MP_2"));
}

TEST_F(CCaptureStoreTest, shouldTellThatTheStoragePlaceCannotBeCreated)
{
    std::ofstream{m_folder / "Pictures"} << "a file";

    const std::expected<std::filesystem::path, StorageFailure> created = m_store.CreateFolder(STARTED_AT, "12MP_2");

    ASSERT_FALSE(created.has_value());
    EXPECT_EQ(created.error().folder, m_captures);
    EXPECT_THAT(created.error().sCause, StartsWith("cannot create " + m_captures.string() + ": "));
}

TEST_F(CCaptureStoreTest, shouldTellThatNoFolderCanBeCreatedInTheStoragePlace)
{
    if (geteuid() == 0)
    {
        GTEST_SKIP() << "No folder is write-protected for the administrator.";
    }
    std::filesystem::create_directories(m_captures);
    std::filesystem::permissions(m_captures, std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);

    const std::expected<std::filesystem::path, StorageFailure> created = m_store.CreateFolder(STARTED_AT, "12MP_2");

    std::filesystem::permissions(m_captures, std::filesystem::perms::owner_all);
    ASSERT_FALSE(created.has_value());
    EXPECT_EQ(created.error().folder, m_captures);
    EXPECT_EQ(created.error().sCause, "cannot create " + (m_captures / "2026-12-27_13-03-26").string() + ": Permission denied");
}

TEST_F(CCaptureStoreTest, shouldTellThatTheFolderOfTheCameraCannotBeCreated)
{
    // Longer than a name can be, which only the folder of the camera meets.
    const std::string sCameraName(300, 'a');

    const std::expected<std::filesystem::path, StorageFailure> created = m_store.CreateFolder(STARTED_AT, sCameraName);

    ASSERT_FALSE(created.has_value());
    EXPECT_EQ(created.error().folder, m_captures);
    EXPECT_EQ(created.error().sCause, "cannot create " + (m_captures / "2026-12-27_13-03-26" / sCameraName).string() + ": File name too long");
}

TEST_F(CCaptureStoreTest, shouldReadTheSamePixelsAsWereSaved)
{
    const std::filesystem::path folder = m_store.CreateFolder(STARTED_AT, "12MP_2").value();
    size_t number = 0;

    // A row in the file has a multiple of 4 bytes, so the widths differ in how much is added to it.
    for (const int iType : {CV_8UC1, CV_8UC3})
    {
        for (const int iWidth : {4, 5, 6, 7})
        {
            const cv::Mat image = MakeImage({iWidth, 3}, iType);

            const std::expected<std::filesystem::path, StorageFailure> file = m_store.Save(folder, "SERIAL1", ++number, image);

            ASSERT_TRUE(file.has_value()) << file.error().sCause;
            EXPECT_TRUE(AreSame(CImageFiles{}.Read(*file).value(), image)) << image.channels() << " channels, width " << iWidth;
        }
    }
}

TEST_F(CCaptureStoreTest, shouldLeaveOnlyTheImagesBeforeWhenTheDiskGetsFull)
{
    const std::filesystem::path folder = m_store.CreateFolder(STARTED_AT, "12MP_2").value();

    // OpenCV writes a large image in several parts, and notices only for the last one, which is all of a small image, that it did not fit.
    for (const cv::Size size : {cv::Size{5, 3}, cv::Size{2000, 1000}})
    {
        for (const int iType : {CV_8UC1, CV_8UC3})
        {
            const cv::Mat image = MakeImage(size, iType);
            const std::filesystem::path first = m_store.Save(folder, "SERIAL1", 1, image).value();
            const size_t fileSize = std::filesystem::file_size(first);

            for (const size_t room : {size_t{0}, size_t{10}, fileSize / 2, fileSize - 1})
            {
                std::expected<std::filesystem::path, StorageFailure> saved;
                {
                    const CFullDisk fullDisk{room};
                    saved = m_store.Save(folder, "SERIAL1", 2, image);
                }

                ASSERT_FALSE(saved.has_value()) << room << " of " << fileSize;
                EXPECT_EQ(saved.error().folder, folder);
                EXPECT_EQ(saved.error().sCause, "cannot write " + (folder / "SERIAL1-2.bmp").string() + ": not everything was written: File too large");
                EXPECT_THAT(ListNames(folder), ElementsAre("SERIAL1-1.bmp"));
            }

            const CFullDisk justEnough{fileSize};
            EXPECT_TRUE(m_store.Save(folder, "SERIAL1", 1, image));
        }
    }
}

TEST_F(CCaptureStoreTest, shouldTellThatTheFolderIsWriteProtected)
{
    if (geteuid() == 0)
    {
        GTEST_SKIP() << "No folder is write-protected for the administrator.";
    }
    const std::filesystem::path folder = m_store.CreateFolder(STARTED_AT, "12MP_2").value();
    std::filesystem::permissions(folder, std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);

    const std::expected<std::filesystem::path, StorageFailure> saved = m_store.Save(folder, "SERIAL1", 1, MakeImage({5, 3}, CV_8UC1));

    std::filesystem::permissions(folder, std::filesystem::perms::owner_all);
    ASSERT_FALSE(saved.has_value());
    EXPECT_EQ(saved.error().folder, folder);
    EXPECT_EQ(saved.error().sCause, "cannot write " + (folder / "SERIAL1-1.bmp").string() + ": cannot open the temporary file: Permission denied");
    EXPECT_THAT(ListNames(folder), IsEmpty());
}

TEST_F(CCaptureStoreTest, shouldTellHowMuchTheDiskOfTheStoragePlaceCanTake)
{
    std::filesystem::create_directories(m_captures);

    ExpectAvailableBytesOf(m_captures, m_store);
    // This folder is a disk of its own, so the answer does not come from the disk of the computer.
    ExpectAvailableBytesOf("/dev", CCaptureStore{"/dev"});
}

TEST_F(CCaptureStoreTest, shouldLookAtTheNearestFolderAboveAStoragePlaceThatDoesNotExist)
{
    ExpectAvailableBytesOf(m_folder, m_store);
    ExpectAvailableBytesOf("/dev", CCaptureStore{"/dev/Pictures/SentechExperiments"});

    EXPECT_THAT(ListNames(m_folder), IsEmpty());
}

TEST_F(CCaptureStoreTest, shouldTellThatNothingCanBeWrittenWhenTheDiskIsNotKnown)
{
    // A link to itself can be neither opened nor called missing.
    std::filesystem::create_symlink(m_folder / "Pictures", m_folder / "Pictures");

    EXPECT_EQ(m_store.GetAvailableBytes(), 0);
}
