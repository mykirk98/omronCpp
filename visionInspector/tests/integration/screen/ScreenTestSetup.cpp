#include "ScreenTestSetup.h"

#include <chrono>
#include <cmath>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <format>
#include <memory>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QInputMethodEvent>
#include <QList>
#include <QObject>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTest>
#include <QTextDocument>
#include <QTextDocumentFragment>
#include <QUrl>
#include <QVariant>
#include <QVariantMap>
#include <Qt>
#include <QtEnvironmentVariables>
#include <QtQuickTest>
#include <opencv2/core.hpp>
#include <opencv2/core/types.hpp>

#include "CameraDescriptor.h"
#include "CameraDeskViewModel.h"
#include "CameraError.h"
#include "CameraFrame.h"
#include "CameraSearch.h"
#include "CameraViewModel.h"
#include "CameraWorkspaceSetup.h"
#include "CurrentBasis.h"
#include "DatasetInspection.h"
#include "FakeCameraNetwork.h"
#include "FakeCaptureStore.h"
#include "FakeLight.h"
#include "FakeLiveCamera.h"
#include "FakeReferenceRepository.h"
#include "FakeResultWriter.h"
#include "FakeSettingsRepository.h"
#include "FolderSelection.h"
#include "ICameraGateway.h"
#include "IClock.h"
#include "IImageFolder.h"
#include "IImageReader.h"
#include "ILogger.h"
#include "ImageProvider.h"
#include "InspectionItem.h"
#include "InspectionListModel.h"
#include "InspectionResult.h"
#include "InspectionSession.h"
#include "InspectorViewModel.h"
#include "JobThread.h"
#include "LiveCapture.h"
#include "LocalTime.h"
#include "Mode.h"
#include "NetworkSurvey.h"
#include "NoticeViewModel.h"
#include "NutImage.h"
#include "NutReference.h"
#include "PathText.h"
#include "Reference.h"
#include "ReferenceCreation.h"
#include "ReferenceInfo.h"
#include "ReferenceShelf.h"
#include "ReferenceViewModel.h"
#include "Reinspection.h"
#include "ResultExport.h"
#include "SampleItems.h"
#include "SelectionViewModel.h"
#include "Settings.h"
#include "SettingsKeeper.h"
#include "Startup.h"
#include "StorageFailure.h"
#include "Workspace.h"
#include "WorkspaceViewModel.h"

static const std::filesystem::path LOG_FILE = "/home/inspector/Documents/VisionInspector/logs/2026-12-28-01.log";

namespace
{
/**
 * @brief What the program of a test uses in place of files and the clock of the computer.
 */
struct ProgramPorts
{
    const IImageFolder& lister;                        ///< Lists the files of image folders
    const IImageReader& reader;                        ///< Reads images to inspect and to make a reference from
    const IClock& clock;                               ///< Tells the time
    ICameraGateway& gateway;                           ///< Finds the cameras and connects to them, in a program with the camera SDK
    std::vector<std::string>& cameraCalls;             ///< Collects what the light and the disk of a capture are asked for
    ILogger& logger;                                   ///< Collects the log
    CCameraWorkspaceSetup* pCameraWorkspace = nullptr; ///< Camera workspace that shares the cameras of `gateway`, or `nullptr` without one
};

/**
 * @brief References that a person made the last time, or nothing for none.
 */
struct LastReferences
{
    std::optional<CReference> dataset; ///< For the dataset mode
    std::optional<CReference> live;    ///< For the live mode
};

/**
 * @brief An image of a nut in the folder that a test inspects.
 */
struct TestImage
{
    std::string sName;           ///< Path in the image folder
    std::optional<NutImage> nut; ///< How the image looks, or nothing when it cannot be read
};
} // namespace

/**
 * @brief The whole program without its window and its files, put together as `main.cpp` does.
 */
class CTestProgram final
{
public:
    /**
     * @param ports Must outlive this object.
     * @param settings What a person left the last time, or nothing at the very first start.
     * @param references References that a person left.
     * @param bCameraSdk Whether the program was built with the camera SDK.
     */
    CTestProgram(const ProgramPorts& ports, const std::optional<Settings>& settings, const LastReferences& references, bool bCameraSdk)
        : m_ports{ports},
          m_bCameraSdk{bCameraSdk}
    {
        m_settingsRepository.SetLoadResult(settings);
        m_referenceRepository.SetLoadResult(Mode::Dataset, references.dataset);
        m_referenceRepository.SetLoadResult(Mode::Live, references.live);
    }

