#include "CameraEvents.h"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <thread>
#include <variant>
#include <vector>

#include <QCoreApplication>
#include <QObject>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "Brightness.h"
#include "CameraDescriptor.h"
#include "CameraFormat.h"
#include "CameraNotice.h"
#include "CameraRow.h"
#include "CameraSettings.h"
#include "CameraStatus.h"
#include "SyncSet.h"

using testing::AllOf;
using testing::ElementsAre;
using testing::Eq;
using testing::Field;
using testing::IsEmpty;
using testing::Optional;
using testing::VariantWith;

static const CameraDescriptor CAMERA{.sSerialNumber = "SERIAL1", .sModelName = "MODEL1", .sTableName = "Camera 1"};
static const CameraDescriptor OTHER_CAMERA{.sSerialNumber = "SERIAL2", .sModelName = "MODEL2", .sTableName = ""};
static const std::filesystem::path FOLDER = "/images/2026-12-29_14-03-26";

/** @brief Do something on a thread of its own while the thread of the window does nothing but wait for its end. */
static void RunOnOtherThread(const std::function<void()>& run)
{
    const std::jthread other{run};
}

/** @brief Make the settings of a camera without color that uses an exposure time. */
static CameraSettings MakeSettings(double exposure)
{
    return CameraSettings{.exposure = {.value = exposure, .minimum = 0.1, .maximum = 1000.0},
                          .gain = {.value = 6.0, .minimum = 0.0, .maximum = 24.0},
                          .frameRate = {.value = 3.0, .minimum = 0.5, .maximum = 12.5},
                          .balance = std::nullopt};
}

/** @brief Make a set with an image of one camera and none of the other. */
static SyncSet MakeSet(size_t number)
{
    return SyncSet{.number = number,
                   .requestedAt = {.iYear = 2026, .iMonth = 12, .iDay = 29, .iHour = 14, .iMinute = 3, .iSecond = 26, .iUtcOffsetMinutes = 540, .iMillisecond = 412},
                   .shots = {{.camera = CAMERA, .image = FOLDER / "Camera 1" / "SERIAL1-001.bmp", .missing = std::nullopt, .clockNumber = 1, .cameraTimeNs = 1'798'866'206'412'345'601, .exposureMs = 9.5, .gainDb = 6.0},
                             {.camera = OTHER_CAMERA, .image = {}, .missing = MissingReason::NotConnected, .clockNumber = std::nullopt, .cameraTimeNs = std::nullopt, .exposureMs = std::nullopt, .gainDb = std::nullopt}}};
}

/** @brief A window that hears of the camera workspace. */
class CCameraEventsTest : public testing::Test
{
protected:
    /** @brief What a signal about the list told. */
    struct Roster
    {
        std::vector<CameraRow> rows;
        std::optional<std::string> selectedSerialNumber;
    };

    /** @brief What a signal about settings told. */
    struct Settings
    {
        std::string sSerialNumber;
        CameraSettings settings;
        bool bBalancing = false;
    };

    /** @brief What a signal about the arriving images told. */
    struct Stats
    {
        std::vector<CameraStats> cameras;
        std::vector<PortLoad> ports;
    };

    /** @brief What a signal about the sets told: the number of the set being captured, the new folder, or the new set. */
    using SetEvent = std::variant<std::optional<size_t>, std::filesystem::path, SyncSet>;

    CCameraEventsTest()
    {
        // Without a receiver, the functions run on the thread that emits the signal.
        QObject::connect(&m_events, &CCameraEvents::RosterChanged, [this](const std::vector<CameraRow>& rows, const std::optional<std::string>& selectedSerialNumber) {
            ExpectScreenThread();
            m_rosters.push_back({.rows = rows, .selectedSerialNumber = selectedSerialNumber});
        });
        QObject::connect(&m_events, &CCameraEvents::SettingsChanged, [this](const std::string& sSerialNumber, const CameraSettings& settings, bool bBalancing) {
            ExpectScreenThread();
            m_settings.push_back({.sSerialNumber = sSerialNumber, .settings = settings, .bBalancing = bBalancing});
        });
        QObject::connect(&m_events, &CCameraEvents::StatsChanged, [this](const std::vector<CameraStats>& cameras, const std::vector<PortLoad>& ports) {
            ExpectScreenThread();
            m_stats.push_back({.cameras = cameras, .ports = ports});
        });
        QObject::connect(&m_events, &CCameraEvents::BrightnessChanged, [this](const std::optional<CameraBrightness>& brightness) {
            ExpectScreenThread();
            m_brightness.push_back(brightness);
        });
        QObject::connect(&m_events, &CCameraEvents::CaptureChanged, [this](const std::optional<size_t>& capturingSetNumber) {
            ExpectScreenThread();
            m_setEvents.emplace_back(capturingSetNumber);
        });
        QObject::connect(&m_events, &CCameraEvents::SetsCleared, [this](const std::filesystem::path& folder) {
            ExpectScreenThread();
            m_setEvents.emplace_back(folder);
        });
        QObject::connect(&m_events, &CCameraEvents::SetAdded, [this](const SyncSet& set) {
            ExpectScreenThread();
            m_setEvents.emplace_back(set);
        });
        QObject::connect(&m_events, &CCameraEvents::NoticeChanged, [this](const std::optional<CameraNotice>& notice) {
            ExpectScreenThread();
            m_notices.push_back(notice);
        });
    }

