#include "CameraWorkspaceSetup.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

#include <QCoreApplication>
#include <QEvent>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTest>
#include <QVariantMap>
#include <opencv2/core.hpp>

#include "Brightness.h"
#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraFormat.h"
#include "CameraFrame.h"
#include "CameraNotice.h"
#include "CameraPreset.h"
#include "CameraSettings.h"
#include "CameraViewModel.h"
#include "CheckedCamera.h"
#include "FakeCameraNetwork.h"
#include "FakeCaptureStore.h"
#include "FakeImageReader.h"
#include "FakeLiveCamera.h"
#include "ICameraGateway.h"
#include "ICameraNetwork.h"
#include "IClock.h"
#include "ILiveCamera.h"
#include "ILogger.h"
#include "LocalTime.h"
#include "NetworkSurvey.h"
#include "NutImage.h"
#include "SetListModel.h"
#include "SyncSet.h"

using namespace Qt::StringLiterals;
using std::chrono::milliseconds;
using std::chrono::seconds;
using std::chrono::steady_clock;

static constexpr seconds GOAL_TIMEOUT{30};
static constexpr milliseconds IMAGE_INTERVAL{50}; ///< Time from one look at which images are due to the next
/** @brief Time that the images come early. The window counts them only when they are due, so it shows the right number also when this thread was busy for as long. */
static constexpr seconds HEAD_START{1};

// The cameras that stand for those of the mockup, in the order of the list: 2MP_1, 5MP_1, 5MP_2, 12MP_1 and the one that another program uses.
static const QString SMALL = u"SERIAL1"_s;
static const QString COLOR = u"SERIAL3"_s;
static const QString GREY = u"SERIAL5"_s;
static const QString LARGE = u"SERIAL6"_s;
static const std::string USED_ELSEWHERE = "SERIAL9";

// The sets of both kinds look the same, those of the cameras and those of `AddSet`.
static const std::filesystem::path SET_FOLDER = "/captures/2026-12-29_14-03-11";
static constexpr LocalTime SET_FOLDER_TIME{.iYear = 2026, .iMonth = 12, .iDay = 29, .iHour = 14, .iMinute = 3, .iSecond = 11, .iUtcOffsetMinutes = 540};
static constexpr int64_t SPREAD_NS = 340'000;

/**
 * @brief How a set for the tests of the list and the images looks.
 */
enum class SetKind
{
    Good,       ///< The cameras captured almost together
    Missing,    ///< The third camera was not connected
    Unmeasured, ///< The third camera followed no clock
    Late,       ///< The third camera captured too late
    Split,      ///< All cameras but the first two followed another clock
    Broken      ///< The image of the third camera cannot be read any more
};

void WaitOnScreen(const std::function<bool()>& isTrue, const char* pszGoal)
{
    // After the first goal that was missed, the next ones would only take time.
    if (!QTest::currentTestFailed())
    {
        QTest::qVerify(QTest::qWaitFor(isTrue, GOAL_TIMEOUT), pszGoal, "", __FILE__, __LINE__);
    }
}

std::optional<MockupState> FindMockupState(const QString& name)
{
    static const std::map<QString, MockupState> states{
        {u"camera-none"_s, MockupState::None},
        {u"camera-found"_s, MockupState::Found},
        {u"camera-grid"_s, MockupState::Grid},
        {u"camera-single"_s, MockupState::Single},
        {u"camera-sync"_s, MockupState::Sync},
        {u"camera-lost"_s, MockupState::Lost},
        {u"camera-dropped"_s, MockupState::Dropped},
        {u"camera-inspecting"_s, MockupState::Inspecting},
    };
    const auto found = states.find(name);
    return found == states.end() ? std::nullopt : std::optional{found->second};
}