    ~CTestProgram()
    {
        // The jobs use the other members, so they end first, in the order of `main.cpp`: every thread is stopped before the first one is waited for.
        if (m_ports.pCameraWorkspace != nullptr)
        {
            m_ports.pCameraWorkspace->BeginShutdown();
        }
        m_jobThread.RequestStop();
        m_searchThread.RequestStop();

        m_jobThread.Shutdown();
        m_searchThread.Shutdown();
        if (m_ports.pCameraWorkspace != nullptr)
        {
            m_ports.pCameraWorkspace->FinishShutdown();
        }
    }

    CTestProgram(const CTestProgram&) = delete;
    CTestProgram& operator=(const CTestProgram&) = delete;
    CTestProgram(CTestProgram&&) = delete;
    CTestProgram& operator=(CTestProgram&&) = delete;

    /** @brief Load what a person left the last time. */
    void StartUp()
    {
        if (m_ports.pCameraWorkspace != nullptr)
        {
            m_ports.pCameraWorkspace->StartUp(m_cameras);
        }
        m_inspector.StartUp();
    }

    /** @brief Tell whether the program shows the camera workspace that a person left, after the search for cameras that begins with it. */
    [[nodiscard]] bool HasOpenedCameraWorkspace() const
    {
        return m_workspace.IsCamera() && !m_cameras.IsSearching();
    }

    /** @brief Press the start button of the inspection workspace. */
    void StartInspection()
    {
        m_inspector.Start();
    }

    /** @brief Count the images in the list of the live mode. */
    [[nodiscard]] size_t CountCaptures() const
    {
        return m_liveList.GetItems().size();
    }

    /** @brief Get what the window needs, by the names of its properties. */
    [[nodiscard]] QVariantMap GetWindowProperties()
    {
        QVariantMap properties{
            {"cameras", QVariant::fromValue(&m_cameras)},
            {"inspector", QVariant::fromValue(&m_inspector)},
            {"notice", QVariant::fromValue(&m_notice)},
            {"reference", QVariant::fromValue(&m_reference)},
            {"selection", QVariant::fromValue(&m_selection)},
            {"workspace", QVariant::fromValue(&m_workspace)},
        };
        if (m_ports.pCameraWorkspace != nullptr)
        {
            properties.insert("cameraDesk", QVariant::fromValue(m_ports.pCameraWorkspace->GetDesk()));
        }

        return properties;
    }

    /** @brief Choose what comes of saving the results from now on: the full path of the file, or why there is none. */
    void SetWriteResult(const std::expected<std::filesystem::path, StorageFailure>& result)
    {
        m_writer.SetWriteResult(result);
    }

private:
    const ProgramPorts m_ports;
    const bool m_bCameraSdk;
    CFakeSettingsRepository m_settingsRepository;
    CFakeReferenceRepository m_referenceRepository;
    CFakeResultWriter m_writer;

    CSettingsKeeper m_settings{m_settingsRepository, m_ports.logger};
    CReferenceShelf m_references{m_referenceRepository, m_ports.logger};
    const CCurrentBasis m_basis{Mode::Dataset, m_references, m_settings};
    const CCurrentBasis m_liveBasis{Mode::Live, m_references, m_settings};
    CInspectionListModel m_list;
    CInspectionListModel m_liveList;
    CInspectionSession m_session{m_list};
    CInspectionSession m_liveSession{m_liveList};
    CStartup m_startup{m_settings, m_references, m_session, StartupPorts{.lister = m_ports.lister, .logger = m_ports.logger}, m_bCameraSdk};
    CFolderSelection m_folderSelection{m_ports.lister, m_session, m_settings, m_ports.logger};
    CDatasetInspection m_inspection{m_session, m_basis, m_ports.reader, m_ports.logger};
    CReinspection m_reinspection{m_session, m_basis, m_ports.reader, m_ports.logger};
    CReinspection m_liveReinspection{m_liveSession, m_liveBasis, m_ports.reader, m_ports.logger};
    CResultExport m_export{m_session, m_writer, m_ports.clock, m_ports.logger};
    CResultExport m_liveExport{m_liveSession, m_writer, m_ports.clock, m_ports.logger};
    CReferenceCreation m_creation{m_ports.lister, m_ports.reader, m_references, m_ports.clock, m_ports.logger};
    CCameraSearch m_cameraSearch{m_ports.gateway, m_ports.logger};
    CFakeLight m_light{m_ports.cameraCalls};
    CFakeCaptureStore m_captureStore{m_ports.cameraCalls};
    CLiveCapture m_liveCapture{m_liveSession, m_liveBasis, {.camera = m_ports.gateway, .light = m_light, .store = m_captureStore, .clock = m_ports.clock, .logger = m_ports.logger}};
    const InspectorUseCases m_useCases{.startup = m_startup, .folderSelection = m_folderSelection, .datasetInspection = m_inspection, .pLiveCapture = m_bCameraSdk ? &m_liveCapture : nullptr, .datasetReinspection = m_reinspection, .liveReinspection = m_liveReinspection, .datasetExport = m_export, .liveExport = m_liveExport, .settings = m_settings};

