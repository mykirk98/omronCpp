#include "ReferenceFiles.h"

#include <algorithm>
#include <array>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <numeric>
#include <optional>
#include <ostream>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>
#include <sys/resource.h>
#include <unistd.h>

#include "LocalTime.h"
#include "Mode.h"
#include "Reference.h"
#include "SampleReference.h"

using testing::ElementsAre;
using testing::Field;
using testing::HasSubstr;
using testing::StartsWith;
using testing::Throws;
using testing::UnorderedElementsAre;

static bool HaveSameBytes(const cv::Mat& map, const cv::Mat& other)
{
    return map.size() == other.size() && map.type() == other.type() &&
           std::ranges::equal(std::span{map.datastart, map.dataend}, std::span{other.datastart, other.dataend});
}

/** @brief Compare every value of two references, the maps bit by bit. */
static void ExpectSame(const ReferenceData& data, const ReferenceData& expected)
{
    // A new value in `ReferenceData` breaks the build here until it is compared too.
    const auto& [sName, createdAt, iImageCount, iImageWidth, iImageHeight, iLevel, scale, iSymmetry, solid, open, mean, spread, limits, otherShapes] = expected;
    EXPECT_EQ(data.sName, sName);
    EXPECT_EQ(data.createdAt, createdAt);
    EXPECT_EQ(data.iImageCount, iImageCount);
    EXPECT_EQ(data.iImageWidth, iImageWidth);
    EXPECT_EQ(data.iImageHeight, iImageHeight);
    EXPECT_EQ(data.iLevel, iLevel);
    EXPECT_EQ(data.scale, scale);
    EXPECT_EQ(data.iSymmetry, iSymmetry);
    EXPECT_TRUE(HaveSameBytes(data.solid, solid));
    EXPECT_TRUE(HaveSameBytes(data.open, open));
    EXPECT_TRUE(HaveSameBytes(data.mean, mean));
    EXPECT_TRUE(HaveSameBytes(data.spread, spread));
    EXPECT_EQ(data.limits, limits);
    EXPECT_TRUE(std::ranges::equal(data.otherShapes, otherShapes, HaveSameBytes));
}

/** @brief Make a map in which every cell has a value of its own. */
static cv::Mat MakeRandomMap(int iType, double lowest, double highest, int iSeed)
{
    cv::RNG random{static_cast<uint64>(iSeed)};
    cv::Mat map(MAP_SIZE, MAP_SIZE, iType);
    random.fill(map, cv::RNG::UNIFORM, cv::Scalar::all(lowest), cv::Scalar::all(highest));
    return map;
}

/** @brief Make valid values that are easily lost: those that a decimal number cannot give exactly, and the smallest and the greatest. */
static ReferenceData MakeDifficultData()
{
    ReferenceData data = MakeSampleReferenceData("difficult");
    data.iImageWidth = 4096;
    data.iImageHeight = 3000;
    data.scale = 1.0 / 3.0;
    data.solid = MakeRandomMap(CV_8UC1, 0.0, 256.0, 1);
    data.open = MakeRandomMap(CV_8UC1, 0.0, 256.0, 2);
    data.mean = MakeRandomMap(CV_32FC3, -90.0, 90.0, 3);
    data.mean.at<cv::Vec3f>(0, 0) = {std::numeric_limits<float>::max(), std::numeric_limits<float>::lowest(), std::numeric_limits<float>::denorm_min()};
    data.mean.at<cv::Vec3f>(0, 1) = {-0.0F, 0.1F, 16777217.0F};
    data.spread = MakeRandomMap(CV_32FC3, 0.0, 9.0, 4);
    data.limits = {std::numeric_limits<double>::denorm_min(), 123456789012.0, std::numeric_limits<double>::max()};
    data.otherShapes = {MakeRandomMap(CV_32FC1, 0.0, 100.0, 5), MakeRandomMap(CV_32FC1, 0.0, 100.0, 6)};
    return data;
}

static CReference MakeReference(const ReferenceData& data)
{
    return CReference::Create(data).value();
}

using WriteValue = std::function<void(cv::FileStorage& file, const std::string& sName)>;