/** @brief Look up a kind of set by the name that the QML tests give it. */
static std::optional<SetKind> FindSetKind(const QString& name)
{
    static const std::map<QString, SetKind> kinds{
        {u"good"_s, SetKind::Good},
        {u"missing"_s, SetKind::Missing},
        {u"unmeasured"_s, SetKind::Unmeasured},
        {u"late"_s, SetKind::Late},
        {u"split"_s, SetKind::Split},
        {u"broken"_s, SetKind::Broken},
    };
    const auto found = kinds.find(name);
    return found == kinds.end() ? std::nullopt : std::optional{found->second};
}

/** @brief Draw what a camera sees, which is a nut that is turned in another way for each camera. */
static cv::Mat DrawView(const std::string& sSerialNumber, const CameraFormat& format)
{
    // Less than what the camera has, so that the tests take less time. Nobody sees more in a window.
    constexpr int WIDTH = 800;
    const double number = sSerialNumber.back() - '0';
    NutImage nut;
    nut.size = {WIDTH, WIDTH * format.iHeight / format.iWidth};
    nut.center = cv::Point2d{nut.size.width / 2.0, nut.size.height / 2.0} + 25.0 * cv::Point2d{std::cos(number), std::sin(number)};
    nut.angle = 37.0 * number;
    nut.scale = 0.4 * nut.size.height / NUT_OUTER_RADIUS;
    if (format.kind == PixelKind::Bayer8)
    {
        nut.discolorations = {{.center = {55.0, 150.0}, .radius = 45.0}, {.center = {-150.0, 60.0}, .radius = 30.0}};
        return DrawNutImage(nut);
    }

    cv::Mat grey;
    cv::extractChannel(DrawNutImage(nut), grey, 1);
    return grey;
}

/** @brief Make what a person saved before, which is two presets for every model but the smaller color camera. */
static std::vector<CCameraPreset> MakePresets()
{
    static constexpr LocalTime SAVED_AT{.iYear = 2026, .iMonth = 12, .iDay = 27, .iHour = 12, .iMinute = 40, .iUtcOffsetMinutes = 540};
    const PresetData grey{.sModel = "MODEL-1M", .sName = "금속 부품 · 기본", .exposureMs = 8.0, .gainDb = 0.0, .iFramesPerSecond = 12, .balance = std::nullopt, .savedAt = SAVED_AT};
    PresetData large = grey;
    large.sModel = "MODEL-5M";
    large.iFramesPerSecond = 3;
    PresetData color = grey;
    color.sModel = "MODEL-12C";
    color.iFramesPerSecond = 1;
    color.balance = {.red = 24.0, .blue = 94.0};

    std::vector<CCameraPreset> presets;
    for (PresetData data : {grey, large, color})
    {
        presets.push_back(CCameraPreset::Create(data).value());
        data.sName = "금속 부품 · 밝게";
        data.exposureMs = 16.0;
        data.gainDb = 6.0;
        presets.push_back(CCameraPreset::Create(std::move(data)).value());
    }

    return presets;
}

/** @brief Get what a search finds, in which the four cameras share a port as in the mockup. */
static NetworkSurvey GetMockupSurvey()
{
    NetworkSurvey survey = CFakeCameraNetwork::GetSurvey();
    const auto find = [&survey](const QString& serial) { return std::ranges::find(survey.cameras, serial.toStdString(), [](const FoundCamera& found) { return found.camera.sSerialNumber; }); };
    find(LARGE)->sPortId = find(SMALL)->sPortId;
    return survey;
}

/** @brief Find every camera in the order of the list. */
static std::vector<FoundCamera> GetSortedCameras()
{
    std::vector<FoundCamera> cameras = CFakeCameraNetwork::GetSurvey().cameras;
    std::ranges::sort(cameras, {}, [](const FoundCamera& found) { return found.camera.sSerialNumber; });
    return cameras;
}

/** @brief Tell the shape and the colors of the images of a camera, which the camera itself tells only while it is connected. */
static const CameraFormat& GetSetFormat(const CameraDescriptor& camera)
{
    static const std::map<std::string, CameraFormat> formats{
        {"MODEL-1M", {.iWidth = 1440, .iHeight = 1080, .kind = PixelKind::Mono8}},
        {"MODEL-5M", {.iWidth = 2448, .iHeight = 2048, .kind = PixelKind::Mono8}},
        {"MODEL-5C", {.iWidth = 2448, .iHeight = 2048, .kind = PixelKind::Bayer8}},
        {"MODEL-12C", {.iWidth = 4096, .iHeight = 3000, .kind = PixelKind::Bayer8}},
    };
    return formats.at(camera.sModelName);
}

