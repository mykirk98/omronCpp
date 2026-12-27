#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <ios>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

using testing::ElementsAre;
using testing::EndsWith;
using testing::HasSubstr;
using testing::SizeIs;

static constexpr std::string_view STARTED_LINE = "] [info] app_started camera_sdk=false";

static std::string ReadText(const std::filesystem::path& file)
{
    std::ifstream stream{file, std::ios::binary};
    return std::string(std::istreambuf_iterator<char>{stream}, std::istreambuf_iterator<char>{});
}

/** @brief Wait until something is true, or tell that it did not get true in a time that is long enough on any computer. */
static bool WaitUntil(const std::function<bool()>& isTrue)
{
    // Shorter than the time limit of ctest, so that a test which fails can still end the program that it started.
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds{60};
    while (!isTrue())
    {
        if (std::chrono::steady_clock::now() > deadline)
        {
            return false;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }

    return true;
}

/** @brief Turn this process into the program, which opens no window on the screen. */
[[noreturn]] static void BecomeProgram(const std::optional<std::filesystem::path>& home, const std::filesystem::path& errorFile)
{
    setenv("QT_QPA_PLATFORM", "offscreen", 1);
    if (home)
    {
        setenv("HOME", home->c_str(), 1);
    }
    else
    {
        unsetenv("HOME");
    }

    dup2(open(errorFile.c_str(), O_WRONLY | O_CREAT | O_TRUNC, S_IRUSR | S_IWUSR), STDERR_FILENO);
    execl(VISION_INSPECTOR_FILE, VISION_INSPECTOR_FILE, nullptr);
    _exit(127); // Only after `execl` failed.
}

/** @brief Start the program in a process of its own. */
static pid_t StartProgram(const std::optional<std::filesystem::path>& home, const std::filesystem::path& errorFile)
{
    const pid_t pid = fork();
    if (pid == -1)
    {
        throw std::system_error{errno, std::generic_category(), "cannot start another process"};
    }

    if (pid == 0)
    {
        BecomeProgram(home, errorFile);
    }

    return pid;
}

namespace
{
/**
 * @brief The program as it was built, started without a screen. It ends with this object at the latest.
 */
class CRunningProgram final
{
public:
    /**
     * @param home Home folder of the person who starts the program, or nothing when it is not known.
     * @param errorFile Full path of the file that gets what the program writes to the standard error.
     */
    CRunningProgram(const std::optional<std::filesystem::path>& home, const std::filesystem::path& errorFile)
        : m_pid{StartProgram(home, errorFile)}
    {
    }

    ~CRunningProgram()
    {
        if (IsRunning())
        {
            kill(m_pid, SIGKILL);
            waitpid(m_pid, nullptr, 0);
        }
    }

    CRunningProgram(const CRunningProgram&) = delete;
    CRunningProgram& operator=(const CRunningProgram&) = delete;
    CRunningProgram(CRunningProgram&&) = delete;
    CRunningProgram& operator=(CRunningProgram&&) = delete;

    /** @brief Tell whether the program has not ended yet. */
    [[nodiscard]] bool IsRunning()
    {
        int iStatus = 0;
        // The system forgets a process that was waited for, so its end is remembered here.
        if (!m_endStatus && waitpid(m_pid, &iStatus, WNOHANG) == m_pid)
        {
            m_endStatus = iStatus;
        }

        return !m_endStatus;
    }

    /**
     * @brief Get the code that the program ended with.
     * @return Exit code, or nothing while the program runs and after a crash.
     */
    [[nodiscard]] std::optional<int> GetExitCode()
    {
        return !IsRunning() && WIFEXITED(*m_endStatus) ? std::optional<int>{WEXITSTATUS(*m_endStatus)} : std::nullopt;
    }

private:
    const pid_t m_pid;
    std::optional<int> m_endStatus;
};
} // namespace

/** @brief A home folder for the program, so that it does not touch the files of the person who runs the test. */
class CLaunchTest : public testing::Test
{
protected:
    void SetUp() override
    {
        // ctest runs tests at the same time, so each gets a folder of its own.
        std::string sFolder = std::filesystem::path{testing::TempDir()} / "vision-launch-XXXXXX";
        ASSERT_NE(mkdtemp(sFolder.data()), nullptr);
        m_folder = sFolder;
    }

    void TearDown() override
    {
        std::filesystem::remove_all(m_folder);
    }

    [[nodiscard]] std::filesystem::path GetHome() const
    {
        return m_folder / "home";
    }

    [[nodiscard]] std::filesystem::path GetErrorFile() const
    {
        return m_folder / "stderr.txt";
    }

    [[nodiscard]] std::filesystem::path GetProgramFolder() const
    {
        return GetHome() / "Documents" / "VisionInspector";
    }

    [[nodiscard]] std::vector<std::filesystem::path> ListLogFiles() const
    {
        std::error_code error; // Without the folder there are no files.
        std::vector<std::filesystem::path> files;
        for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator{GetProgramFolder() / "logs", error})
        {
            files.push_back(entry.path());
        }

        return files;
    }

    /** @brief Read the lines that the program logged so far, without one that is still being written. */
    [[nodiscard]] std::vector<std::string> ReadLog() const
    {
        std::vector<std::string> lines;
        for (const std::filesystem::path& file : ListLogFiles())
        {
            std::istringstream text{ReadText(file)};
            for (std::string sLine; std::getline(text, sLine) && !text.eof();)
            {
                lines.push_back(sLine);
            }
        }

        return lines;
    }

private:
    std::filesystem::path m_folder;
};

TEST_F(CLaunchTest, shouldLogItsStartToOneFileInTheHomeFolder)
{
    const CRunningProgram program{GetHome(), GetErrorFile()};

    ASSERT_TRUE(WaitUntil([this] { return !ReadLog().empty(); })) << ReadText(GetErrorFile());

    EXPECT_THAT(ListLogFiles(), SizeIs(1));
    EXPECT_THAT(ReadLog().front(), EndsWith(STARTED_LINE));
}

TEST_F(CLaunchTest, shouldLoadTheSavedSettingsOnceTheWindowIsThere)
{
    std::filesystem::create_directories(GetProgramFolder());
    std::ofstream{GetProgramFolder() / "settings.json"} << "not settings";
    CRunningProgram program{GetHome(), GetErrorFile()};

    ASSERT_TRUE(WaitUntil([this] { return ReadLog().size() > 1; })) << ReadText(GetErrorFile());

    // A window that cannot be shown would be logged in place of the settings that cannot be read.
    EXPECT_THAT(ReadLog(), ElementsAre(EndsWith(STARTED_LINE), HasSubstr("] [warning] settings_unreadable cause=")));
    EXPECT_TRUE(program.IsRunning());
}

TEST_F(CLaunchTest, shouldTellWhyItDoesNotStartWithoutAHomeFolder)
{
    CRunningProgram program{std::nullopt, GetErrorFile()};

    ASSERT_TRUE(WaitUntil([&program] { return !program.IsRunning(); }));

    EXPECT_EQ(program.GetExitCode(), EXIT_FAILURE);
    EXPECT_THAT(ReadText(GetErrorFile()), HasSubstr("HOME"));
}