    CJobThread m_jobThread{m_ports.logger};
    CJobThread m_searchThread{m_ports.logger};
    CSelectionViewModel m_selection{m_list};
    CNoticeViewModel m_notice;
    CCameraViewModel m_cameras{m_jobThread, m_searchThread, {.pSearch = m_bCameraSdk ? &m_cameraSearch : nullptr, .settings = m_settings}, m_notice, LOG_FILE};
    CReferenceViewModel m_reference{m_jobThread, m_creation, LOG_FILE};
    CWorkspaceViewModel m_workspace{m_jobThread, m_settings, m_cameras, m_bCameraSdk};
    CInspectorViewModel m_inspector{m_jobThread, m_useCases, {.datasetList = m_list, .liveList = m_liveList, .selection = m_selection, .notice = m_notice, .cameras = m_cameras, .reference = m_reference, .workspace = m_workspace}, m_bCameraSdk, LOG_FILE};
};

static constexpr LocalTime NOW{.iYear = 2026, .iMonth = 12, .iDay = 27, .iHour = 12, .iMinute = 40, .iUtcOffsetMinutes = 540};
static const cv::Size NUT_IMAGE_SIZE = NutImage{}.size;
static const CInspectionResult OK = CInspectionResult::Ok(NUT_IMAGE_SIZE);

/** @brief Make the defect region that an inspection finds around a spot on a nut. */
static DefectRegion MakeRegion(const NutImage& nut, const NutSpot& spot)
{
    constexpr int CORNERS = 36;

    DefectRegion region{.outline = {}, .iArea = static_cast<int>(std::numbers::pi * spot.radius * spot.radius)};
    for (int iCorner = 0; iCorner < CORNERS; ++iCorner)
    {
        const double angle = 2.0 * std::numbers::pi * iCorner / CORNERS;
        const cv::Point2d corner = FindInImage(nut, spot.center + spot.radius * cv::Point2d{std::cos(angle), std::sin(angle)});
        region.outline.emplace_back(static_cast<float>(corner.x), static_cast<float>(corner.y));
    }

    return region;
}

/** @brief Describe a turned nut that has spots. */
static NutImage MakeSpottedNut(double angle, std::vector<NutSpot> stains)
{
    NutImage nut;
    nut.angle = angle;
    nut.stains = std::move(stains);
    return nut;
}

/** @brief Make the result of a nut whose spots are its defects. */
static CInspectionResult MakeNg(const NutImage& nut)
{
    std::vector<DefectRegion> regions;
    for (const NutSpot& spot : nut.stains)
    {
        regions.push_back(MakeRegion(nut, spot));
    }

    return CInspectionResult::Ng(nut.size, std::move(regions));
}

/** @brief List the files of a folder of images that are numbered from 1. */
static std::vector<std::filesystem::path> MakeFileNames(int iCount)
{
    std::vector<std::filesystem::path> names;
    for (int iNumber = 1; iNumber <= iCount; ++iNumber)
    {
        names.emplace_back(std::format("{:03}.png", iNumber));
    }

    return names;
}

/** @brief Find the item that holds what a part of the window shows. A dialog is no item itself. */
static const QQuickItem& GetItem(const QObject& part)
{
    const QQuickItem* const pItem = qobject_cast<const QQuickItem*>(&part);
    return pItem != nullptr ? *pItem : *part.property("contentItem").value<QQuickItem*>();
}

/** @brief Make a reference that nuts from `DescribeNut` fit, with a name of its own. */
static CReference MakeNamedReference(const std::string& sName)
{
    // Only the first call calculates it.
    static const ReferenceData calculated = MakeNutReference().GetData();

    ReferenceData data = calculated;
    data.sName = sName;
    data.createdAt = NOW;
    data.iImageCount = 220;
    return CReference::Create(std::move(data)).value();
}

/** @brief Describe a turned nut that fits the reference, except for its spots. */
static NutImage DescribeTurnedNut(double angle, std::vector<NutSpot> stains = {}, std::vector<NutSpot> discolorations = {})
{
    NutImage nut = DescribeNut();
    nut.angle = angle;
    nut.stains = std::move(stains);
    nut.discolorations = std::move(discolorations);
    return nut;
}