/** @brief Make the time of a set, which is the one of the mockup for the third set. */
static LocalTime GetSetTime(size_t number)
{
    constexpr size_t SECONDS_PER_MINUTE = 60;
    const size_t second = 12 + 7 * (number - 1);
    return {.iYear = 2026, .iMonth = 12, .iDay = 29, .iHour = 14, .iMinute = 3 + static_cast<int>(second / SECONDS_PER_MINUTE), .iSecond = static_cast<int>(second % SECONDS_PER_MINUTE), .iUtcOffsetMinutes = 540, .iMillisecond = 412};
}

/** @brief Make a set in which every second camera captured 0.34 ms after the others. */
static SyncSet MakeSet(size_t number, const std::vector<FoundCamera>& cameras, SetKind kind)
{
    constexpr double EXPOSURE_MS = 8.0;
    constexpr int64_t EXPOSURE_END_NS = 1'798'866'206'420'345'601;

    SyncSet set{.number = number, .requestedAt = GetSetTime(number), .shots = {}};
    for (const FoundCamera& found : cameras)
    {
        const size_t index = set.shots.size();
        const std::filesystem::path file = SET_FOLDER / GetCameraName(found.camera) / std::format("{}-{}.bmp", found.camera.sSerialNumber, number);
        set.shots.push_back({.camera = found.camera, .image = file, .missing = std::nullopt, .clockNumber = kind == SetKind::Split && index >= 2 ? 2 : 1, .cameraTimeNs = EXPOSURE_END_NS + (index % 2 == 0 ? 0 : SPREAD_NS), .exposureMs = EXPOSURE_MS, .gainDb = 0.0});
    }

    if (kind == SetKind::Missing)
    {
        set.shots.at(2) = {.camera = cameras.at(2).camera, .image = {}, .missing = MissingReason::NotConnected, .clockNumber = std::nullopt, .cameraTimeNs = std::nullopt, .exposureMs = std::nullopt, .gainDb = std::nullopt};
    }
    else if (kind == SetKind::Unmeasured)
    {
        set.shots.at(2).clockNumber.reset();
        set.shots.at(2).cameraTimeNs.reset();
    }
    else if (kind == SetKind::Late)
    {
        set.shots.at(2).cameraTimeNs = EXPOSURE_END_NS + 1'200'000;
    }

    return set;
}

/** @brief Get how a camera answers a signal, which is late for every third one and so for two of the four. */
static SignalAnswer GetSignalAnswer(const std::string& sSerialNumber)
{
    return {.lateness = std::chrono::nanoseconds{(sSerialNumber.back() - '0') % 3 == 0 ? SPREAD_NS : 0}};
}

namespace
{
/**
 * @brief A clock that goes on only when somebody asks it, so that the sets of the cameras have the times of `GetSetTime`.
 */
class CSetClock final : public IClock
{
public:
    [[nodiscard]] LocalTime Now() const override
    {
        // The first one asks for the name of the folder, and every other one for the time of a set as long as there is only that folder.
        const size_t earlierCount = m_questionCount++;
        return earlierCount == 0 ? SET_FOLDER_TIME : GetSetTime(earlierCount);
    }

private:
    mutable std::atomic<size_t> m_questionCount = 0;
};

/**
 * @brief The cameras on the ports of `GetMockupSurvey`, which the signals of a `CFakeCameraNetwork` know nothing about.
 */
class CMockupNetwork final : public ICameraNetwork
{
public:
    /**
     * @param network Has the cameras; must outlive this object.
     */
    explicit CMockupNetwork(CFakeCameraNetwork& network)
        : m_network{network}
    {
    }