    CCameraEvents m_events;
    std::vector<Roster> m_rosters;
    std::vector<Settings> m_settings;
    std::vector<Stats> m_stats;
    std::vector<std::optional<CameraBrightness>> m_brightness;
    std::vector<SetEvent> m_setEvents; ///< In the order in which the signals came
    std::vector<std::optional<CameraNotice>> m_notices;

private:
    void ExpectScreenThread() const
    {
        EXPECT_EQ(std::this_thread::get_id(), m_screenThread);
    }

    const std::thread::id m_screenThread = std::this_thread::get_id();
};

TEST_F(CCameraEventsTest, shouldTellTheListOnTheThreadOfTheWindow)
{
    const CameraRow row{.camera = CAMERA, .iPortNumber = 1, .status = CameraStatus::Connected, .bChecked = true, .format = CameraFormat{.iWidth = 1624, .iHeight = 1240, .kind = PixelKind::Mono8, .sPixelFormat = "Mono8", .bytesPerFrame = 2'013'760}};
    const CameraRow otherRow{.camera = OTHER_CAMERA, .iPortNumber = 2, .status = CameraStatus::Found, .bChecked = false, .format = std::nullopt};

    RunOnOtherThread([&] {
        m_events.OnRosterChanged({row, otherRow}, OTHER_CAMERA.sSerialNumber);
        m_events.OnRosterChanged({}, std::nullopt);
    });
    EXPECT_THAT(m_rosters, IsEmpty());

    QCoreApplication::processEvents();
    EXPECT_THAT(m_rosters, ElementsAre(AllOf(Field(&Roster::rows, ElementsAre(row, otherRow)), Field(&Roster::selectedSerialNumber, OTHER_CAMERA.sSerialNumber)),
                                       AllOf(Field(&Roster::rows, IsEmpty()), Field(&Roster::selectedSerialNumber, std::nullopt))));
}

TEST_F(CCameraEventsTest, shouldTellTheSettingsOnTheThreadOfTheWindow)
{
    CameraSettings color = MakeSettings(9.5);
    color.balance = WhiteBalance{.red = {.value = 24.0, .minimum = 0.0, .maximum = 255.0}, .blue = {.value = 31.0, .minimum = 0.0, .maximum = 255.0}};

    RunOnOtherThread([&] {
        m_events.OnSettingsChanged(CAMERA.sSerialNumber, color, true);
        m_events.OnSettingsChanged(OTHER_CAMERA.sSerialNumber, MakeSettings(20.0), false);
    });
    EXPECT_THAT(m_settings, IsEmpty());

    QCoreApplication::processEvents();
    EXPECT_THAT(m_settings, ElementsAre(AllOf(Field(&Settings::sSerialNumber, CAMERA.sSerialNumber), Field(&Settings::settings, color), Field(&Settings::bBalancing, true)),
                                        AllOf(Field(&Settings::sSerialNumber, OTHER_CAMERA.sSerialNumber), Field(&Settings::settings, MakeSettings(20.0)), Field(&Settings::bBalancing, false))));
}

TEST_F(CCameraEventsTest, shouldTellHowTheImagesArriveOnTheThreadOfTheWindow)
{
    RunOnOtherThread([&] {
        m_events.OnStats({{.sSerialNumber = CAMERA.sSerialNumber, .receivedPerSecond = 2.5, .lostCount = 7}},
                         {{.iPortNumber = 1, .megabitsPerSecond = 40.5, .limitMegabitsPerSecond = 1000.0}, {.iPortNumber = 2, .megabitsPerSecond = 8.0, .limitMegabitsPerSecond = std::nullopt}});
    });
    EXPECT_THAT(m_stats, IsEmpty());

    QCoreApplication::processEvents();
    ASSERT_EQ(m_stats.size(), 1);
    EXPECT_THAT(m_stats.front().cameras, ElementsAre(AllOf(Field(&CameraStats::sSerialNumber, CAMERA.sSerialNumber), Field(&CameraStats::receivedPerSecond, 2.5), Field(&CameraStats::lostCount, 7))));
    EXPECT_THAT(m_stats.front().ports, ElementsAre(AllOf(Field(&PortLoad::iPortNumber, 1), Field(&PortLoad::megabitsPerSecond, 40.5), Field(&PortLoad::limitMegabitsPerSecond, 1000.0)),
                                                   AllOf(Field(&PortLoad::iPortNumber, 2), Field(&PortLoad::megabitsPerSecond, 8.0), Field(&PortLoad::limitMegabitsPerSecond, std::nullopt))));
}