/** @brief Describe a turned nut that fits the reference, except for a scratch. */
static NutImage DescribeScratchedNut(double angle, const NutLine& scratch)
{
    NutImage nut = DescribeTurnedNut(angle);
    nut.blackLine = scratch;
    return nut;
}

/** @brief List the images of a folder that a person inspects, in the order of the program. */
static std::vector<TestImage> MakeTestImages()
{
    return {
        {.sName = "color/000.png", .nut = DescribeTurnedNut(12.0, {{{160.0, 0.0}, 42.0}, {{-100.0, 125.0}, 36.0}, {{0.0, -160.0}, 32.0}, {{-165.0, -10.0}, 28.0}, {{95.0, 135.0}, 25.0}, {{-115.0, -115.0}, 22.0}, {{120.0, -115.0}, 20.0}})},
        {.sName = "color/001.png", .nut = DescribeTurnedNut(200.0, {}, {{{55.0, 150.0}, 40.0}})},
        {.sName = "color/002.png", .nut = DescribeTurnedNut(75.0, {}, {{{-150.0, 60.0}, 35.0}, {{140.0, -80.0}, 45.0}})},
        {.sName = "color/003.png", .nut = DescribeTurnedNut(310.0, {{{0.0, 160.0}, 30.0}})},
        {.sName = "good/000.png", .nut = DescribeTurnedNut(33.0)},
        {.sName = "good/001.png", .nut = DescribeTurnedNut(120.0)},
        {.sName = "good/002.png", .nut = DescribeTurnedNut(250.0)},
        {.sName = "good/003.png", .nut = DescribeTurnedNut(5.0, {{{140.0, 90.0}, 26.0}})},
        {.sName = "good/004.png", .nut = DescribeTurnedNut(171.0)},
        {.sName = "good/005.png", .nut = DescribeTurnedNut(80.0)},
        {.sName = "good/006.png", .nut = DescribeTurnedNut(290.0)},
        {.sName = "scratch/000.png", .nut = DescribeScratchedNut(48.0, {.start = {-190.0, -60.0}, .end = {-90.0, -150.0}, .width = 9.0})},
        {.sName = "scratch/001.png", .nut = DescribeTurnedNut(150.0)},
        {.sName = "scratch/002.png", .nut = std::nullopt},
        {.sName = "scratch/003.png", .nut = DescribeScratchedNut(222.0, {.start = {60.0, 190.0}, .end = {180.0, 90.0}, .width = 9.0})},
        {.sName = "scratch/004.png", .nut = DescribeScratchedNut(300.0, {.start = {130.0, -40.0}, .end = {190.0, 70.0}, .width = 9.0})},
        {.sName = "scratch/005.png", .nut = DescribeScratchedNut(15.0, {.start = {-60.0, 150.0}, .end = {50.0, 190.0}, .width = 9.0})},
    };
}

/** @brief Describe a nut that a camera sees. Two of three fit the reference. */
static NutImage DescribeCapturedNut(int iNumber)
{
    const double angle = 40.0 * iNumber;
    return iNumber % 3 == 0 ? DescribeTurnedNut(angle, {{{140.0, 90.0}, 26.0}}) : DescribeTurnedNut(angle);
}

/** @brief Make the reference that a person made the last time, or nothing when it has no name. */
static std::optional<CReference> MakeLastReference(const QString& name)
{
    return name.isEmpty() ? std::nullopt : std::optional{MakeNamedReference(name.toStdString())};
}

/** @brief Collect the visible items with a name in an item, from the back to the front. */
static void CollectItems(const QQuickItem& item, const QString& name, QList<QObject*>& items)
{
    for (QQuickItem* const pChild : item.childItems())
    {
        if (!pChild->isVisible())
        {
            continue;
        }

        if (pChild->objectName() == name)
        {
            items.append(pChild);
        }

        CollectItems(*pChild, name, items);
    }
}

/** @brief Read the text of an item as it is drawn, which leaves out markup unless the item shows plain text. */
static QString ReadText(const QQuickItem& item)
{
    const QString text = item.property("text").toString();
    const bool bPlain = item.property("textFormat").toInt() == Qt::PlainText || !Qt::mightBeRichText(text);
    return bPlain ? text : QTextDocumentFragment::fromHtml(text).toPlainText();
}

/** @brief Collect the visible texts in an item, from the back to the front. */
static void CollectTexts(const QQuickItem& item, QStringList& texts)
{
    for (const QQuickItem* const pChild : item.childItems())
    {
        if (!pChild->isVisible())
        {
            continue;
        }

        const QString text = ReadText(*pChild);
        // A button has another item in it that draws its text.
        if (!text.isEmpty() && !pChild->inherits("QQuickAbstractButton"))
        {
            texts.append(text);
        }

        CollectTexts(*pChild, texts);
    }
}

