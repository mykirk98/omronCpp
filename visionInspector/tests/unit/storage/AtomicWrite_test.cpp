#include "AtomicWrite.h"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "FullDisk.h"
#include "TempFolder.h"

using testing::ElementsAre;
using testing::IsEmpty;
using testing::StartsWith;
using testing::UnorderedElementsAre;

static bool WriteText(const std::filesystem::path& file, const std::string& sText)
{
    std::ofstream stream{file, std::ios::binary};
    stream << sText;
    stream.close();
    return !stream.fail();
}

static std::expected<void, std::string> WriteNew(const std::filesystem::path& temporary)
{
    EXPECT_TRUE(WriteText(temporary, "new"));
    return {};
}

/** @brief Write only a part, like on a disk that gets full. */
static std::expected<void, std::string> WritePartAndFail(const std::filesystem::path& temporary)
{
    EXPECT_TRUE(WriteText(temporary, "ne"));
    return std::unexpected{"disk full"};
}

/** @brief Write only a part, and fail like a library that throws. */
static std::expected<void, std::string> WritePartAndThrow(const std::filesystem::path& temporary)
{
    EXPECT_TRUE(WriteText(temporary, "ne"));
    throw std::runtime_error{"disk full"};
}

class CAtomicWriteTest : public testing::Test
{
protected:
    const CTempFolder m_tempFolder;
    const std::filesystem::path m_folder = m_tempFolder.GetPath();
    const std::filesystem::path m_target = m_folder / "dataset.yml.gz";
};

TEST_F(CAtomicWriteTest, shouldWriteANewFile)
{
    EXPECT_TRUE(files::WriteAtomically(m_target, WriteNew));

    EXPECT_EQ(ReadText(m_target), "new");
    EXPECT_THAT(ListNames(m_folder), ElementsAre("dataset.yml.gz"));
}

TEST_F(CAtomicWriteTest, shouldReplaceTheFileBefore)
{
    ASSERT_TRUE(WriteText(m_target, "the one before"));

    EXPECT_TRUE(files::WriteAtomically(m_target, WriteNew));

    EXPECT_EQ(ReadText(m_target), "new");
    EXPECT_THAT(ListNames(m_folder), ElementsAre("dataset.yml.gz"));
}

TEST_F(CAtomicWriteTest, shouldKeepTheFileBeforeUntilTheNewOneIsWritten)
{
    ASSERT_TRUE(WriteText(m_target, "the one before"));
    std::filesystem::path written;
    std::string sTargetMeanwhile;

    const auto writeAndLook = [&](const std::filesystem::path& temporary) {
        written = temporary;
        std::expected<void, std::string> result = WriteNew(temporary);
        sTargetMeanwhile = ReadText(m_target);
        return result;
    };

    EXPECT_TRUE(files::WriteAtomically(m_target, writeAndLook));

    EXPECT_EQ(sTargetMeanwhile, "the one before");
    // Starts with a dot, so the search for images skips it, and ends like the file, so OpenCV writes the same format.
    EXPECT_EQ(written, m_folder / ".tmp-dataset.yml.gz");
}

TEST_F(CAtomicWriteTest, shouldKeepTheFileBeforeWhenWritingFails)
{
    ASSERT_TRUE(WriteText(m_target, "the one before"));

    EXPECT_EQ(files::WriteAtomically(m_target, WritePartAndFail).error_or("written"), "cannot write " + m_target.string() + ": disk full");

    EXPECT_EQ(ReadText(m_target), "the one before");
    EXPECT_THAT(ListNames(m_folder), ElementsAre("dataset.yml.gz"));
}

TEST_F(CAtomicWriteTest, shouldKeepTheFileBeforeWhenWritingThrows)
{
    ASSERT_TRUE(WriteText(m_target, "the one before"));

    EXPECT_EQ(files::WriteAtomically(m_target, WritePartAndThrow).error_or("written"), "cannot write " + m_target.string() + ": disk full");

    EXPECT_EQ(ReadText(m_target), "the one before");
    EXPECT_THAT(ListNames(m_folder), ElementsAre("dataset.yml.gz"));
}

TEST_F(CAtomicWriteTest, shouldLeaveNothingWhenTheFirstFileCannotBeWritten)
{
    EXPECT_EQ(files::WriteAtomically(m_target, WritePartAndFail).error_or("written"), "cannot write " + m_target.string() + ": disk full");

    EXPECT_THAT(ListNames(m_folder), IsEmpty());
}