    [[nodiscard]] std::expected<NetworkSurvey, CameraError> Find(milliseconds timeout, std::stop_token stopToken) override
    {
        return m_network.Find(timeout, std::move(stopToken));
    }

    [[nodiscard]] std::expected<std::unique_ptr<ILiveCamera>, CameraError> Open(const CameraDescriptor& camera, milliseconds timeout, std::stop_token stopToken) override
    {
        return m_network.Open(camera, timeout, std::move(stopToken));
    }

    [[nodiscard]] std::expected<void, CameraError> SendSignals(std::span<const std::string> portIds, const SignalHandler& onSending) override
    {
        const steady_clock::time_point sentAt = steady_clock::now();
        onSending(sentAt);
        for (const FoundCamera& found : GetMockupSurvey().cameras)
        {
            if (std::ranges::contains(portIds, found.sPortId))
            {
                m_network.GetCamera(found.camera.sSerialNumber).ReceiveSignal(sentAt, EXPOSURE_START_NS);
            }
        }

        return {};
    }

private:
    static constexpr int64_t EXPOSURE_START_NS = 1'798'866'206'412'345'601; ///< The same for every set, because only the differences within one are shown

    CFakeCameraNetwork& m_network;
};
} // namespace

/** @brief Change the value of a setting, but not its range, as if another program had done it. */
static void ChangeValue(CFakeLiveCamera& camera, CameraSetting setting, double value)
{
    SettingValue changed = camera.GetValue(setting);
    changed.value = value;
    camera.SetValue(setting, changed);
}

CCameraWorkspaceSetup::CCameraWorkspaceSetup(const IClock& clock, ILogger& logger, CFakeImageReader& imageFiles, const std::filesystem::path& logFile)
    : m_imageFiles{imageFiles},
      m_logFile{logFile},
      m_pSetNetwork{std::make_unique<CMockupNetwork>(m_network)},
      m_pSetClock{std::make_unique<CSetClock>()},
      m_notices{m_events, logger},
      m_link{m_roster, m_notices, m_network, {.settings = m_events, .frames = m_frames}, logger},
      m_tuning{m_roster, m_presets, m_notices, clock, logger},
      m_setCapture{m_roster, m_notices, m_events, {.network = *m_pSetNetwork, .store = m_captureStore, .records = m_setRecords, .clock = *m_pSetClock, .logger = logger}},
      m_gateway{m_network, m_roster, m_notices, logger},
      m_cameraThread{logger},
      m_linkThread{logger},
      m_settings{m_cameraThread, m_tuning, m_notices, m_events, logFile}
{
    m_presetRepository.SetLoadResult(MakePresets());
    connect(&m_events, &CCameraEvents::RosterChanged, this, &CCameraWorkspaceSetup::ShowRows);
    connect(&m_events, &CCameraEvents::StatsChanged, this, [this](const std::vector<CameraStats>& cameras, const std::vector<PortLoad>&) {
        m_stats = cameras;
        ++m_iLooks;
    });
    connect(&m_events, &CCameraEvents::SetAdded, this, &CCameraWorkspaceSetup::KeepSetImages);
    connect(&m_events, &CCameraEvents::CaptureChanged, this, [this](const std::optional<size_t>& capturingSetNumber) { m_iEndedCaptures += capturingSetNumber ? 0 : 1; });
    m_imageTimer.setInterval(IMAGE_INTERVAL);
    connect(&m_imageTimer, &QTimer::timeout, this, [this] { SendImages(steady_clock::now() + HEAD_START); });
}

CFakeCameraNetwork& CCameraWorkspaceSetup::GetNetwork() noexcept
{
    return m_network;
}

CFakeCaptureStore& CCameraWorkspaceSetup::GetCaptureStore() noexcept
{
    return m_captureStore;
}

ICameraGateway& CCameraWorkspaceSetup::GetGateway() noexcept
{
    return m_gateway;
}

CCameraDeskViewModel* CCameraWorkspaceSetup::GetDesk() noexcept
{
    return m_desk ? &*m_desk : nullptr;
}