CScreenTestSetup::CScreenTestSetup()
    : m_clock{NOW},
      m_reference{m_jobThread, m_creation, LOG_FILE}
{
    // Qt reads this when it makes the application, right after this object. Set here and not in CMake, so that no window opens when this program is started by hand either.
    qputenv("QT_QPA_PLATFORM", "offscreen");

    m_reader.SetOnRead([this](const std::filesystem::path&) { std::this_thread::sleep_for(std::chrono::milliseconds{m_readDelay}); });
    m_normalReader.SetOnRead([this](const std::filesystem::path&) {
        if (m_normalReader.GetReadFiles().size() > m_unheldReads)
        {
            WaitWhileHeld(Place::Read);
        }
    });
    // The program asks for the time right before the last calculation.
    m_clock.SetOnNow([this] { WaitWhileHeld(Place::Calculation); });
    m_cameraGateway.SetOnFind([this](const std::stop_token&) { WaitWhileHeld(Place::Search); });
    m_cameraGateway.SetOnConnect([this](const std::stop_token&) { WaitWhileHeld(Place::Connection); });
    SetCameras({"2MP_1", "12MP_2"});
}

CScreenTestSetup::~CScreenTestSetup()
{
    // The jobs use the other members, so they end first, as in the program.
    Continue();
    m_jobThread.Shutdown();
}

CInspectionListModel* CScreenTestSetup::GetList() noexcept
{
    return m_pList;
}

CSelectionViewModel* CScreenTestSetup::GetSelection() noexcept
{
    return &m_selection;
}

CCameraWorkspaceSetup* CScreenTestSetup::GetCameraWorkspace() const noexcept
{
    return m_pCameraWorkspace.get();
}

CReferenceViewModel* CScreenTestSetup::GetReference() noexcept
{
    return &m_reference;
}

QString CScreenTestSetup::GetScreenshotFolder() const
{
    return SCREENSHOT_FOLDER;
}

void CScreenTestSetup::ShowExamples()
{
    const NutImage nut;
    const NutImage manySpots = MakeSpottedNut(12.0, {{{160.0, 0.0}, 42.0}, {{-100.0, 125.0}, 34.0}, {{0.0, -160.0}, 26.0}, {{-165.0, -20.0}, 20.0}, {{90.0, 135.0}, 15.0}, {{-110.0, -110.0}, 11.0}, {{120.0, -115.0}, 8.0}});
    const NutImage oneSpot = MakeSpottedNut(70.0, {{{0.0, 160.0}, 24.0}});

    const std::vector<InspectionItem> items{
        MakeItem("color/000.png", Truth::Defect, MakeNg(manySpots)),
        MakeItem("good/000.png", Truth::Good, OK),
        MakeItem("bent/000.png", Truth::Defect, CInspectionResult::NotJudged(NotJudgedReason::NoReference, nut.size)),
        MakeItem("scratch/000.png", Truth::Defect, CInspectionResult::Unreadable()),
        MakeItem("scratch/001.png", Truth::Defect, std::nullopt),
        MakeItem("scratch/002.png", Truth::Defect, OK),
        MakeItem("good/002.png", Truth::Good, MakeNg(oneSpot)),
        MakeItem("flip/000.png", Truth::Defect, CInspectionResult::NotJudged(NotJudgedReason::PartNotFound, nut.size)),
        MakeItem("scratch/003.png", Truth::Defect, std::nullopt),
    };
    const cv::Mat image = DrawNutImage(nut);
    for (const InspectionItem& item : items)
    {
        m_reader.SetImage(item.file, image);
    }
    m_reader.SetImage(items.at(0).file, DrawNutImage(manySpots));
    m_reader.SetImage(items.at(6).file, DrawNutImage(oneSpot));
    m_reader.RemoveImage(items.at(3).file);
    m_reader.RemoveImage(items.at(8).file);

    Show(items);
}

void CScreenTestSetup::ShowUninspected(int iCount)
{
    const cv::Mat image = DrawNutImage({});
    std::vector<InspectionItem> items;
    for (int iLine = 0; iLine < iCount; ++iLine)
    {
        items.push_back(MakeItem(std::format("good/{:06}.png", iLine), Truth::Good, std::nullopt));
        m_reader.SetImage(items.back().file, image);
    }

    Show(items);
}