TEST_F(CCameraEventsTest, shouldTellTheBrightnessOnTheThreadOfTheWindow)
{
    Brightness brightness{.clippedShare = 0.25};
    brightness.shares.front() = 0.75;
    brightness.shares.back() = 0.25;

    RunOnOtherThread([&] {
        m_events.OnBrightness(CameraBrightness{.sSerialNumber = CAMERA.sSerialNumber, .brightness = brightness});
        m_events.OnBrightness(std::nullopt);
    });
    EXPECT_THAT(m_brightness, IsEmpty());

    QCoreApplication::processEvents();
    EXPECT_THAT(m_brightness, ElementsAre(Optional(AllOf(Field(&CameraBrightness::sSerialNumber, CAMERA.sSerialNumber),
                                                         Field(&CameraBrightness::brightness, AllOf(Field(&Brightness::shares, brightness.shares), Field(&Brightness::clippedShare, brightness.clippedShare))))),
                                          Eq(std::nullopt)));
}

TEST_F(CCameraEventsTest, shouldTellWhichSetIsCapturedOnTheThreadOfTheWindow)
{
    RunOnOtherThread([&] {
        m_events.OnCaptureChanged(3);
        m_events.OnCaptureChanged(std::nullopt);
    });
    EXPECT_THAT(m_setEvents, IsEmpty());

    QCoreApplication::processEvents();
    EXPECT_THAT(m_setEvents, ElementsAre(VariantWith<std::optional<size_t>>(Optional(3)), VariantWith<std::optional<size_t>>(Eq(std::nullopt))));
}

TEST_F(CCameraEventsTest, shouldTellTheNewFolderOnTheThreadOfTheWindow)
{
    RunOnOtherThread([&] { m_events.OnSetsCleared(FOLDER); });
    EXPECT_THAT(m_setEvents, IsEmpty());

    QCoreApplication::processEvents();
    EXPECT_THAT(m_setEvents, ElementsAre(VariantWith<std::filesystem::path>(FOLDER)));
}

TEST_F(CCameraEventsTest, shouldTellTheNewSetOnTheThreadOfTheWindow)
{
    RunOnOtherThread([&] { m_events.OnSetAdded(MakeSet(3)); });
    EXPECT_THAT(m_setEvents, IsEmpty());

    QCoreApplication::processEvents();
    EXPECT_THAT(m_setEvents, ElementsAre(VariantWith<SyncSet>(MakeSet(3))));
}

TEST_F(CCameraEventsTest, shouldTellACaptureInItsOrderAfterTheWindowWasBusy)
{
    // One thread takes the request, another one captures.
    RunOnOtherThread([&] { m_events.OnCaptureChanged(1); });
    RunOnOtherThread([&] {
        m_events.OnSetsCleared(FOLDER);
        m_events.OnSetAdded(MakeSet(1));
        m_events.OnCaptureChanged(std::nullopt);
    });

    QCoreApplication::processEvents();

    EXPECT_THAT(m_setEvents, ElementsAre(VariantWith<std::optional<size_t>>(Optional(1)), VariantWith<std::filesystem::path>(FOLDER), VariantWith<SyncSet>(MakeSet(1)), VariantWith<std::optional<size_t>>(Eq(std::nullopt))));
}

TEST_F(CCameraEventsTest, shouldTellTheNoticeOnTheThreadOfTheWindow)
{
    RunOnOtherThread([&] {
        m_events.OnNoticeChanged(ImagesNotReceived{.camera = CAMERA, .lostCount = 7});
        m_events.OnNoticeChanged(std::nullopt);
    });
    EXPECT_THAT(m_notices, IsEmpty());

    QCoreApplication::processEvents();
    EXPECT_THAT(m_notices, ElementsAre(Optional(VariantWith<ImagesNotReceived>(AllOf(Field(&ImagesNotReceived::camera, CAMERA), Field(&ImagesNotReceived::lostCount, 7)))), Eq(std::nullopt)));
}

TEST_F(CCameraEventsTest, shouldTellEveryChangeInItsOrderAfterTheWindowWasBusy)
{
    std::vector<double> sent;
    RunOnOtherThread([&] {
        for (int i = 1; i <= 100; ++i)
        {
            sent.push_back(i);
            m_events.OnSettingsChanged(CAMERA.sSerialNumber, MakeSettings(i), false);
        }
    });

    QCoreApplication::processEvents();

    std::vector<double> told;
    for (const Settings& settings : m_settings)
    {
        told.push_back(settings.settings.exposure.value);
    }
    EXPECT_EQ(told, sent);
}

TEST_F(CCameraEventsTest, shouldKeepTheOrderWhenTheWindowItselfRemovesANotice)
{
    RunOnOtherThread([&] { m_events.OnNoticeChanged(CameraLost{.camera = CAMERA}); });
    // A person presses the button of an older notice before the window heard of this one.
    m_events.OnNoticeChanged(std::nullopt);

    QCoreApplication::processEvents();

    EXPECT_THAT(m_notices, ElementsAre(Optional(VariantWith<CameraLost>(Field(&CameraLost::camera, CAMERA))), Eq(std::nullopt)));
}