CSetListModel* CCameraWorkspaceSetup::GetSets() noexcept
{
    return &m_sets;
}

void CCameraWorkspaceSetup::PrepareState(MockupState state)
{
    const NetworkSurvey survey = GetMockupSurvey();
    m_network.SetFindResult(state == MockupState::None ? NetworkSurvey{} : survey);

    for (const FoundCamera& found : survey.cameras)
    {
        const std::string& sSerialNumber = found.camera.sSerialNumber;
        CFakeLiveCamera& camera = m_network.GetCamera(sSerialNumber);
        ChangeValue(camera, CameraSetting::Exposure, 8.0);
        // Cameras agree on a clock with those on the same port.
        camera.SetClock(found.sPortId);
        camera.SetSignalAnswer(GetSignalAnswer(sSerialNumber));
    }
    m_network.GetCamera(USED_ELSEWHERE).SetInUse(true);

    if (state == MockupState::Single)
    {
        CFakeLiveCamera& large = m_network.GetCamera(LARGE.toStdString());
        ChangeValue(large, CameraSetting::Exposure, 9.5);
        ChangeValue(large, CameraSetting::BalanceRed, 0.0);
        ChangeValue(large, CameraSetting::BalanceBlue, 0.0);
    }
}

void CCameraWorkspaceSetup::StartUp(CCameraViewModel& cameras)
{
    m_pCameras = &cameras;
    m_desk.emplace(m_cameraThread, m_linkThread,
                   CameraDeskUseCases{.link = m_link, .roster = m_roster, .watch = m_watch, .tuning = m_tuning, .setCapture = m_setCapture, .notices = m_notices},
                   CameraDeskParts{.events = m_events, .cameras = cameras, .list = m_list, .cells = m_cells, .settings = m_settings, .sets = m_sets, .notice = m_notice, .frames = m_frames},
                   m_logFile);
    m_desk->StartUp();
    m_imageTimer.start();
}

void CCameraWorkspaceSetup::EnterState(MockupState state)
{
    if (state == MockupState::None || state == MockupState::Found)
    {
        return;
    }

    const bool bDropped = state == MockupState::Dropped;
    // The window shows the average of two seconds, so no image may come before the camera has its frame rate.
    m_imageTimer.stop();
    Check({SMALL, COLOR, GREY, LARGE});
    if (bDropped)
    {
        ChangeFrameRate(LARGE, 8);
    }
    m_imageTimer.start();

    m_desk->Select(bDropped || state == MockupState::Single ? LARGE : SMALL);
    WaitForImages();
    if (bDropped)
    {
        SetLostCount(LARGE, 37);
    }
    else if (state == MockupState::Lost)
    {
        PullCable(GREY);
    }
    else if (state == MockupState::Sync)
    {
        constexpr int SET_COUNT = 3;
        for (int iCaptured = 0; iCaptured < SET_COUNT; ++iCaptured)
        {
            CaptureSet();
        }
        WaitForImages();
        m_sets.View(SET_COUNT - 1);
    }
}

void CCameraWorkspaceSetup::WaitForImages()
{
    WaitOnScreen([this] { return AreImagesShown(); }, "the window shows the images of every connected camera");
}

void CCameraWorkspaceSetup::BeginShutdown()
{
    m_imageTimer.stop();
    m_desk->BeginShutdown();
    m_cameraThread.RequestStop();
    m_linkThread.RequestStop();
}

void CCameraWorkspaceSetup::FinishShutdown()
{
    m_cameraThread.Shutdown();
    m_linkThread.Shutdown();
    m_desk.reset();
}

void CCameraWorkspaceSetup::Connect(const QStringList& serials)
{
    Check(serials);
    WaitForImages();
}