void CScreenTestSetup::ShowSquare(const QSize& imageSize, const QRect& square)
{
    const cv::Rect white{square.x(), square.y(), square.width(), square.height()};
    cv::Mat image{imageSize.height(), imageSize.width(), CV_8UC3, cv::Scalar::all(0.0)};
    image(white).setTo(cv::Scalar::all(255.0));

    // The corners are the outermost pixels of the upper half.
    const float left = static_cast<float>(white.x);
    const float top = static_cast<float>(white.y);
    const float right = static_cast<float>(white.x + white.width - 1);
    const float bottom = static_cast<float>(white.y + white.height / 2 - 1);
    const DefectRegion region{.outline = {{left, top}, {right, top}, {right, bottom}, {left, bottom}}, .iArea = white.area() / 2};

    const InspectionItem item = MakeItem(std::format("square-{}-{}.png", imageSize.width(), white.x), std::nullopt, CInspectionResult::Ng(image.size(), {region}));
    m_reader.SetImage(item.file, image);
    Show({item});
}

void CScreenTestSetup::ShowNamed(const QString& name)
{
    const InspectionItem item = MakeItem(name.toStdString(), Truth::Defect, OK);
    m_reader.SetImage(item.file, DrawNutImage({}));
    Show({item});
}

void CScreenTestSetup::ChangeMode()
{
    m_pList = m_pList == &m_list ? &m_otherList : &m_list;
    emit ListChanged();
    m_selection.SetList(m_pList);
}

void CScreenTestSetup::RemoveImage(int iIndex)
{
    m_reader.RemoveImage(m_pList->GetItems().at(static_cast<size_t>(iIndex)).file);
}

void CScreenTestSetup::Judge(int iIndex)
{
    std::vector<InspectionItem> items = m_pList->GetItems();
    const size_t index = static_cast<size_t>(iIndex);
    items.at(index).result = OK;
    m_pList->OnItemJudged(index, OK, Summarize(items));
    QCoreApplication::sendPostedEvents(m_pList, QEvent::MetaCall);
}

void CScreenTestSetup::Reinspect()
{
    std::vector<InspectionItem> items = m_pList->GetItems();
    for (InspectionItem& item : items)
    {
        if (item.result)
        {
            item.result = OK;
        }
    }

    m_pList->OnListReplaced(items, Summarize(items));
    QCoreApplication::sendPostedEvents(m_pList, QEvent::MetaCall);
}

void CScreenTestSetup::SetReadDelay(int iMilliseconds) noexcept
{
    m_readDelay = iMilliseconds;
}

int CScreenTestSetup::CountReads() const
{
    return static_cast<int>(m_reader.GetReadFiles().size());
}

void CScreenTestSetup::ShowReference(const QString& name)
{
    const std::optional<ReferenceInfo> info = name.isEmpty() ? std::nullopt : std::optional{ReferenceInfo{.sName = name.toStdString(), .iImageCount = 220, .createdAt = NOW}};
    m_reference.SetInfo(Mode::Dataset, info);
}

void CScreenTestSetup::AddNuts(const QUrl& folder, int iCount)
{
    AddBrokenImages(folder, iCount);
    const cv::Mat image = DrawNutImage(DescribeNut());
    for (const std::filesystem::path& name : MakeFileNames(iCount))
    {
        m_normalReader.SetImage(GetPath(folder) / name, image);
    }
}

void CScreenTestSetup::AddBrokenImages(const QUrl& folder, int iCount)
{
    m_normalFolders.SetFiles(GetPath(folder), MakeFileNames(iCount));
}

void CScreenTestSetup::HoldAfterReads(int iReadCount)
{
    m_unheldReads = m_normalReader.GetReadFiles().size() + static_cast<size_t>(iReadCount);
    HoldAt(Place::Read);
}

void CScreenTestSetup::HoldBeforeCalculation()
{
    HoldAt(Place::Calculation);
}

void CScreenTestSetup::HoldSearch()
{
    HoldAt(Place::Search);
}

void CScreenTestSetup::HoldConnection()
{
    HoldAt(Place::Connection);
}

void CScreenTestSetup::HoldAfterImages(int iImageCount)
{
    m_unheldImages = static_cast<size_t>(iImageCount);
    HoldAt(Place::Image);
}

void CScreenTestSetup::HoldSet()
{
    HoldAt(Place::Set);
}

bool CScreenTestSetup::IsWaiting() const noexcept
{
    return m_heldPlace != Place::Nowhere && m_waitingPlace == m_heldPlace;
}

void CScreenTestSetup::Continue()
{
    HoldAt(Place::Nowhere);
}

void CScreenTestSetup::Fail()
{
    m_failingPlace = m_heldPlace.load();
    Continue();
}

