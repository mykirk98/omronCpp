#include "ImageFiles.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <expected>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <limits>
#include <numeric>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <sys/stat.h>
#include <unistd.h>

#include "IImageFolder.h"
#include "IImageReader.h"
#include "NutImage.h"

using testing::ElementsAre;
using testing::Field;
using testing::IsEmpty;
using testing::Throws;
using testing::UnorderedElementsAre;

using Clock = std::chrono::steady_clock;
using Seconds = std::chrono::duration<double>;

/** @brief A PNG file of two pixels that are numbers of a color table: red 10, green 20, blue 30, which is transparent, and red 40, green 50, blue 60. */
static constexpr std::array<unsigned char, 99> COLOR_TABLE_PNG{
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x00, 0x00, 0x01, 0x08, 0x03, 0x00, 0x00, 0x00, 0xc3, 0xfc, 0x8f, 0xb8, 0x00, 0x00, 0x00, 0x06, 0x50, 0x4c, 0x54,
    0x45, 0x0a, 0x14, 0x1e, 0x28, 0x32, 0x3c, 0xd5, 0x1b, 0xb4, 0xe9, 0x00, 0x00, 0x00, 0x01, 0x74, 0x52, 0x4e, 0x53, 0x00,
    0x40, 0xe6, 0xd8, 0x66, 0x00, 0x00, 0x00, 0x0b, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0x60, 0x60, 0x04, 0x00, 0x00,
    0x04, 0x00, 0x02, 0xbf, 0x7a, 0x3f, 0x4a, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};

/**
 * @brief A TIFF file of two pixels: red 10, green 20, blue 30, which is transparent, and red 40, green 50, blue 60.
 * It says that the colors are not yet multiplied by the opacity.
 */
static constexpr std::array<unsigned char, 150> TRANSPARENT_TIFF{
    0x49, 0x49, 0x2a, 0x00, 0x08, 0x00, 0x00, 0x00, 0x0a, 0x00, 0x00, 0x01, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00,
    0x00, 0x00, 0x01, 0x01, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x01, 0x03, 0x00, 0x04, 0x00,
    0x00, 0x00, 0x86, 0x00, 0x00, 0x00, 0x03, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x06, 0x01,
    0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x11, 0x01, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0x8e, 0x00,
    0x00, 0x00, 0x15, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x16, 0x01, 0x04, 0x00, 0x01, 0x00,
    0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x17, 0x01, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x52, 0x01,
    0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x00, 0x08, 0x00, 0x08, 0x00,
    0x08, 0x00, 0x0a, 0x14, 0x1e, 0x00, 0x28, 0x32, 0x3c, 0xff};