template <typename Value>
static WriteValue Put(const Value& value)
{
    return [value](cv::FileStorage& file, const std::string& sName) { file << sName << value; };
}

template <typename Value>
static WriteValue PutList(const std::vector<Value>& values)
{
    return [values](cv::FileStorage& file, const std::string& sName) {
        file << sName << "[";
        for (const Value& value : values)
        {
            file << value;
        }
        file << "]";
    };
}

struct FileValue
{
    std::string sName;  ///< Name of the value in the file
    WriteValue fnWrite; ///< Writes the value under its name
};

/** @brief Write a file as docs/inspection/data-model.md, section 3, describes it, in the order of its table, with another value in place of the one of the same name. */
static void WriteValues(const std::filesystem::path& path, const ReferenceData& data, const FileValue& other = {})
{
    const std::vector<FileValue> values{{"format", Put(1)},
                                        {"name", Put(data.sName)},
                                        {"created_at", Put<std::string>("2026-12-27T12:40:05+09:00")}, // That of the sample
                                        {"image_count", Put(data.iImageCount)},
                                        {"image_width", Put(data.iImageWidth)},
                                        {"image_height", Put(data.iImageHeight)},
                                        {"level", Put(data.iLevel)},
                                        {"scale", Put(data.scale)},
                                        {"symmetry", Put(data.iSymmetry)},
                                        {"solid", Put(data.solid)},
                                        {"open", Put(data.open)},
                                        {"mean", Put(data.mean)},
                                        {"spread", Put(data.spread)},
                                        {"limits", PutList<double>({data.limits.begin(), data.limits.end()})},
                                        {"other_shapes", PutList(data.otherShapes)}};
    std::filesystem::create_directories(path.parent_path());
    cv::FileStorage file{path.string(), cv::FileStorage::WRITE | cv::FileStorage::BASE64};
    for (const FileValue& value : values)
    {
        (value.sName == other.sName ? other : value).fnWrite(file, value.sName);
    }
}

static std::string ReadBytes(const std::filesystem::path& file)
{
    std::ifstream stream{file, std::ios::binary};
    return std::string(std::istreambuf_iterator<char>{stream}, std::istreambuf_iterator<char>{});
}

static std::vector<std::string> ListNames(const std::filesystem::path& folder)
{
    std::vector<std::string> names;
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator{folder})
    {
        names.push_back(entry.path().filename().string());
    }

    return names;
}

// Other tests in the same program have classes of the same names.
namespace
{
/**
 * @brief Lets this process write only so many bytes to a file while this object lives, as if the disk were full.
 */
class CFullDisk final
{
public:
    /**
     * @param room Bytes that a file can still take.
     */
    explicit CFullDisk(size_t room)
        : m_fnOldHandler{std::signal(SIGXFSZ, SIG_IGN)} // The signal would end the process before the write could fail.
    {
        getrlimit(RLIMIT_FSIZE, &m_oldLimit);
        rlimit limit = m_oldLimit;
        limit.rlim_cur = room;
        setrlimit(RLIMIT_FSIZE, &limit);
    }

    ~CFullDisk()
    {
        setrlimit(RLIMIT_FSIZE, &m_oldLimit);
        std::signal(SIGXFSZ, m_fnOldHandler);
    }

    CFullDisk(const CFullDisk&) = delete;
    CFullDisk& operator=(const CFullDisk&) = delete;
    CFullDisk(CFullDisk&&) = delete;
    CFullDisk& operator=(CFullDisk&&) = delete;

private:
    void (*m_fnOldHandler)(int);
    rlimit m_oldLimit{};
};

/**
 * @brief Leaves OpenCV too little memory for large maps while this object lives.
 */
class CScarceMemory final : public cv::MatAllocator
{
public:
    /**
     * @param largestSize Number of bytes that a map may still have.
     */
    explicit CScarceMemory(size_t largestSize)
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
    cv::UMatData* allocate(int iDimensions, const int* pSizes, int iType, void* pData, size_t* pStep, cv::AccessFlag flags, cv::UMatUsageFlags usageFlags) const override
    {
        const size_t size = std::accumulate(pSizes, pSizes + iDimensions, static_cast<size_t>(CV_ELEM_SIZE(iType)), std::multiplies<>{});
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
    size_t m_largestSize;
};
} // namespace

class CReferenceFilesTest : public testing::Test
{
protected:
    void SetUp() override
    {
        // ctest runs tests at the same time, so each gets a folder of its own.
        std::string sFolder = std::filesystem::path{testing::TempDir()} / "vision-reference-files-XXXXXX";
        ASSERT_NE(mkdtemp(sFolder.data()), nullptr);
        m_folder = sFolder;
        m_programFolder = m_folder / "VisionInspector";
        m_references = m_programFolder / "references";
        m_file = m_references / "dataset.yml.gz";
    }