void CScreenTestSetup::Compose(QQuickItem* pField, const QString& letter)
{
    QInputMethodEvent event{letter, {}};
    QCoreApplication::sendEvent(pField, &event);
}

void CScreenTestSetup::AddTestImages(const QUrl& folder)
{
    const std::filesystem::path path = GetPath(folder);
    std::vector<std::filesystem::path> names;
    for (const TestImage& image : MakeTestImages())
    {
        names.emplace_back(image.sName);
        if (image.nut)
        {
            const cv::Mat pixels = DrawNutImage(*image.nut);
            m_reader.SetImage(path / image.sName, pixels);       // To show it
            m_normalReader.SetImage(path / image.sName, pixels); // To inspect it
        }
    }

    m_normalFolders.SetFiles(path, std::move(names));
}

void CScreenTestSetup::SetCameras(const QStringList& names)
{
    std::vector<CameraDescriptor> cameras;
    for (const QString& name : names)
    {
        cameras.push_back({.sSerialNumber = std::format("SERIAL{}", cameras.size()), .sModelName = "MODEL", .sTableName = name.toStdString()});
    }

    m_cameraGateway.SetFindResult(std::move(cameras));
}

void CScreenTestSetup::AddCaptures(const QString& folder, int iCount)
{
    const std::vector<cv::Mat> images = DrawCaptures(folder.toStdString(), "SERIAL0", iCount);
    m_cameraGateway.SetAnswers({.onWait = [this, images](size_t number) { return GetCapture(images, number); }});
}

QVariantMap CScreenTestSetup::StartProgram(const QUrl& folder, const QString& referenceName, bool bCameraSdk, const QString& liveReferenceName)
{
    const std::optional<Settings> settings = folder.isEmpty() ? std::nullopt : std::optional{Settings{.mode = Mode::Dataset, .datasetFolder = GetPath(folder), .cameraSerial = std::nullopt, .sensitivity = {}}};
    ReplaceProgram(nullptr, settings, referenceName, liveReferenceName, bCameraSdk);
    return m_pProgram->GetWindowProperties();
}

QVariantMap CScreenTestSetup::StartCameraProgram(const QString& state)
{
    const std::optional<MockupState> wanted = FindMockupState(state);
    if (!QTest::qVerify(wanted.has_value(), "the mockup has this state of the camera workspace", qPrintable(state), __FILE__, __LINE__))
    {
        return {};
    }

    const bool bInspecting = wanted == MockupState::Inspecting;
    const Settings settings{.mode = bInspecting ? Mode::Live : Mode::Dataset, .datasetFolder = std::nullopt, .cameraSerial = std::nullopt, .sensitivity = {}, .workspace = Workspace::Camera};

    std::unique_ptr<CCameraWorkspaceSetup> pCameraWorkspace = std::make_unique<CCameraWorkspaceSetup>(m_clock, m_logger, m_reader, LOG_FILE);
    pCameraWorkspace->PrepareState(*wanted);
    PrepareCameras(*pCameraWorkspace);
    ReplaceProgram(std::move(pCameraWorkspace), settings, {}, bInspecting ? "금속 너트 (카메라)" : "", true);
    WaitOnScreen([this] { return m_pProgram->HasOpenedCameraWorkspace(); }, "the program has searched for cameras");
    m_pCameraWorkspace->EnterState(*wanted);

    if (bInspecting)
    {
        constexpr int CAPTURE_COUNT = 4;
        HoldAfterImages(CAPTURE_COUNT);
        m_pProgram->StartInspection();
        WaitOnScreen([this] { return IsWaiting() && m_pProgram->CountCaptures() == CAPTURE_COUNT; }, "the inspection waits for its next image");
        m_pCameraWorkspace->WaitForImages();
    }

    return m_pProgram->GetWindowProperties();
}

void CScreenTestSetup::SetResultFolder(const QString& folder, bool bWritable)
{
    const std::filesystem::path path = folder.toStdString();
    const std::expected<std::filesystem::path, StorageFailure> refused = std::unexpected{StorageFailure{.folder = path, .sCause = "no space left"}};
    m_pProgram->SetWriteResult(bWritable ? path / "2026-12-27_12-40-00.csv" : refused);
}

QStringList CScreenTestSetup::GetTexts(QObject* pPart) const
{
    QStringList texts;
    CollectTexts(GetItem(*pPart), texts);
    return texts;
}

QList<QObject*> CScreenTestSetup::FindItems(QObject* pPart, const QString& name) const
{
    QList<QObject*> items;
    CollectItems(GetItem(*pPart), name, items);
    return items;
}