void CCameraWorkspaceSetup::PullCable(const QString& serial)
{
    Stream* const pStream = FindStream(serial);
    if (pStream == nullptr)
    {
        return;
    }

    pStream->bPlugged = false;
    m_network.GetCamera(serial.toStdString()).SetResponding(false);

    // What `CCameraWatch` does when the time is over. It cannot be told that it is, because the other cameras would need images from that time too.
    const auto lose = [this](const CCheckedCamera& camera) {
        m_roster.MarkLost(camera.GetCamera().sSerialNumber, steady_clock::now());
        m_notices.Show(CameraLost{.camera = camera.GetCamera()}, "the cable is out");
    };
    m_cameraThread.Post([this, sSerialNumber = serial.toStdString(), lose](const std::stop_token&) { m_roster.Use(sSerialNumber, lose); }, [] {});
    WaitOnScreen([this, serial] { return HasStatus(serial, CameraStatus::Lost); }, "the camera is lost");
    WaitForImages();
}

void CCameraWorkspaceSetup::SendGrey(const QString& serial, int iLevel)
{
    Stream* const pStream = FindStream(serial);
    if (pStream == nullptr)
    {
        return;
    }

    pStream->image = cv::Mat{pStream->image.size(), pStream->image.type(), cv::Scalar::all(iLevel)};
    SendNext(serial.toStdString(), *pStream);
    QCoreApplication::sendPostedEvents(&m_frames, QEvent::MetaCall);

    constexpr int BRIGHTEST = 255;
    constexpr int LEVELS_PER_BIN = (BRIGHTEST + 1) / static_cast<int>(Brightness::BIN_COUNT);
    const auto isMeasured = [this, serial, iLevel] {
        return m_desk->GetSelectedSerial() != serial || (m_settings.GetHistogram().value(iLevel / LEVELS_PER_BIN) == 1.0 && m_settings.IsClippedHigh() == (iLevel == BRIGHTEST));
    };
    WaitOnScreen(isMeasured, "the brightness of the grey image is measured");
}

void CCameraWorkspaceSetup::SetFrameRate(const QString& serial, int iFramesPerSecond)
{
    ChangeFrameRate(serial, iFramesPerSecond);
    WaitForImages();
}

void CCameraWorkspaceSetup::SetLostCount(const QString& serial, int iCount)
{
    m_network.GetCamera(serial.toStdString()).SetLostFrameCount(static_cast<uint64_t>(iCount));
    // The camera thread may be past this camera in the look that it takes now, but not in the one after it.
    WaitOnScreen([this, iLooks = m_iLooks + 2] { return m_iLooks >= iLooks; }, "the missed images are counted");
}

void CCameraWorkspaceSetup::SetInUse(const QString& serial, bool bInUse)
{
    m_network.GetCamera(serial.toStdString()).SetInUse(bInUse);
    m_pCameras->Find();
    const auto isFound = [this, serial, bInUse] { return !m_pCameras->IsSearching() && HasStatus(serial, bInUse ? CameraStatus::InUse : CameraStatus::Found); };
    WaitOnScreen(isFound, "the search has found whether the camera is in use");
}

void CCameraWorkspaceSetup::SetBalanceEnds(const QString& serial, bool bEnds)
{
    m_network.GetCamera(serial.toStdString()).SetBalanceEnds(bEnds);
}

void CCameraWorkspaceSetup::SetPresetsSavable(bool bSavable)
{
    m_presetRepository.SetSaveResult(bSavable ? std::expected<void, std::string>{} : std::unexpected{std::string{"no space left"}});
}

QVariantMap CCameraWorkspaceSetup::GetValues(const QString& serial)
{
    const CFakeLiveCamera& camera = m_network.GetCamera(serial.toStdString());
    return {
        {"exposure", camera.GetValue(CameraSetting::Exposure).value},
        {"gain", camera.GetValue(CameraSetting::Gain).value},
        {"frameRate", camera.GetValue(CameraSetting::FrameRate).value},
        {"red", camera.GetValue(CameraSetting::BalanceRed).value},
        {"blue", camera.GetValue(CameraSetting::BalanceBlue).value},
    };
}