    void TearDown() override
    {
        std::filesystem::remove_all(m_folder);
    }

    /** @brief Load like the next start of the program, which knows nothing but the files. */
    [[nodiscard]] std::expected<std::optional<CReference>, std::string> Load(Mode mode = Mode::Dataset) const
    {
        return CReferenceFiles{m_programFolder}.Load(mode);
    }

    [[nodiscard]] std::expected<void, std::string> Save(const CReference& reference, Mode mode = Mode::Dataset) const
    {
        return CReferenceFiles{m_programFolder}.Save(mode, reference);
    }

    /** @brief Load the name of the reference, or tell why there is none. */
    [[nodiscard]] std::string LoadName(Mode mode = Mode::Dataset) const
    {
        return Load(mode)
            .transform([](const std::optional<CReference>& reference) { return reference ? reference->GetData().sName : "no reference"; })
            .value_or("unreadable");
    }

    /** @brief Save values and expect to load the same. */
    void ExpectToLoadWhatIsSaved(const ReferenceData& data) const
    {
        ASSERT_EQ(Save(MakeReference(data)).error_or("saved"), "saved");
        const std::expected<std::optional<CReference>, std::string> loaded = Load();
        ASSERT_EQ(loaded.error_or("loaded"), "loaded");
        ASSERT_TRUE(loaded->has_value());
        ExpectSame((*loaded)->GetData(), data);
    }

    /** @brief Expect that the file cannot be read, for a cause with this part, and that it stays as it is. */
    void ExpectUnreadable(const std::string& sCause) const
    {
        const std::string sBytes = ReadBytes(m_file);
        const std::expected<std::optional<CReference>, std::string> loaded = Load();
        ASSERT_FALSE(loaded.has_value());
        EXPECT_THAT(loaded.error(), StartsWith("cannot read " + m_file.string() + ": "));
        EXPECT_THAT(loaded.error(), HasSubstr(sCause));
        EXPECT_TRUE(ReadBytes(m_file) == sBytes);
        EXPECT_THAT(ListNames(m_references), ElementsAre("dataset.yml.gz"));
    }

    /** @brief Make the file as a damaged disk, another program or another version could have left it. */
    void WriteFile(const std::string& sBytes) const
    {
        std::filesystem::create_directories(m_references);
        std::ofstream{m_file, std::ios::binary} << sBytes;
    }