TEST_F(CAtomicWriteTest, shouldKeepTheFileBeforeWhenNoNewOneWasMade)
{
    ASSERT_TRUE(WriteText(m_target, "the one before"));

    const std::expected<void, std::string> result = files::WriteAtomically(m_target, [](const std::filesystem::path&) { return std::expected<void, std::string>{}; });

    EXPECT_EQ(result.error_or("written"), "cannot write " + m_target.string() + ": cannot rename the temporary file: No such file or directory");

    EXPECT_EQ(ReadText(m_target), "the one before");
}

TEST_F(CAtomicWriteTest, shouldLeaveNoTemporaryFileWhenTheNewOneCannotTakeItsPlace)
{
    // A file cannot replace a folder.
    ASSERT_TRUE(std::filesystem::create_directory(m_target));

    EXPECT_EQ(files::WriteAtomically(m_target, WriteNew).error_or("written"), "cannot write " + m_target.string() + ": cannot rename the temporary file: Is a directory");

    EXPECT_TRUE(std::filesystem::is_directory(m_target));
    EXPECT_THAT(ListNames(m_folder), ElementsAre("dataset.yml.gz"));
}

TEST_F(CAtomicWriteTest, shouldCreateTheFolder)
{
    const std::filesystem::path target = m_folder / "VisionInspector" / "references" / "live.yml.gz";

    EXPECT_TRUE(files::WriteAtomically(target, WriteNew));

    EXPECT_EQ(ReadText(target), "new");
}

TEST_F(CAtomicWriteTest, shouldFailWhenTheFolderCannotBeCreated)
{
    ASSERT_TRUE(WriteText(m_folder / "references", "a file"));

    const std::string sCause = files::WriteAtomically(m_folder / "references" / "live.yml.gz", WriteNew).error_or("written");

    // The reason after the path is worded by the C++ library.
    const std::string sStart = "cannot create " + (m_folder / "references").string() + ": ";
    EXPECT_THAT(sCause, StartsWith(sStart));
    EXPECT_GT(sCause.size(), sStart.size());

    EXPECT_EQ(ReadText(m_folder / "references"), "a file");
    EXPECT_THAT(ListNames(m_folder), ElementsAre("references"));
}

TEST_F(CAtomicWriteTest, shouldNotTouchOtherFilesInTheFolder)
{
    ASSERT_TRUE(WriteText(m_folder / "live.yml.gz", "of the other mode"));

    EXPECT_TRUE(files::WriteAtomically(m_target, WriteNew));

    EXPECT_EQ(ReadText(m_folder / "live.yml.gz"), "of the other mode");
    EXPECT_THAT(ListNames(m_folder), UnorderedElementsAre("dataset.yml.gz", "live.yml.gz"));
}

TEST_F(CAtomicWriteTest, shouldWriteAText)
{
    ASSERT_TRUE(WriteText(m_target, "the one before"));
    const std::string sText = "\xEF\xBB\xBF너트,\"a\"\r\n";

    EXPECT_TRUE(files::WriteTextAtomically(m_target, sText));

    EXPECT_EQ(ReadText(m_target), sText);
    EXPECT_THAT(ListNames(m_folder), ElementsAre("dataset.yml.gz"));
}

TEST_F(CAtomicWriteTest, shouldKeepTheFileBeforeWhenTheDiskGetsFull)
{
    ASSERT_TRUE(WriteText(m_target, "the one before"));

    // A short text reaches the disk when the file is closed, a long one before that.
    for (const size_t size : {100, 1'000'000})
    {
        const std::string sText(size, 'a');
        std::expected<void, std::string> result;
        {
            const CFullDisk fullDisk{10};
            result = files::WriteTextAtomically(m_target, sText);
        }

        EXPECT_EQ(result.error_or("written"), "cannot write " + m_target.string() + ": not everything was written: File too large");
        EXPECT_EQ(ReadText(m_target), "the one before");
        EXPECT_THAT(ListNames(m_folder), ElementsAre("dataset.yml.gz"));
    }
}

TEST_F(CAtomicWriteTest, shouldTellThatTheTemporaryFileCannotBeOpened)
{
    ASSERT_TRUE(WriteText(m_target, "the one before"));
    const std::filesystem::path temporary = m_folder / ".tmp-dataset.yml.gz";
    // A link to itself cannot be opened.
    std::filesystem::create_symlink(temporary, temporary);

    EXPECT_EQ(files::WriteTextAtomically(m_target, "new").error_or("written"), "cannot write " + m_target.string() + ": cannot open the temporary file: Too many levels of symbolic links");

    EXPECT_EQ(ReadText(m_target), "the one before");
}