void CCameraWorkspaceSetup::CaptureSet()
{
    const int iEndedCaptures = m_iEndedCaptures + 1;
    m_desk->CaptureSet();
    WaitOnScreen([this, iEndedCaptures] { return m_iEndedCaptures >= iEndedCaptures; }, "the capture of the set is over");
}

void CCameraWorkspaceSetup::SetImageArrives(const QString& serial, bool bArrives)
{
    const std::string sSerialNumber = serial.toStdString();
    m_network.GetCamera(sSerialNumber).SetSignalAnswer(bArrives ? std::optional{GetSignalAnswer(sSerialNumber)} : std::nullopt);
}

void CCameraWorkspaceSetup::AddSet(const QString& kind)
{
    const std::optional<SetKind> wanted = FindSetKind(kind);
    if (!QTest::qVerify(wanted.has_value(), "there is a set of this kind", qPrintable(kind), __FILE__, __LINE__))
    {
        return;
    }

    std::vector<FoundCamera> cameras = GetSortedCameras();
    std::erase_if(cameras, [](const FoundCamera& found) { return !QStringList{SMALL, COLOR, GREY, LARGE}.contains(QString::fromStdString(found.camera.sSerialNumber)); });
    FinishCapture(cameras, *wanted);
}

void CCameraWorkspaceSetup::AddSetOf(int iCameraCount)
{
    std::vector<FoundCamera> cameras = GetSortedCameras();
    cameras.resize(static_cast<size_t>(iCameraCount));
    FinishCapture(cameras, SetKind::Good);
}

void CCameraWorkspaceSetup::AddSets(int iCount)
{
    for (int iAdded = 0; iAdded < iCount; ++iAdded)
    {
        AddSet(u"good"_s);
    }
}

void CCameraWorkspaceSetup::ClearSets()
{
    m_events.OnCaptureChanged(1);
    m_events.OnSetsCleared(SET_FOLDER);
    m_events.OnCaptureChanged(std::nullopt);
    QCoreApplication::sendPostedEvents(&m_events, QEvent::MetaCall);
}

void CCameraWorkspaceSetup::ShowRows(const std::vector<CameraRow>& rows)
{
    m_rows = rows;
    // The next connection of a camera without a check counts its images from the beginning, but a lost or lent camera goes on where it was.
    for (const CameraRow& row : m_rows)
    {
        if (!row.bChecked)
        {
            std::erase_if(m_stats, [&row](const CameraStats& camera) { return camera.sSerialNumber == row.camera.sSerialNumber; });
            m_streams[row.camera.sSerialNumber].nextAt = {};
        }
    }
}

CCameraWorkspaceSetup::Stream* CCameraWorkspaceSetup::FindStream(const QString& serial)
{
    Stream& stream = m_streams[serial.toStdString()];
    const bool bSending = !stream.image.empty();
    QTest::qVerify(bSending, "the camera has sent images", qPrintable(serial), __FILE__, __LINE__);
    return bSending ? &stream : nullptr;
}

void CCameraWorkspaceSetup::SendImages(steady_clock::time_point until)
{
    for (const CameraRow& row : m_rows)
    {
        if (row.status != CameraStatus::Connected)
        {
            continue;
        }

        const std::string& sSerialNumber = row.camera.sSerialNumber;
        Stream& stream = m_streams[sSerialNumber];
        if (stream.image.empty())
        {
            stream.image = DrawView(sSerialNumber, *row.format);
        }
        // Also the images that the window averages now, as if the camera had been sending them before it was connected.
        stream.nextAt = std::max(stream.nextAt, steady_clock::now() - CCameraWatch::RATE_WINDOW);
        while (stream.bPlugged && stream.nextAt <= until)
        {
            if (!SendNext(sSerialNumber, stream))
            {
                // It captures a set. The images that are due follow after that, so that the window soon shows the right number again.
                break;
            }
        }
    }
}

bool CCameraWorkspaceSetup::SendNext(const std::string& sSerialNumber, Stream& stream)
{
    if (!m_network.GetCamera(sSerialNumber).SendFrame({.image = stream.image, .receivedAt = stream.nextAt}))
    {
        return false;
    }

    stream.nextAt += std::chrono::duration_cast<steady_clock::duration>(std::chrono::duration<double>{1.0 / GetFrameRate(sSerialNumber)});
    return true;
}