    std::filesystem::path m_folder;
    std::filesystem::path m_programFolder;
    std::filesystem::path m_references;
    std::filesystem::path m_file;
};

TEST_F(CReferenceFilesTest, shouldHaveNoReferenceBeforeTheFirstSave)
{
    for (const Mode mode : {Mode::Dataset, Mode::Live})
    {
        const std::expected<std::optional<CReference>, std::string> loaded = Load(mode);
        ASSERT_TRUE(loaded.has_value());
        EXPECT_FALSE(loaded->has_value());
    }
}

TEST_F(CReferenceFilesTest, shouldLoadEveryValueExactlyAsItWasSaved)
{
    ExpectToLoadWhatIsSaved(MakeDifficultData());
}

TEST_F(CReferenceFilesTest, shouldLoadAsManyOtherShapesAsWereSaved)
{
    ReferenceData data = MakeSampleReferenceData("other shapes");
    for (const int iCount : {0, 1, 3})
    {
        data.otherShapes.clear();
        for (int iShape = 0; iShape < iCount; ++iShape)
        {
            data.otherShapes.push_back(MakeRandomMap(CV_32FC1, 0.0, 100.0, iShape));
        }

        ExpectToLoadWhatIsSaved(data);
    }
}

TEST_F(CReferenceFilesTest, shouldLoadTheLowestAndTheHighestValues)
{
    ReferenceData data = MakeSampleReferenceData("lowest");
    data.iImageCount = 20;
    data.iImageWidth = 1;
    data.iImageHeight = 1;
    data.iLevel = 0;
    data.iSymmetry = 1;
    ExpectToLoadWhatIsSaved(data);

    data.iImageCount = std::numeric_limits<int>::max();
    data.iImageWidth = std::numeric_limits<int>::max();
    data.iImageHeight = std::numeric_limits<int>::max();
    data.iLevel = 255;
    data.iSymmetry = 12;
    ExpectToLoadWhatIsSaved(data);
}

TEST_F(CReferenceFilesTest, shouldKeepEveryCharacterOfTheName)
{
    // Each looks like something else in YAML or to OpenCV. The first is how macOS may write Korean, with a character for each letter of a syllable.
    for (const std::string sName : {"\u1102\u1165\u1110\u1173 (카메라)", "true", "null", "12", "\"nut\"", "'", " nut ", "a: b # c", "[nut", "}", "- a \"b\" \\ c\\n", "a\tb\nc\r"})
    {
        ASSERT_EQ(Save(MakeSampleReference(sName)).error_or("saved"), "saved") << sName;

        EXPECT_EQ(LoadName(), sName);
    }
}

TEST_F(CReferenceFilesTest, shouldNotSaveANameThatWouldChange)
{
    ASSERT_TRUE(Save(MakeSampleReference("the one before")));

    for (const std::string& sName : {std::string{"a\x01z"}, std::string{"a\0z", 3}, std::string(5000, 'a')})
    {
        EXPECT_THAT(Save(MakeSampleReference(sName)).error_or("saved"), StartsWith("cannot write " + m_file.string() + ": "));

        EXPECT_EQ(LoadName(), "the one before");
        EXPECT_THAT(ListNames(m_references), ElementsAre("dataset.yml.gz"));
    }
}

struct WrittenTime
{
    LocalTime time;    ///< When a reference was made
    std::string sText; ///< The same as the file writes it
};

TEST_F(CReferenceFilesTest, shouldSaveTheTimeWithItsOffset)
{
    for (const WrittenTime& written : {WrittenTime{{.iYear = 2026, .iMonth = 12, .iDay = 27, .iHour = 12, .iMinute = 40, .iSecond = 5, .iUtcOffsetMinutes = 540}, "2026-12-27T12:40:05+09:00"},
                                       WrittenTime{{.iYear = 2027, .iMonth = 1, .iDay = 2, .iHour = 0, .iMinute = 0, .iSecond = 0, .iUtcOffsetMinutes = 0}, "2027-01-02T00:00:00+00:00"},
                                       WrittenTime{{.iYear = 9999, .iMonth = 12, .iDay = 31, .iHour = 23, .iMinute = 59, .iSecond = 59, .iUtcOffsetMinutes = -210}, "9999-12-31T23:59:59-03:30"},
                                       WrittenTime{{.iYear = 1, .iMonth = 2, .iDay = 3, .iHour = 4, .iMinute = 5, .iSecond = 6, .iUtcOffsetMinutes = -30}, "0001-02-03T04:05:06-00:30"}})
    {
        ReferenceData data = MakeSampleReferenceData("time");
        data.createdAt = written.time;

        ExpectToLoadWhatIsSaved(data);

        const cv::FileStorage file{m_file.string(), cv::FileStorage::READ};
        EXPECT_EQ(file["created_at"].string(), written.sText);
    }
}

TEST_F(CReferenceFilesTest, shouldSaveTheValuesOfTheDataModel)
{
    const ReferenceData data = MakeDifficultData();
    ASSERT_TRUE(Save(MakeReference(data)));

    EXPECT_THAT(ReadBytes(m_file), StartsWith("\x1f\x8b")); // gzip
    const cv::FileStorage file{m_file.string(), cv::FileStorage::READ};
    const std::vector<std::string> names = file.root().keys();
    EXPECT_THAT(names, UnorderedElementsAre("format", "name", "created_at", "image_count", "image_width", "image_height", "level", "scale", "symmetry", "solid", "open", "mean", "spread", "limits", "other_shapes"));
    // A list of shapes could lose its end unnoticed, so another value follows.
    EXPECT_EQ(names.back(), "limits");
    EXPECT_EQ(static_cast<int>(file["format"]), 1);
    EXPECT_EQ(file["name"].string(), "difficult");
    EXPECT_EQ(static_cast<int>(file["image_count"]), data.iImageCount);
    EXPECT_EQ(static_cast<int>(file["level"]), data.iLevel);
    EXPECT_EQ(file["scale"].real(), data.scale);
    EXPECT_TRUE(HaveSameBytes(file["mean"].mat(), data.mean));
    EXPECT_EQ(file["limits"][1].real(), data.limits[1]);
    EXPECT_EQ(file["other_shapes"].size(), 2);
    EXPECT_TRUE(HaveSameBytes(file["other_shapes"][1].mat(), data.otherShapes[1]));
}

TEST_F(CReferenceFilesTest, shouldSaveTheMapsInBase64)
{
    const ReferenceData data = MakeDifficultData();
    const std::filesystem::path other = m_folder / "other.yml.gz";
    WriteValues(other, data);
    ASSERT_TRUE(Save(MakeReference(data)));

    // As decimal numbers the maps take much more space.
    const double size = static_cast<double>(std::filesystem::file_size(other));
    EXPECT_NEAR(static_cast<double>(std::filesystem::file_size(m_file)), size, size / 100.0);
}

TEST_F(CReferenceFilesTest, shouldLoadAFileThatFollowsTheDataModel)
{
    const ReferenceData data = MakeDifficultData();
    WriteValues(m_file, data, {"level", [&data](cv::FileStorage& file, const std::string& sName) { file << "unknown" << data.solid << sName << data.iLevel; }});

    const std::expected<std::optional<CReference>, std::string> loaded = Load();

    ASSERT_EQ(loaded.error_or("loaded"), "loaded");
    ASSERT_TRUE(loaded->has_value());
    ExpectSame((*loaded)->GetData(), data);
}

TEST_F(CReferenceFilesTest, shouldKeepAFileForEachMode)
{
    ASSERT_TRUE(Save(MakeSampleReference("dataset"), Mode::Dataset));

    EXPECT_THAT(ListNames(m_references), ElementsAre("dataset.yml.gz"));
    EXPECT_EQ(LoadName(Mode::Live), "no reference");

    ASSERT_TRUE(Save(MakeSampleReference("live"), Mode::Live));

    EXPECT_THAT(ListNames(m_references), UnorderedElementsAre("dataset.yml.gz", "live.yml.gz"));
    EXPECT_EQ(LoadName(Mode::Dataset), "dataset");
    EXPECT_EQ(LoadName(Mode::Live), "live");
}

TEST_F(CReferenceFilesTest, shouldLoadTheOtherModeWhenAFileIsBroken)
{
    ASSERT_TRUE(Save(MakeSampleReference("live"), Mode::Live));
    WriteFile("broken");

    EXPECT_EQ(LoadName(Mode::Dataset), "unreadable");
    EXPECT_EQ(LoadName(Mode::Live), "live");
}

TEST_F(CReferenceFilesTest, shouldReplaceTheFileBefore)
{
    for (const std::string sName : {"first", "second"})
    {
        ASSERT_TRUE(Save(MakeSampleReference(sName)));
        EXPECT_EQ(LoadName(), sName);
    }

    WriteFile("broken");
    ASSERT_TRUE(Save(MakeSampleReference("third")));
    EXPECT_EQ(LoadName(), "third");
    EXPECT_THAT(ListNames(m_references), ElementsAre("dataset.yml.gz"));
}

TEST_F(CReferenceFilesTest, shouldKeepTheFileBeforeWhenTheDiskGetsFull)
{
    const CReference reference = MakeReference(MakeDifficultData());
    ASSERT_TRUE(Save(reference));
    const size_t size = std::filesystem::file_size(m_file);
    ASSERT_TRUE(Save(MakeSampleReference("the one before")));

    for (const size_t room : {size_t{0}, size_t{10}, size / 2, size - 50, size - 20})
    {
        std::expected<void, std::string> saved;
        {
            const CFullDisk fullDisk{room};
            saved = Save(reference);
        }

        EXPECT_THAT(saved.error_or("saved"), StartsWith("cannot write " + m_file.string() + ": what was written cannot be read: ")) << room;
        EXPECT_EQ(LoadName(), "the one before");
        EXPECT_THAT(ListNames(m_references), ElementsAre("dataset.yml.gz"));
    }

    const CFullDisk justEnough{size};
    EXPECT_EQ(Save(reference).error_or("saved"), "saved");
}

TEST_F(CReferenceFilesTest, shouldTellWhyTheFileCannotBeWritten)
{
    std::filesystem::create_directories(m_references);
    std::filesystem::create_symlink(".tmp-dataset.yml.gz", m_references / ".tmp-dataset.yml.gz");

    EXPECT_EQ(Save(MakeSampleReference("nut")).error_or("saved"), "cannot write " + m_file.string() + ": cannot open the temporary file: Too many levels of symbolic links");
}

TEST_F(CReferenceFilesTest, shouldTellThatTheFolderCannotBeCreated)
{
    std::ofstream{m_programFolder} << "a file";

    EXPECT_THAT(Save(MakeSampleReference("nut")).error_or("saved"), StartsWith("cannot create " + m_references.string() + ": "));
}

TEST_F(CReferenceFilesTest, shouldTellWhyTheFileCannotBeOpened)
{
    // A link to itself can be neither opened nor called missing.
    std::filesystem::create_directories(m_references);
    std::filesystem::create_symlink(m_file, m_file);

    ExpectUnreadable("cannot open it: Too many levels of symbolic links");
}

TEST_F(CReferenceFilesTest, shouldNotCallAFileUnreadableWhenMemoryRunsOut)
{
    ASSERT_TRUE(Save(MakeSampleReference("nut")));

    // The second size is enough for the maps of the shape, but not for the mean.
    for (const size_t largestSize : {size_t{0}, size_t{MAP_SIZE * MAP_SIZE}})
    {
        const CScarceMemory memory{largestSize};
        const auto load = [this] { static_cast<void>(Load()); };

        EXPECT_THAT(load, Throws<cv::Exception>(Field(&cv::Exception::code, cv::Error::StsNoMem))) << largestSize << " bytes";
    }

    EXPECT_EQ(LoadName(), "nut");
}

TEST_F(CReferenceFilesTest, shouldNotTakeAFolderForAReference)
{
    std::filesystem::create_directories(m_file);

    ExpectUnreadable("");
}

TEST_F(CReferenceFilesTest, shouldNotReadAFileThatIsCutOff)
{
    ASSERT_TRUE(Save(MakeSampleReference("nut")));
    const std::string sBytes = ReadBytes(m_file);

    std::vector<size_t> sizes{0, 1, 5, 10, 100, 1000, sBytes.size() / 4, sBytes.size() / 2, sBytes.size() - 1000};
    // Not closer to the end, where only the checksum is lost and every value is still there.
    for (size_t lost = 80; lost >= 20; lost -= 5)
    {
        sizes.push_back(sBytes.size() - lost);
    }
    for (const size_t size : sizes)
    {
        SCOPED_TRACE(size);
        WriteFile(sBytes.substr(0, size));

        ExpectUnreadable("");
    }
}

TEST_F(CReferenceFilesTest, shouldNotReadADamagedFile)
{
    // Its maps never repeat, so that every bit counts.
    ASSERT_TRUE(Save(MakeReference(MakeDifficultData())));
    const std::string sBytes = ReadBytes(m_file);

    for (size_t part = 1; part <= 15; ++part)
    {
        const size_t position = sBytes.size() * part / 15 - 1;
        SCOPED_TRACE(position);
        std::string sDamaged = sBytes;
        sDamaged[position] = static_cast<char>(sDamaged[position] ^ 0x10);
        WriteFile(sDamaged);

        ExpectUnreadable("");
    }
}

TEST_F(CReferenceFilesTest, shouldNotReadAFileOfAnotherKind)
{
    for (const std::string sText : {"", "not a reference", "\x1f", "\x1f\x8b", "\x89PNG\r\n\x1a\n"})
    {
        SCOPED_TRACE(sText);
        WriteFile(sText);

        ExpectUnreadable("");
    }

    // OpenCV tells YAML, JSON and XML by the text, whatever the file is called.
    for (const std::string sName : {"other.yml.gz", "other.json.gz", "other.xml.gz"})
    {
        SCOPED_TRACE(sName);
        cv::FileStorage{(m_folder / sName).string(), cv::FileStorage::WRITE}.write("camera", 5);
        std::filesystem::rename(m_folder / sName, m_file);

        ExpectUnreadable("format is not 1");
    }
}

TEST_F(CReferenceFilesTest, shouldNotReadAFileThatIsNotCompressed)
{
    const std::filesystem::path text = m_folder / "text.yml";
    WriteValues(text, MakeSampleReferenceData("nut"));
    std::filesystem::create_directories(m_references);
    std::filesystem::rename(text, m_file);

    ExpectUnreadable("it is not compressed with gzip");
}

struct WrongValue
{
    std::string sTest;  ///< Name of the test
    FileValue value;    ///< Value in place of the right one
    std::string sCause; ///< Part of the cause for the log
};

static void PrintTo(const WrongValue& wrong, std::ostream* pStream)
{
    *pStream << wrong.sTest;
}

/** @brief Get the name of a test from its wrong value. */
static std::string GetName(const testing::TestParamInfo<WrongValue>& info)
{
    return info.param.sTest;
}

class CWrongReferenceValueTest : public CReferenceFilesTest,
                                 public testing::WithParamInterface<WrongValue>
{
};

TEST_P(CWrongReferenceValueTest, shouldTellWhichValueIsWrong)
{
    WriteValues(m_file, MakeSampleReferenceData("nut"), GetParam().value);

    ExpectUnreadable(GetParam().sCause);
}

static WrongValue Wrong(const std::string& sTest, const std::string& sName, const WriteValue& fnWrite)
{
    return {sTest, {sName, fnWrite}, sName == "format" ? "format is not 1" : sName + " is missing or not valid"};
}

static WrongValue Missing(const std::string& sName)
{
    return Wrong(sName, sName, [](cv::FileStorage&, const std::string&) {});
}

INSTANTIATE_TEST_SUITE_P(Missing, CWrongReferenceValueTest,
                         testing::Values(Missing("format"), Missing("name"), Missing("created_at"), Missing("image_count"), Missing("image_width"), Missing("image_height"), Missing("level"), Missing("scale"), Missing("symmetry"),
                                         Missing("solid"), Missing("open"), Missing("mean"), Missing("spread"), Missing("limits"), Missing("other_shapes")),
                         GetName);

// The large numbers here and below would be valid if they were cut to 32 bits.
INSTANTIATE_TEST_SUITE_P(Format, CWrongReferenceValueTest,
                         testing::Values(Wrong("Older", "format", Put(0)), Wrong("Newer", "format", Put(2)), Wrong("Text", "format", Put<std::string>("1")), Wrong("Fraction", "format", Put(1.2)), Wrong("TooLarge", "format", Put(int64_t{4294967297}))),
                         GetName);

INSTANTIATE_TEST_SUITE_P(Name, CWrongReferenceValueTest,
                         testing::Values(Wrong("Empty", "name", Put<std::string>("")), Wrong("Number", "name", Put(5)), Wrong("List", "name", PutList<std::string>({"nut"}))),
                         GetName);

static WrongValue WithTime(const std::string& sTest, const std::string& sText)
{
    return Wrong(sTest, "created_at", Put(sText));
}

INSTANTIATE_TEST_SUITE_P(CreatedAt, CWrongReferenceValueTest,
                         testing::Values(WithTime("Empty", ""), WithTime("NoOffset", "2026-12-27T12:40:05"), WithTime("Utc", "2026-12-27T12:40:05Z"), WithTime("Space", "2026-12-27 12:40:05+09:00"), WithTime("ShortOffset", "2026-12-27T12:40:05+9:00"),
                                         WithTime("OffsetMinutes", "2026-12-27T12:40:05+09:60"), WithTime("OtherSign", "2026-12-27T12:40:05*09:00"), WithTime("More", "2026-12-27T12:40:05+09:00 "), WithTime("Month", "2026-13-27T12:40:05+09:00"),
                                         Wrong("Number", "created_at", Put(2026))),
                         GetName);

INSTANTIATE_TEST_SUITE_P(Numbers, CWrongReferenceValueTest,
                         testing::Values(Wrong("FewImages", "image_count", Put(19)), Wrong("TooManyImages", "image_count", Put(int64_t{4294967516})), Wrong("ImagesAsText", "image_count", Put<std::string>("220")),
                                         Wrong("NoWidth", "image_width", Put(0)), Wrong("NoHeight", "image_height", Put(0)),
                                         Wrong("LowLevel", "level", Put(-1)), Wrong("HighLevel", "level", Put(256)), Wrong("HalfALevel", "level", Put(67.5)), Wrong("LevelAsList", "level", PutList<int>({67})),
                                         Wrong("NoScale", "scale", Put(0.0)), Wrong("InfiniteScale", "scale", Put(std::numeric_limits<double>::infinity())), Wrong("ScaleAsText", "scale", Put<std::string>("0.99")),
                                         Wrong("LowSymmetry", "symmetry", Put(0)), Wrong("HighSymmetry", "symmetry", Put(13))),
                         GetName);

INSTANTIATE_TEST_SUITE_P(Limits, CWrongReferenceValueTest,
                         testing::Values(Wrong("Two", "limits", PutList<double>({4.15, 2.41})), Wrong("Four", "limits", PutList<double>({4.15, 2.41, 4.0, 1.0})), Wrong("Zero", "limits", PutList<double>({4.15, 0.0, 4.0})),
                                         Wrong("Texts", "limits", PutList<std::string>({"4.15", "2.41", "4"})), Wrong("Single", "limits", Put(4.15))),
                         GetName);

/** @brief Make a map of ones. */
static cv::Mat MakeMap(int iRows, int iType)
{
    return cv::Mat(iRows, MAP_SIZE, iType, cv::Scalar::all(1.0));
}

INSTANTIATE_TEST_SUITE_P(Maps, CWrongReferenceValueTest,
                         testing::Values(Wrong("SmallSolid", "solid", Put(MakeMap(MAP_SIZE - 1, CV_8UC1))), Wrong("OpenOfFractions", "open", Put(MakeMap(MAP_SIZE, CV_32FC1))), Wrong("MeanOfOneChannel", "mean", Put(MakeMap(MAP_SIZE, CV_32FC1))),
                                         Wrong("NegativeSpread", "spread", Put(cv::Mat(-0.001 * MakeMap(MAP_SIZE, CV_32FC3)))), Wrong("MeanAsNumber", "mean", Put(5)), Wrong("ShapesAsNumber", "other_shapes", Put(5)), Wrong("ShapesAsNumbers", "other_shapes", PutList<int>({1, 2})),
                                         Wrong("EmptyShape", "other_shapes", PutList<cv::Mat>({cv::Mat{}})), Wrong("SecondShapeInColor", "other_shapes", PutList<cv::Mat>({MakeMap(MAP_SIZE, CV_32FC1), MakeMap(MAP_SIZE, CV_32FC3)}))),
                         GetName);

/** @brief Write a map with a single cell that claims to have another size. */
static WriteValue PutClaim(int iRows, int iCols)
{
    return [iRows, iCols](cv::FileStorage& file, const std::string& sName) {
        file << sName << "{" << "rows" << iRows << "cols" << iCols << "dt" << "3f" << "data" << "[:" << 1.0 << 2.0 << 3.0 << "]" << "}";
    };
}

// Memory for the claimed size would run out before OpenCV sees that the cells are missing.
INSTANTIATE_TEST_SUITE_P(Claims, CWrongReferenceValueTest,
                         testing::Values(Wrong("ManyRows", "mean", PutClaim(std::numeric_limits<int>::max(), MAP_SIZE)), Wrong("ManyColumns", "mean", PutClaim(MAP_SIZE, std::numeric_limits<int>::max())), Wrong("NegativeColumns", "mean", PutClaim(MAP_SIZE, -1)),
                                         WrongValue{"RightSize", {"mean", PutClaim(MAP_SIZE, MAP_SIZE)}, "OpenCV"}),
                         GetName);