/** @brief The part of a JPEG file that tells to turn the image clockwise by a quarter before it is shown. */
static constexpr std::array<unsigned char, 36> TURN_CLOCKWISE{
    0xff, 0xe1, 0x00, 0x22, 'E', 'x', 'i', 'f', 0x00, 0x00, 'M', 'M', 0x00, 0x2a, 0x00, 0x00, 0x00, 0x08,
    0x00, 0x01, 0x01, 0x12, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01, 0x00, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

/** @brief Make an image whose halves, left and right, differ in every channel. */
static cv::Mat MakeColorImage()
{
    cv::Mat image(16, 32, CV_8UC3, cv::Scalar(40, 90, 200));
    image.colRange(16, 32).setTo(cv::Scalar(180, 130, 20));
    return image;
}

/** @brief Make a gray image whose halves, left and right, differ. */
static cv::Mat MakeGrayImage()
{
    cv::Mat image(16, 32, CV_8UC1, cv::Scalar(40));
    image.colRange(16, 32).setTo(cv::Scalar(200));
    return image;
}

/** @brief Add the channel that makes the left half of an image fully transparent. */
static cv::Mat AddTransparency(const cv::Mat& image)
{
    cv::Mat opacity(image.size(), CV_8UC1, cv::Scalar(0));
    opacity.colRange(16, 32).setTo(cv::Scalar(255));

    std::vector<cv::Mat> channels;
    cv::split(image, channels);
    channels.push_back(opacity);
    cv::Mat transparent;
    cv::merge(channels, transparent);
    return transparent;
}

/** @brief Store the same image with 16 bits, whose brightest value is 65535 instead of 255. */
static cv::Mat WidenTo16Bits(const cv::Mat& image)
{
    cv::Mat wide;
    image.convertTo(wide, CV_16U, 257.0);
    return wide;
}

/** @brief Tell whether two images have the same size, the same channels and the same pixels. */
static bool AreSame(const cv::Mat& left, const cv::Mat& right)
{
    return left.type() == right.type() && left.size() == right.size() && cv::norm(left, right, cv::NORM_INF) == 0.0;
}

/** @brief Read the files again and again, and tell whether every image was the expected one. */
static bool ReadsExpectedImages(const IImageReader& reader, const std::vector<std::filesystem::path>& files, const std::vector<cv::Mat>& expected)
{
    for (int iRound = 0; iRound < 10; ++iRound)
    {
        for (std::size_t i = 0; i < files.size(); ++i)
        {
            const std::optional<cv::Mat> image = reader.Read(files[i]);
            if (!image || !AreSame(*image, expected[i]))
            {
                return false;
            }
        }
    }

    return true;
}

/** @brief Tell how much time the processor has spent on this thread, which does not grow while other work holds the thread up. */
static Seconds GetProcessorTime()
{
    timespec time{};
    EXPECT_EQ(clock_gettime(CLOCK_THREAD_CPUTIME_ID, &time), 0);
    return std::chrono::seconds{time.tv_sec} + std::chrono::nanoseconds{time.tv_nsec};
}

/** @brief Measure the processor time that a listing without a stop needs. */
static Seconds MeasureWholeListing(const IImageFolder& lister, const std::filesystem::path& folder)
{
    // The shortest of a few, because a busy computer also makes the processor slower.
    Seconds shortest = Seconds::max();
    for (int i = 0; i < 5; ++i)
    {
        const Seconds before = GetProcessorTime();
        EXPECT_TRUE(lister.ListFiles(folder, std::stop_token{}));
        shortest = std::min(shortest, GetProcessorTime() - before);
    }

    return shortest;
}

/** @brief What came of a stop during a listing. */
struct StopResult
{
    bool bStopped = false; ///< The listing told that it was stopped
    Seconds delay{0.0};    ///< Time from the start of the listing to the stop
    Seconds wait{0.0};     ///< Time from the stop to the end of the listing
    Seconds spent{0.0};    ///< Processor time of the listing, before and after the stop
};

/** @brief List a folder and request a stop once `delay` has passed. */
static StopResult StopListing(const IImageFolder& lister, const std::filesystem::path& folder, Seconds delay)
{
    std::stop_source stopSource;
    Clock::time_point stoppedAt;
    const Clock::time_point startedAt = Clock::now();
    std::jthread stopper{[&stopSource, &stoppedAt, startedAt, delay] {
        // Sleeping is not exact enough, because a whole listing takes only milliseconds.
        while (Clock::now() - startedAt < delay)
        {
            std::this_thread::yield();
        }

        stopSource.request_stop();
        stoppedAt = Clock::now();
    }};

    const Seconds before = GetProcessorTime();
    const std::expected<std::vector<std::filesystem::path>, ListFailure> files = lister.ListFiles(folder, stopSource.get_token());
    const Seconds spent = GetProcessorTime() - before;
    const Clock::time_point endedAt = Clock::now();
    stopper.join();

    return {.bStopped = !files && files.error() == ListFailure::Stopped, .delay = stoppedAt - startedAt, .wait = endedAt - stoppedAt, .spent = spent};
}

/** @brief Tell whether every stop early in a listing ends it within a second and without going through the rest. */
static bool EndsAtOnceAfterAStop(const IImageFolder& lister, const std::filesystem::path& folder)
{
    Seconds whole = MeasureWholeListing(lister, folder);
    const Clock::time_point giveUpAt = Clock::now() + std::chrono::seconds{60};
    int iEarlyStops = 0;
    while (iEarlyStops < 5 && Clock::now() < giveUpAt)
    {
        const StopResult result = StopListing(lister, folder, whole / 8.0);
        // The computer may have been slower before, and then a listing that went through the rest would look short.
        whole = std::min(whole, MeasureWholeListing(lister, folder));
        // A busy computer holds up many stops and listings, which tells nothing about the listing.
        if (result.delay > whole / 3.0 || result.wait > Seconds{1.0})
        {
            continue;
        }

        // Up to the stop, the processor cannot have spent more than the delay.
        if (!result.bStopped || result.spent > whole / 2.0)
        {
            return false;
        }

        ++iEarlyStops;
    }

    return iEarlyStops == 5;
}

/**
 * @brief Keeps this process out of a file or a folder while this object lives.
 */
class CLockedPath final
{
public:
    /**
     * @param path Full path of the file or the folder.
     */
    explicit CLockedPath(const std::filesystem::path& path)
        : m_path{path}
    {
        std::filesystem::permissions(m_path, std::filesystem::perms::none);
    }

    ~CLockedPath()
    {
        chmod(m_path.c_str(), S_IRWXU);
    }

    CLockedPath(const CLockedPath&) = delete;
    CLockedPath& operator=(const CLockedPath&) = delete;
    CLockedPath(CLockedPath&&) = delete;
    CLockedPath& operator=(CLockedPath&&) = delete;

private:
    std::filesystem::path m_path;
};

/**
 * @brief Leaves OpenCV too little memory for large images while this object lives.
 */
class CScarceMemory final : public cv::MatAllocator
{
public:
    /**
     * @param largestSize Number of bytes that an image may still have.
     */
    explicit CScarceMemory(std::size_t largestSize)
        : m_largestSize{largestSize}
    {
        cv::Mat::setDefaultAllocator(this);
    }

    ~CScarceMemory() override
    {
        cv::Mat::setDefaultAllocator(cv::Mat::getStdAllocator());
    }

    CScarceMemory(const CScarceMemory&) = delete;
    CScarceMemory& operator=(const CScarceMemory&) = delete;
    CScarceMemory(CScarceMemory&&) = delete;
    CScarceMemory& operator=(CScarceMemory&&) = delete;

    // OpenCV decides how many parameters there are.
    // NOLINTNEXTLINE(readability-function-size)
    cv::UMatData* allocate(int iDimensions, const int* pSizes, int iType, void* pData, std::size_t* pStep, cv::AccessFlag flags, cv::UMatUsageFlags usageFlags) const override
    {
        const std::size_t size = std::accumulate(pSizes, pSizes + iDimensions, static_cast<std::size_t>(CV_ELEM_SIZE(iType)), std::multiplies<>{});
        if (size > m_largestSize)
        {
            // As OpenCV itself does.
            throw cv::Exception{cv::Error::StsNoMem, "Failed to allocate", "allocate", __FILE__, __LINE__};
        }

        return cv::Mat::getStdAllocator()->allocate(iDimensions, pSizes, iType, pData, pStep, flags, usageFlags);
    }

    bool allocate(cv::UMatData* pData, cv::AccessFlag flags, cv::UMatUsageFlags usageFlags) const override
    {
        return cv::Mat::getStdAllocator()->allocate(pData, flags, usageFlags);
    }

    void deallocate(cv::UMatData* pData) const override
    {
        cv::Mat::getStdAllocator()->deallocate(pData);
    }

private:
    std::size_t m_largestSize;
};

class CImageFilesTest : public testing::Test
{
protected:
    void SetUp() override
    {
        // ctest runs tests at the same time, so each gets a folder of its own.
        std::string sFolder = std::filesystem::path{testing::TempDir()} / "vision-image-files-XXXXXX";
        ASSERT_NE(mkdtemp(sFolder.data()), nullptr);
        m_folder = sFolder;
    }

    void TearDown() override
    {
        std::filesystem::remove_all(m_folder);
    }

    /** @brief Write a file, whose name may start with folders, and return its full path. */
    [[nodiscard]] std::filesystem::path Write(const std::filesystem::path& name, const std::string& sBytes) const
    {
        const std::filesystem::path file = m_folder / name;
        std::filesystem::create_directories(file.parent_path());
        std::ofstream{file, std::ios::binary} << sBytes;
        return file;
    }

    /** @brief Write an image in the format of the extension and return its full path. */
    [[nodiscard]] std::filesystem::path WriteImage(const std::string& sName, const cv::Mat& image) const
    {
        const std::filesystem::path file = m_folder / sName;
        // JPEG would otherwise mix the colors where the halves of an image meet.
        const std::vector<int> jpegSettings{cv::IMWRITE_JPEG_SAMPLING_FACTOR, cv::IMWRITE_JPEG_SAMPLING_FACTOR_444};
        EXPECT_TRUE(cv::imwrite(file.string(), image, file.extension() == ".jpg" ? jpegSettings : std::vector<int>{}));
        return file;
    }

    /** @brief Expect a file to hold an image with these channels, where no value differs by more than `maxDifference`. */
    void ExpectImage(const std::filesystem::path& file, const cv::Mat& expected, double maxDifference = 0.0) const
    {
        SCOPED_TRACE(file.filename());
        const std::optional<cv::Mat> image = m_files.Read(file);
        ASSERT_TRUE(image);
        ASSERT_EQ(image->type(), expected.type());
        ASSERT_EQ(image->size(), expected.size());
        EXPECT_LE(cv::norm(*image, expected, cv::NORM_INF), maxDifference);
    }

    /** @brief Make empty files. */
    void Touch(const std::vector<std::filesystem::path>& names) const
    {
        for (const std::filesystem::path& name : names)
        {
            static_cast<void>(Write(name, ""));
        }
    }

    /** @brief List a folder without a stop. */
    [[nodiscard]] std::expected<std::vector<std::filesystem::path>, ListFailure> List(const std::filesystem::path& folder) const
    {
        return m_files.ListFiles(folder, std::stop_token{});
    }

    std::filesystem::path m_folder;
    CImageFiles m_files;
};

TEST_F(CImageFilesTest, shouldReadColorImages)
{
    for (const std::string sName : {"000.png", "000.bmp", "000.tif", "금속 너트.png"})
    {
        ExpectImage(WriteImage(sName, MakeColorImage()), MakeColorImage());
    }

    ExpectImage(WriteImage("000.jpg", MakeColorImage()), MakeColorImage(), 3.0);
}

TEST_F(CImageFilesTest, shouldReadGrayImagesWithOneChannel)
{
    for (const std::string sName : {"000.png", "000.bmp", "000.tif"})
    {
        ExpectImage(WriteImage(sName, MakeGrayImage()), MakeGrayImage());
    }

    ExpectImage(WriteImage("000.jpg", MakeGrayImage()), MakeGrayImage(), 3.0);
}

TEST_F(CImageFilesTest, shouldTurn16BitsInto8)
{
    for (const std::string sName : {"000.png", "000.tif"})
    {
        ExpectImage(WriteImage(sName, WidenTo16Bits(MakeColorImage())), MakeColorImage());
        ExpectImage(WriteImage(sName, WidenTo16Bits(MakeGrayImage())), MakeGrayImage());
    }
}

TEST_F(CImageFilesTest, shouldKeepTheColorsBelowTransparency)
{
    for (const std::string sName : {"000.png", "000.bmp", "000.tif"})
    {
        ExpectImage(WriteImage(sName, AddTransparency(MakeColorImage())), MakeColorImage());
    }

    for (const std::string sName : {"000.png", "000.tif"})
    {
        ExpectImage(WriteImage(sName, WidenTo16Bits(AddTransparency(MakeColorImage()))), MakeColorImage());
    }
}

TEST_F(CImageFilesTest, shouldReadTransparentPixelsOfSomeTiffFilesAsBlack)
{
    cv::Mat expected(1, 2, CV_8UC3, cv::Scalar(0, 0, 0));
    expected.col(1).setTo(cv::Scalar(60, 50, 40));

    ExpectImage(Write("000.tif", std::string{TRANSPARENT_TIFF.begin(), TRANSPARENT_TIFF.end()}), expected);
}

TEST_F(CImageFilesTest, shouldReadTheColorsOfAColorTable)
{
    cv::Mat expected(1, 2, CV_8UC3, cv::Scalar(30, 20, 10));
    expected.col(1).setTo(cv::Scalar(60, 50, 40));

    ExpectImage(Write("000.png", std::string{COLOR_TABLE_PNG.begin(), COLOR_TABLE_PNG.end()}), expected);
}

TEST_F(CImageFilesTest, shouldTurnAnImageAsItsFileTells)
{
    std::vector<unsigned char> bytes;
    ASSERT_TRUE(cv::imencode(".jpg", MakeGrayImage(), bytes));
    bytes.insert(bytes.begin() + 2, TURN_CLOCKWISE.begin(), TURN_CLOCKWISE.end()); // After the mark that starts the file.
    cv::Mat expected(32, 16, CV_8UC1, cv::Scalar(40));
    expected.rowRange(16, 32).setTo(cv::Scalar(200));

    ExpectImage(Write("000.jpg", std::string{bytes.begin(), bytes.end()}), expected, 3.0);
}

TEST_F(CImageFilesTest, shouldNotReadAFileThatLacksItsEnd)
{
    for (const std::string sName : {"000.png", "000.jpg", "000.bmp", "000.tif"})
    {
        const std::filesystem::path file = WriteImage(sName, DrawNutImage(NutImage{}));
        ASSERT_TRUE(m_files.Read(file)) << sName;

        for (const std::uintmax_t size : {std::filesystem::file_size(file) - 1, std::filesystem::file_size(file) / 2})
        {
            std::filesystem::resize_file(file, size);

            EXPECT_FALSE(m_files.Read(file)) << sName << " of " << size << " bytes";
        }
    }
}

TEST_F(CImageFilesTest, shouldNotReadWhatIsNotAnImage)
{
    EXPECT_FALSE(m_files.Read(Write("text.png", "This is not an image.")));
    EXPECT_FALSE(m_files.Read(Write("empty.png", "")));
    EXPECT_FALSE(m_files.Read(m_folder));
    EXPECT_FALSE(m_files.Read(m_folder / "missing.png"));
}

TEST_F(CImageFilesTest, shouldNotReadAFileThatCannotBeOpened)
{
    const std::filesystem::path file = WriteImage("000.bmp", MakeColorImage());
    ASSERT_TRUE(m_files.Read(file));

    const CLockedPath locked{file};

    EXPECT_FALSE(m_files.Read(file));
}

TEST_F(CImageFilesTest, shouldNotReadAnImageThatClaimsToBeHuge)
{
    std::vector<unsigned char> bytes;
    ASSERT_TRUE(cv::imencode(".bmp", MakeColorImage(), bytes));
    // The width and the height, with the lowest byte first.
    for (const std::size_t position : {18U, 22U})
    {
        bytes[position + 2] = 0x0f;
    }

    EXPECT_FALSE(m_files.Read(Write("000.bmp", std::string{bytes.begin(), bytes.end()})));
}

TEST_F(CImageFilesTest, shouldNotReadAFileOfMoreBytesThanOpenCvCounts)
{
    // The added bytes take no space on the disk, and a PNG file may have some after its end.
    const std::filesystem::path file = WriteImage("000.png", MakeColorImage());
    std::filesystem::resize_file(file, 10'000);
    ExpectImage(file, MakeColorImage());

    // The second is the size from before once it is cut to 32 bits.
    for (const std::uintmax_t size : {std::uintmax_t{std::numeric_limits<int>::max()} + 1, (std::uintmax_t{1} << 32U) + 10'000})
    {
        std::filesystem::resize_file(file, size);

        EXPECT_FALSE(m_files.Read(file)) << size << " bytes";
    }
}

TEST_F(CImageFilesTest, shouldNotCallAFileUnreadableWhenMemoryRunsOut)
{
    // The image takes more bytes than its file, so the second size is enough for the file alone.
    const std::filesystem::path file = WriteImage("000.png", MakeColorImage());
    const std::size_t imageSize = MakeColorImage().total() * MakeColorImage().elemSize();
    ASSERT_LT(std::filesystem::file_size(file), imageSize);

    for (const std::size_t largestSize : {std::size_t{0}, imageSize - 1})
    {
        const CScarceMemory memory{largestSize};
        const auto read = [this, &file] { static_cast<void>(m_files.Read(file)); };

        EXPECT_THAT(read, Throws<cv::Exception>(Field(&cv::Exception::code, cv::Error::StsNoMem))) << largestSize << " bytes";
    }

    ExpectImage(file, MakeColorImage());
}

TEST_F(CImageFilesTest, shouldReadTheSameOnSeveralThreadsAtOnce)
{
    const cv::Mat image = DrawNutImage(NutImage{});
    const std::vector<std::filesystem::path> files{WriteImage("000.png", image), WriteImage("000.jpg", image), WriteImage("000.bmp", image), WriteImage("000.tif", image)};
    std::vector<cv::Mat> expected;
    for (const std::filesystem::path& file : files)
    {
        expected.push_back(m_files.Read(file).value());
    }

    std::vector<std::future<bool>> readers;
    for (int i = 0; i < 8; ++i)
    {
        readers.push_back(std::async(std::launch::async, [this, &files, &expected] { return ReadsExpectedImages(m_files, files, expected); }));
    }

    for (std::future<bool>& reader : readers)
    {
        EXPECT_TRUE(reader.get());
    }
}

TEST_F(CImageFilesTest, shouldListTheFilesOfEveryFolderBelow)
{
    Touch({"000.png", "good/001.png", "good/deeper/002.JPG", "휘어짐/003.png", "notes.txt", "README"});
    std::filesystem::create_directory(m_folder / "empty");

    EXPECT_THAT(List(m_folder).value(), UnorderedElementsAre("000.png", "good/001.png", "good/deeper/002.JPG", "휘어짐/003.png", "notes.txt", "README"));
    EXPECT_THAT(List(m_folder / "good" / "").value(), UnorderedElementsAre("001.png", "deeper/002.JPG"));
    EXPECT_THAT(List(m_folder / "empty").value(), IsEmpty());
}

TEST_F(CImageFilesTest, shouldLeaveOutNamesThatStartWithADot)
{
    Touch({".000.png", "001.new.png", "good/.002.png", "good/.trash/003.png", ".git/deeper/004.png", "v1.5/005.png"});

    EXPECT_THAT(List(m_folder).value(), UnorderedElementsAre("001.new.png", "v1.5/005.png"));
}

TEST_F(CImageFilesTest, shouldListASelectedFolderWhoseNameStartsWithADot)
{
    Touch({".images/000.png"});

    EXPECT_THAT(List(m_folder / ".images").value(), ElementsAre("000.png"));
}

TEST_F(CImageFilesTest, shouldFollowLinksToFilesButNotToFolders)
{
    Touch({"images/000.png", "elsewhere/001.png"});
    std::filesystem::create_symlink(m_folder / "elsewhere" / "001.png", m_folder / "images" / "linked.png");
    std::filesystem::create_symlink(m_folder / "missing.png", m_folder / "images" / "broken.png");
    std::filesystem::create_directory_symlink(m_folder / "elsewhere", m_folder / "images" / "folder");
    std::filesystem::create_directory_symlink(m_folder / "images", m_folder / "images" / "loop");
    std::filesystem::create_directory_symlink(m_folder / "images", m_folder / "selected");

    EXPECT_THAT(List(m_folder / "images").value(), UnorderedElementsAre("000.png", "linked.png"));
    EXPECT_THAT(List(m_folder / "selected").value(), UnorderedElementsAre("000.png", "linked.png"));
}

TEST_F(CImageFilesTest, shouldLeaveOutAPipe)
{
    // Whoever reads a pipe waits until somebody writes.
    Touch({"000.png"});
    ASSERT_EQ(mkfifo((m_folder / "pipe.png").c_str(), S_IRWXU), 0);

    EXPECT_THAT(List(m_folder).value(), ElementsAre("000.png"));
}

TEST_F(CImageFilesTest, shouldListTheRestWhenAFolderBelowCannotBeRead)
{
    Touch({"000.png", "a/001.png", "locked/002.png", "z/003.png"});
    const CLockedPath locked{m_folder / "locked"};

    EXPECT_THAT(List(m_folder).value(), UnorderedElementsAre("000.png", "a/001.png", "z/003.png"));
}

TEST_F(CImageFilesTest, shouldTellThatTheFolderCannotBeRead)
{
    Touch({"000.png", "locked/001.png"});
    const CLockedPath locked{m_folder / "locked"};

    for (const std::filesystem::path& folder : {m_folder / "missing", m_folder / "locked", m_folder / "000.png", std::filesystem::path{}})
    {
        const std::expected<std::vector<std::filesystem::path>, ListFailure> files = List(folder);

        ASSERT_FALSE(files) << folder;
        EXPECT_EQ(files.error(), ListFailure::Unreadable) << folder;
    }
}

TEST_F(CImageFilesTest, shouldNotOpenTheFolderAfterAStop)
{
    std::stop_source stopSource;
    stopSource.request_stop();

    for (const std::filesystem::path& folder : {m_folder, m_folder / "missing"})
    {
        const std::expected<std::vector<std::filesystem::path>, ListFailure> files = m_files.ListFiles(folder, stopSource.get_token());

        ASSERT_FALSE(files) << folder;
        EXPECT_EQ(files.error(), ListFailure::Stopped) << folder;
    }
}

TEST_F(CImageFilesTest, shouldStopWithinASecondAmongManyFiles)
{
    // Links to a file, because following each one makes the listing long enough to hit its middle on a busy computer.
    Touch({"000.png"});
    std::filesystem::create_directory(m_folder / "images");
    for (int i = 0; i < 5'000; ++i)
    {
        std::filesystem::create_symlink(m_folder / "000.png", m_folder / "images" / (std::to_string(i) + ".png"));
    }

    EXPECT_TRUE(EndsAtOnceAfterAStop(m_files, m_folder / "images"));
}

TEST_F(CImageFilesTest, shouldStopWithinASecondAmongManyFolders)
{
    for (int i = 0; i < 1'000; ++i)
    {
        std::filesystem::create_directory(m_folder / std::to_string(i));
    }

    EXPECT_TRUE(EndsAtOnceAfterAStop(m_files, m_folder));
}
