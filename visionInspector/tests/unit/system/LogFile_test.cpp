#include "LogFile.h"

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <latch>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <spdlog/logger.h>
#include <sys/resource.h>
#include <unistd.h>

#include "ILogger.h"
#include "LocalTime.h"
#include "SpdLogger.h"

using testing::AllOf;
using testing::ElementsAre;
using testing::EndsWith;
using testing::Ge;
using testing::Le;
using testing::MatchesRegex;
using testing::UnorderedElementsAreArray;

static constexpr LocalTime STARTED_AT{.iYear = 2026, .iMonth = 12, .iDay = 27, .iHour = 21, .iMinute = 17, .iSecond = 17};

/** @brief Regular expression for the time at the start of a line. */
static const std::string TIME = R"(\[[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9]{2}:[0-9]{2}:[0-9]{2}\.[0-9]{3}\])";

static std::string ReadText(const std::filesystem::path& file)
{
    std::ifstream stream{file, std::ios::binary};
    return std::string(std::istreambuf_iterator<char>{stream}, std::istreambuf_iterator<char>{});
}

/** @brief Read the lines of a log file without their times, such as `[info] app_started`. */
static std::vector<std::string> ReadLines(const std::filesystem::path& file)
{
    std::vector<std::string> lines;
    std::istringstream text{ReadText(file)};
    for (std::string sLine; std::getline(text, sLine);)
    {
        lines.push_back(sLine.substr(sLine.find("] ") + 2));
    }

    return lines;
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

/** @brief Write a time the way a line of the log file does. */
static std::string FormatTime(std::chrono::system_clock::time_point time)
{
    const std::time_t seconds = std::chrono::system_clock::to_time_t(time);
    std::string sTime(19, '\0');
    std::strftime(sTime.data(), sTime.size() + 1, "%Y-%m-%d %H:%M:%S", std::localtime(&seconds));
    return std::format("{}.{:03}", sTime, std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count() % 1000);
}

/** @brief Wait until something is true, or tell that it did not get true in a time that is long enough on any computer. */
static bool WaitUntil(const std::function<bool()>& isTrue)
{
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
    while (!isTrue())
    {
        if (std::chrono::steady_clock::now() > deadline)
        {
            return false;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }

    return true;
}

/** @brief Be a program that logs one line and ends. */
[[noreturn]] static void LogAndExit(const std::filesystem::path& logsFolder)
{
    {
        const CLogFile logFile{logsFolder, STARTED_AT};
        logFile.GetLogger()->info("app_started");
    }

    std::exit(0);
}

namespace
{
/**
 * @brief Lets this process write only a few bytes to a file while this object lives, as if the disk were full.
 */
class CFullDisk final
{
public:
    static constexpr rlim_t ROOM = 10; ///< Bytes that still fit in a file

    CFullDisk()
        : m_fnOldHandler{std::signal(SIGXFSZ, SIG_IGN)} // The signal would end the process before the write could fail.
    {
        getrlimit(RLIMIT_FSIZE, &m_oldLimit);
        rlimit limit = m_oldLimit;
        limit.rlim_cur = ROOM;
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
} // namespace

class CLogFileTest : public testing::Test
{
protected:
    void SetUp() override
    {
        // ctest runs tests at the same time, so each gets a folder of its own.
        std::string sFolder = std::filesystem::path{testing::TempDir()} / "vision-log-file-XXXXXX";
        ASSERT_NE(mkdtemp(sFolder.data()), nullptr);
        m_folder = sFolder;
        m_logs = m_folder / "VisionInspector" / "logs";
    }

    void TearDown() override
    {
        std::filesystem::remove_all(m_folder);
    }

    /** @brief Start and end a program, and tell the name of its log file. */
    [[nodiscard]] std::string RunProgram(const LocalTime& startedAt = STARTED_AT) const
    {
        return CLogFile{m_logs, startedAt}.GetPath().filename().string();
    }

    /** @brief Make a file as an earlier program or a person could have left it. */
    void MakeFile(const std::string& sName, const std::string& sText = "") const
    {
        std::filesystem::create_directories(m_logs);
        std::ofstream{m_logs / sName, std::ios::binary} << sText;
    }

    std::filesystem::path m_folder;
    std::filesystem::path m_logs;
};

TEST_F(CLogFileTest, shouldCreateTheFileAndItsFolder)
{
    const CLogFile logFile{m_logs, STARTED_AT};

    EXPECT_EQ(logFile.GetPath(), m_logs / "2026-12-27-01.log");
    EXPECT_THAT(ListNames(m_logs), ElementsAre("2026-12-27-01.log"));
}

TEST_F(CLogFileTest, shouldTakeTheNextNumberAtEveryStart)
{
    EXPECT_EQ(RunProgram(), "2026-12-27-01.log");
    EXPECT_EQ(RunProgram(), "2026-12-27-02.log");
    EXPECT_EQ(RunProgram(), "2026-12-27-03.log");
}

TEST_F(CLogFileTest, shouldNotUseTheNumberOfADeletedFileAgain)
{
    MakeFile("2026-12-27-02.log");

    EXPECT_EQ(RunProgram(), "2026-12-27-03.log");
}

TEST_F(CLogFileTest, shouldStartEachDayWithTheFirstNumber)
{
    MakeFile("2026-12-26-07.log");
    MakeFile("2027-01-04-03.log");

    EXPECT_EQ(RunProgram(), "2026-12-27-01.log");
    EXPECT_EQ(RunProgram({.iYear = 2027, .iMonth = 1, .iDay = 5}), "2027-01-05-01.log");
}

TEST_F(CLogFileTest, shouldGoOnAfterTwoDigits)
{
    MakeFile("2026-12-27-99.log");

    EXPECT_EQ(RunProgram(), "2026-12-27-100.log");
    EXPECT_EQ(RunProgram(), "2026-12-27-101.log");
}

TEST_F(CLogFileTest, shouldNotCountOtherFiles)
{
    for (const std::string sName : {"2026-12-27-05.txt", "2026-12-27-05.log.gz", "2026-12-27-05-copy.log", "2026-12-27-5b.log", "2026-12-27--5.log", "2026-12-27-.log", "2026-12-27.log", "old-2026-12-27-05.log", "2026-12-27-4294967295.log", "2026-12-27-99999999999999999999.log"})
    {
        MakeFile(sName);
    }

    EXPECT_EQ(RunProgram(), "2026-12-27-01.log");
}

TEST_F(CLogFileTest, shouldNotTouchTheFilesBefore)
{
    MakeFile("2026-12-27-01.log", "line of an earlier program\n");

    CLogFile{m_logs, STARTED_AT}.GetLogger()->info("app_started");

    EXPECT_EQ(ReadText(m_logs / "2026-12-27-01.log"), "line of an earlier program\n");
    EXPECT_THAT(ReadLines(m_logs / "2026-12-27-02.log"), ElementsAre("[info] app_started"));
}

TEST_F(CLogFileTest, shouldGiveProgramsThatStartTogetherAFileEach)
{
    constexpr int PROGRAMS = 16;
    std::latch allReady{PROGRAMS};
    std::vector<std::jthread> programs;
    std::vector<std::string> names;
    for (int i = 1; i <= PROGRAMS; ++i)
    {
        names.push_back(std::format("2026-12-27-{:02}.log", i));
        programs.emplace_back([&] {
            allReady.arrive_and_wait();
            CLogFile{m_logs, STARTED_AT}.GetLogger()->info("app_started");
        });
    }
    programs.clear();

    EXPECT_THAT(ListNames(m_logs), UnorderedElementsAreArray(names));
    for (const std::string& sName : names)
    {
        EXPECT_THAT(ReadLines(m_logs / sName), ElementsAre("[info] app_started")) << sName;
    }
}

TEST_F(CLogFileTest, shouldWriteALineInTheFormOfTheDataModel)
{
    CLogFile{m_logs, STARTED_AT}.GetLogger()->info("capture_started camera=12MP_2 sensitivity=5 reference=너트");

    EXPECT_THAT(ReadText(m_logs / "2026-12-27-01.log"), MatchesRegex(TIME + R"( \[info\] capture_started camera=12MP_2 sensitivity=5 reference=너트)" + "\n"));
}

TEST_F(CLogFileTest, shouldWriteTheLocalTimeOfTheCall)
{
    const std::string sBefore = FormatTime(std::chrono::system_clock::now());
    std::string sAfter;
    {
        const CLogFile logFile{m_logs, STARTED_AT};
        logFile.GetLogger()->info("app_started");
        sAfter = FormatTime(std::chrono::system_clock::now());
    }

    const std::string sTime = ReadText(m_logs / "2026-12-27-01.log").substr(1, sBefore.size());
    EXPECT_THAT(sTime, AllOf(Ge(sBefore), Le(sAfter)));
}

TEST_F(CLogFileTest, shouldKeepErrorsWarningsAndInformationOnly)
{
    {
        const CLogFile logFile{m_logs, STARTED_AT};
        CSpdLogger logger{logFile.GetLogger()};
        logger.Log(LogLevel::Trace, "a");
        logger.Log(LogLevel::Debug, "b");
        logger.Log(LogLevel::Info, "c");
        logger.Log(LogLevel::Warn, "d");
        logger.Log(LogLevel::Error, "e");
    }

    EXPECT_THAT(ReadLines(m_logs / "2026-12-27-01.log"), ElementsAre("[info] c", "[warning] d", "[error] e"));
}

TEST_F(CLogFileTest, shouldShowEachLineWhileTheProgramRuns)
{
    const CLogFile logFile{m_logs, STARTED_AT};

    logFile.GetLogger()->error("unexpected_error");
    EXPECT_TRUE(WaitUntil([&] { return ReadText(logFile.GetPath()).ends_with("[error] unexpected_error\n"); }));

    logFile.GetLogger()->info("light_off");
    EXPECT_TRUE(WaitUntil([&] { return ReadText(logFile.GetPath()).ends_with("[info] light_off\n"); }));
}

TEST_F(CLogFileTest, shouldHaveEveryLineOnceItIsGone)
{
    constexpr int LINES = 30'000; // More than can wait for the thread that writes.
    std::vector<std::string> expected;
    std::optional<CLogFile> logFile{std::in_place, m_logs, STARTED_AT};
    const std::shared_ptr<spdlog::logger> pStillHeld = logFile->GetLogger();
    for (int i = 0; i < LINES; ++i)
    {
        pStillHeld->info("line {}", i);
        expected.push_back(std::format("[info] line {}", i));
    }

    logFile.reset();

    EXPECT_TRUE(ReadLines(m_logs / "2026-12-27-01.log") == expected);
}

TEST_F(CLogFileTest, shouldTakeTheLinesOfTheInspectionAndOfTheCameraAtOnce)
{
    constexpr int LINES = 1'000;
    std::vector<std::string> expectedInspection;
    std::vector<std::string> expectedCamera;
    {
        const CLogFile logFile{m_logs, STARTED_AT};
        const std::jthread cameraThread{[pCamera = logFile.GetLogger()] {
            for (int i = 0; i < LINES; ++i)
            {
                pCamera->warn("Buffer {} has no image.", i);
            }
        }};
        CSpdLogger inspection{logFile.GetLogger()};
        for (int i = 0; i < LINES; ++i)
        {
            inspection.Log(LogLevel::Info, std::format("image_received number={}", i));
            expectedInspection.push_back(std::format("[info] image_received number={}", i));
            expectedCamera.push_back(std::format("[warning] Buffer {} has no image.", i));
        }
    }

    std::vector<std::string> inspectionLines;
    std::vector<std::string> otherLines;
    for (const std::string& sLine : ReadLines(m_logs / "2026-12-27-01.log"))
    {
        (sLine.starts_with("[info]") ? inspectionLines : otherLines).push_back(sLine);
    }
    EXPECT_TRUE(inspectionLines == expectedInspection);
    EXPECT_TRUE(otherLines == expectedCamera);
}

TEST_F(CLogFileTest, shouldGoOnWhenTheDiskIsFull)
{
    {
        const CLogFile logFile{m_logs, STARTED_AT};
        {
            const CFullDisk fullDisk;
            logFile.GetLogger()->info("image_saved");
            ASSERT_TRUE(WaitUntil([&] { return std::filesystem::file_size(logFile.GetPath()) == CFullDisk::ROOM; }));
        }
        logFile.GetLogger()->info("app_stopped");
    }

    EXPECT_THAT(ReadText(m_logs / "2026-12-27-01.log"), EndsWith("[info] app_stopped\n"));
}

TEST_F(CLogFileTest, shouldWriteToTheStandardErrorWhenTheFolderCannotBeCreated)
{
    std::filesystem::create_directories(m_logs.parent_path());
    std::ofstream{m_logs} << "a file";

    EXPECT_EXIT(LogAndExit(m_logs), testing::ExitedWithCode(0), MatchesRegex(TIME + R"( \[warning\] log_file_not_created cause=".*")" + "\n" + TIME + R"( \[info\] app_started)" + "\n"));
    EXPECT_EQ(RunProgram(), "2026-12-27-01.log");
}

TEST_F(CLogFileTest, shouldWriteToTheStandardErrorWhenTheFileCannotBeCreated)
{
    if (geteuid() == 0)
    {
        GTEST_SKIP() << "root may write to any folder";
    }

    MakeFile("2026-12-27-01.log");
    std::filesystem::permissions(m_logs, std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);

    EXPECT_EXIT(LogAndExit(m_logs), testing::ExitedWithCode(0), MatchesRegex(TIME + R"( \[warning\] log_file_not_created cause=".*2026-12-27-02\.log.*")" + "\n" + TIME + R"( \[info\] app_started)" + "\n"));
    EXPECT_EQ(RunProgram(), "2026-12-27-02.log");

    std::filesystem::permissions(m_logs, std::filesystem::perms::owner_all);
}