void CScreenTestSetup::qmlEngineAvailable(QQmlEngine* pEngine)
{
    QDir{}.mkpath(GetScreenshotFolder());
    pEngine->addImageProvider("inspection", std::make_unique<CImageProvider>(m_reader, m_logger).release()); // The engine deletes it.
    pEngine->rootContext()->setContextProperty("setup", this);
}

void CScreenTestSetup::Show(const std::vector<InspectionItem>& items)
{
    // The empty list in between takes away what the last test selected. It has to show first, because the list skips what the next one replaces.
    m_pList->OnListReplaced({}, {});
    QCoreApplication::sendPostedEvents(m_pList, QEvent::MetaCall);
    m_pList->OnListReplaced(items, Summarize(items));
    QCoreApplication::sendPostedEvents(m_pList, QEvent::MetaCall);
}

void CScreenTestSetup::ReplaceProgram(std::unique_ptr<CCameraWorkspaceSetup> pCameraWorkspace, const std::optional<Settings>& settings, const QString& referenceName, const QString& liveReferenceName, bool bCameraSdk)
{
    const LastReferences references{.dataset = MakeLastReference(referenceName), .live = MakeLastReference(liveReferenceName)};

    // The program before cannot end while one of its jobs waits.
    Continue();
    m_pProgram.reset();
    m_pCameraWorkspace = std::move(pCameraWorkspace);
    emit CameraWorkspaceChanged();

    ICameraGateway& gateway = m_pCameraWorkspace ? m_pCameraWorkspace->GetGateway() : m_cameraGateway;
    m_pProgram = std::make_unique<CTestProgram>(ProgramPorts{.lister = m_normalFolders, .reader = m_normalReader, .clock = m_clock, .gateway = gateway, .cameraCalls = m_cameraCalls, .logger = m_logger, .pCameraWorkspace = m_pCameraWorkspace.get()}, settings, references, bCameraSdk);
    m_pProgram->StartUp();
}

void CScreenTestSetup::PrepareCameras(CCameraWorkspaceSetup& cameraWorkspace)
{
    cameraWorkspace.GetCaptureStore().SetOnSave([this](const cv::Mat&) { WaitWhileHeld(Place::Set); });
    CFakeCameraNetwork& network = cameraWorkspace.GetNetwork();
    network.SetOnFind([this](const std::stop_token&) { WaitWhileHeld(Place::Search); });
    for (const FoundCamera& found : CFakeCameraNetwork::GetSurvey().cameras)
    {
        network.GetCamera(found.camera.sSerialNumber).SetOnOpen([this](const std::stop_token&) { WaitWhileHeld(Place::Connection); });
    }

    const std::vector<cv::Mat> images = DrawCaptures("/captures/2026-12-27_12-40-00/1MP_1", "SERIAL1", 5);
    network.GetCamera("SERIAL1").SetAnswer([this, images](size_t number) {
        return GetCapture(images, number).transform([](const cv::Mat& image) { return CameraFrame{.image = image, .receivedAt = std::chrono::steady_clock::now()}; });
    });
}

std::vector<cv::Mat> CScreenTestSetup::DrawCaptures(const std::filesystem::path& folder, const std::string& sSerialNumber, int iCount)
{
    std::vector<cv::Mat> images;
    for (int iNumber = 1; iNumber <= iCount; ++iNumber)
    {
        images.push_back(DrawNutImage(DescribeCapturedNut(iNumber)));
        m_reader.SetImage(folder / std::format("{}-{}.bmp", sSerialNumber, iNumber), images.back()); // To show it
    }

    return images;
}

std::expected<cv::Mat, CameraError> CScreenTestSetup::GetCapture(const std::vector<cv::Mat>& images, size_t number)
{
    if (number > m_unheldImages)
    {
        WaitWhileHeld(Place::Image);
    }

    if (number > images.size())
    {
        return std::unexpected{CameraError{.kind = CameraErrorKind::TimedOut, .sCause = "no image"}};
    }

    return images[number - 1];
}

void CScreenTestSetup::HoldAt(Place place)
{
    m_heldPlace = place;
    m_heldPlace.notify_all();
}

void CScreenTestSetup::WaitWhileHeld(Place place)
{
    // Only then, so that a job of another thread that comes to another place does not hide that this one waits.
    if (m_heldPlace == place)
    {
        m_waitingPlace = place;
        m_heldPlace.wait(place);
        m_waitingPlace = Place::Nowhere;
    }

    if (Place failingPlace = place; m_failingPlace.compare_exchange_strong(failingPlace, Place::Nowhere))
    {
        throw std::runtime_error{"broken"};
    }
}

QUICK_TEST_MAIN_WITH_SETUP(vision_qml_tests, CScreenTestSetup)