void CCameraWorkspaceSetup::Check(const QStringList& serials)
{
    for (const QString& serial : serials)
    {
        m_desk->Check(serial, true);
    }

    const auto areConnected = [this, serials] { return std::ranges::all_of(serials, [this](const QString& serial) { return HasStatus(serial, CameraStatus::Connected); }); };
    WaitOnScreen(areConnected, "the cameras are connected");
}

void CCameraWorkspaceSetup::ChangeFrameRate(const QString& serial, int iFramesPerSecond)
{
    const std::string sSerialNumber = serial.toStdString();
    m_cameraThread.Post([this, sSerialNumber, iFramesPerSecond](const std::stop_token&) { m_tuning.Set(sSerialNumber, CameraSetting::FrameRate, iFramesPerSecond, std::chrono::steady_clock::now()); }, [] {});
    WaitOnScreen([this, sSerialNumber, iFramesPerSecond] { return GetFrameRate(sSerialNumber) == iFramesPerSecond; }, "the camera has its frame rate");
}

bool CCameraWorkspaceSetup::AreImagesShown()
{
    size_t connectedCount = 0;
    for (const CameraRow& row : m_rows)
    {
        if (row.status != CameraStatus::Connected)
        {
            continue;
        }

        ++connectedCount;
        const auto stats = std::ranges::find(m_stats, row.camera.sSerialNumber, &CameraStats::sSerialNumber);
        if (stats == m_stats.end() || std::abs(stats->receivedPerSecond - GetFrameRate(row.camera.sSerialNumber)) > 0.01)
        {
            return false;
        }
    }

    // There are more as long as the window has not heard of the end of a connection.
    return m_stats.size() == connectedCount && (!m_settings.CanChange() || !m_settings.GetHistogram().isEmpty());
}

bool CCameraWorkspaceSetup::HasStatus(const QString& serial, CameraStatus status) const
{
    return std::ranges::any_of(m_rows, [sSerialNumber = serial.toStdString(), status](const CameraRow& row) { return row.camera.sSerialNumber == sSerialNumber && row.status == status; });
}

double CCameraWorkspaceSetup::GetFrameRate(const std::string& sSerialNumber)
{
    return m_network.GetCamera(sSerialNumber).GetValue(CameraSetting::FrameRate).value;
}

void CCameraWorkspaceSetup::FinishCapture(const std::vector<FoundCamera>& cameras, SetKind kind)
{
    const SyncSet set = MakeSet(static_cast<size_t>(m_sets.rowCount()) + 1, cameras, kind);
    m_events.OnCaptureChanged(set.number);
    if (set.number == 1)
    {
        m_events.OnSetsCleared(SET_FOLDER);
    }
    m_events.OnSetAdded(set);
    m_events.OnCaptureChanged(std::nullopt);
    QCoreApplication::sendPostedEvents(&m_events, QEvent::MetaCall);

    if (kind == SetKind::Broken)
    {
        m_imageFiles.RemoveImage(set.shots.at(2).image);
    }
}

void CCameraWorkspaceSetup::KeepSetImages(const SyncSet& set)
{
    for (const SetShot& shot : set.shots)
    {
        if (!shot.missing)
        {
            m_imageFiles.SetImage(shot.image, GetSetImage(shot.camera));
        }
    }
}

const cv::Mat& CCameraWorkspaceSetup::GetSetImage(const CameraDescriptor& camera)
{
    const std::string& sSerialNumber = camera.sSerialNumber;
    cv::Mat& image = m_setImages[sSerialNumber];
    if (image.empty())
    {
        image = DrawView(sSerialNumber, GetSetFormat(camera));
        cv::add(image, cv::Scalar::all(SET_BRIGHTNESS_STEP * (sSerialNumber.back() - '1')), image);
    }

    return image;
}
