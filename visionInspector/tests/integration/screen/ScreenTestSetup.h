#pragma once

#include <atomic>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QList>
#include <QObject>
#include <QQmlEngine>
#include <QQuickItem>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>
#include <opencv2/core.hpp>

#include "CameraError.h"
#include "CameraWorkspaceSetup.h"
#include "FakeCameraGateway.h"
#include "FakeClock.h"
#include "FakeImageFolder.h"
#include "FakeImageReader.h"
#include "FakeLogger.h"
#include "FakeReferenceRepository.h"
#include "InspectionListModel.h"
#include "JobThread.h"
#include "ReferenceCreation.h"
#include "ReferenceShelf.h"
#include "ReferenceViewModel.h"
#include "SelectionViewModel.h"

class CTestProgram;
struct InspectionItem;
struct Settings;

/**
 * @brief What the QML tests know as `setup`: the objects that the program gives to its QML files, and functions that change what they show.
 */
class CScreenTestSetup final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(CInspectionListModel* list READ GetList NOTIFY ListChanged)
    Q_PROPERTY(CSelectionViewModel* selection READ GetSelection CONSTANT)
    Q_PROPERTY(CReferenceViewModel* reference READ GetReference CONSTANT)
    Q_PROPERTY(QString screenshotFolder READ GetScreenshotFolder CONSTANT)
    Q_PROPERTY(CCameraWorkspaceSetup* cameraWorkspace READ GetCameraWorkspace NOTIFY CameraWorkspaceChanged)

public:
    CScreenTestSetup();
    ~CScreenTestSetup() override;

    CScreenTestSetup(const CScreenTestSetup&) = delete;
    CScreenTestSetup& operator=(const CScreenTestSetup&) = delete;
    CScreenTestSetup(CScreenTestSetup&&) = delete;
    CScreenTestSetup& operator=(CScreenTestSetup&&) = delete;

    /**
     * @brief Get the list on the screen, which the functions below fill.
     * @return List that this object owns.
     */
    [[nodiscard]] CInspectionListModel* GetList() noexcept;

    /**
     * @brief Get the selection from that list.
     * @return Selection that this object owns.
     */
    [[nodiscard]] CSelectionViewModel* GetSelection() noexcept;

    /**
     * @brief Get the reference of the data set mode, which the program makes from the folders below.
     * @return Reference that this object owns.
     */
    [[nodiscard]] CReferenceViewModel* GetReference() noexcept;

    /**
     * @brief Get where the tests save the pictures that a person looks at.
     * @return Full path of a folder that exists as soon as an engine is available.
     */
    [[nodiscard]] QString GetScreenshotFolder() const;

    /**
     * @brief Get what tells the cameras of the last `StartCameraProgram` what to do.
     * @return Object that lives until the next program starts, or `nullptr` when the last one has no camera workspace.
     */
    [[nodiscard]] CCameraWorkspaceSetup* GetCameraWorkspace() const noexcept;

    /**
     * @brief Show nine images: NG with seven regions, OK, a defect without a reference, unreadable, not inspected, a missed defect, a false alarm, without a part, and a broken one that is not inspected.
     */
    Q_INVOKABLE void ShowExamples();

    /**
     * @brief Show a list of images that are not inspected yet and look the same.
     * @param iCount Length of the list; 0 shows the list of a program without an image folder.
     */
    Q_INVOKABLE void ShowUninspected(int iCount);

    /**
     * @brief Show a single image, a white square on black, whose defect region is around the upper half of the square.
     * @param imageSize Size of the image, in pixels.
     * @param square Pixels that are white.
     */
    Q_INVOKABLE void ShowSquare(const QSize& imageSize, const QRect& square);

    /**
     * @brief Show a single image of a defective part, which has the verdict OK.
     * @param name Path from the image folder on, with any characters.
     */
    Q_INVOKABLE void ShowNamed(const QString& name);

    /**
     * @brief Show the list of the other mode as it was left, and select an image there, as the program does when a person changes the mode.
     */
    Q_INVOKABLE void ChangeMode();

    /**
     * @brief Make an image file of the list unreadable from now on, as if it were deleted. Its verdict stays.
     * @param iIndex Position in the list, from 0.
     */
    Q_INVOKABLE void RemoveImage(int iIndex);

    /**
     * @brief Give an image of the list the verdict OK, as an inspection that runs does.
     * @param iIndex Position in the list, from 0.
     */
    Q_INVOKABLE void Judge(int iIndex);

    /**
     * @brief Give every inspected image of the list the verdict OK at once, as inspecting them again does.
     */
    Q_INVOKABLE void Reinspect();

    /**
     * @brief Make every read of an image file from now on take longer.
     * @param iMilliseconds Time to add to each read.
     */
    Q_INVOKABLE void SetReadDelay(int iMilliseconds) noexcept;

    /**
     * @brief Count the reads of image files since the program started.
     * @return Number of reads.
     */
    Q_INVOKABLE [[nodiscard]] int CountReads() const;

    /**
     * @brief Show a reference of 220 images from 2026-12-27 12:40, or that there is none.
     * @param name Name of the reference, or an empty text for none.
     */
    Q_INVOKABLE void ShowReference(const QString& name);

    /**
     * @brief Fill a folder with images of normal nuts, which are enough for a reference from 20 on.
     * @param folder Address of the folder.
     * @param iCount Number of images.
     */
    Q_INVOKABLE void AddNuts(const QUrl& folder, int iCount);

    /**
     * @brief Fill a folder with image files that cannot be read.
     * @param folder Address of the folder.
     * @param iCount Number of files.
     */
    Q_INVOKABLE void AddBrokenImages(const QUrl& folder, int iCount);

    /**
     * @brief Make the next inspection, or the next reference while it is being made, wait in the middle of a read until `Continue` or `Fail` is called.
     * @param iReadCount Images that are read before the wait; every second one moves the bar of a reference by one.
     */
    Q_INVOKABLE void HoldAfterReads(int iReadCount);

    /**
     * @brief Make the next reference wait when all images are read and only the calculation is left, until `Continue` or `Fail` is called.
     */
    Q_INVOKABLE void HoldBeforeCalculation();

    /**
     * @brief Make the next search for cameras wait until `Continue` or `Fail` is called, while images can be inspected.
     */
    Q_INVOKABLE void HoldSearch();

    /**
     * @brief Make the next capture wait while it connects to its camera, or the camera workspace while it connects to a checked one, until `Continue`, `Fail` or `HoldAfterImages` is called.
     */
    Q_INVOKABLE void HoldConnection();

    /**
     * @brief Make a capture wait for an image, with the light on, until `Continue` or `Fail` is called.
     * @param iImageCount Images of the capture that come before the wait.
     */
    Q_INVOKABLE void HoldAfterImages(int iImageCount);

    /**
     * @brief Make the next set of the camera workspace wait in the middle of its capture, when its cameras send no video and its first image is about to be saved, until `Continue` or `Fail` is called.
     */
    Q_INVOKABLE void HoldSet();

    /**
     * @brief Tell whether the wait has begun that one of the functions above asked for.
     */
    Q_INVOKABLE [[nodiscard]] bool IsWaiting() const noexcept;

    /**
     * @brief End the wait, if there is one.
     */
    Q_INVOKABLE void Continue();

    /**
     * @brief End the wait with an error that the program does not expect.
     */
    Q_INVOKABLE void Fail();

    /**
     * @brief Type a letter that is not complete yet, as people do in Korean.
     * @param pField Text field that has the focus.
     * @param letter Letter that the next key may still change.
     */
    Q_INVOKABLE void Compose(QQuickItem* pField, const QString& letter);

    /**
     * @brief Read what a person reads in a part of the window.
     * @param pPart Item, or window in the window such as a dialog.
     * @return Every visible text in it that is not empty, from the back to the front, without what is taken for markup.
     */
    Q_INVOKABLE [[nodiscard]] QStringList GetTexts(QObject* pPart) const;

    /**
     * @brief Find the visible items with a name in a part of the window.
     * @param pPart Item, or window in the window such as a dialog.
     * @param name `objectName` of the items.
     * @return Items from the back to the front.
     */
    Q_INVOKABLE [[nodiscard]] QList<QObject*> FindItems(QObject* pPart, const QString& name) const;

    /**
     * @brief Fill an image folder with 17 images of nuts: 9 with a defect, of which one looks normal, 7 good ones, of which one looks defective, and one that cannot be read.
     * @param folder Address of the folder.
     */
    Q_INVOKABLE void AddTestImages(const QUrl& folder);

    /**
     * @brief Choose which cameras every search of a program from `StartProgram` finds from now on, which are `2MP_1` and `12MP_2` at first.
     * @param names Names of the cameras, or none for a network without cameras.
     */
    Q_INVOKABLE void SetCameras(const QStringList& names);

    /**
     * @brief Choose what the cameras of a program from `StartProgram` see from the next connection on, which is one nut after another, and then no more images.
     * @param folder Full path of the folder that the first capture of a program saves the images of its first camera in.
     * @param iCount Images of a capture before none arrives.
     */
    Q_INVOKABLE void AddCaptures(const QString& folder, int iCount);

    /**
     * @brief Start the whole program without its window, in place of the one that was started before.
     * @param folder Image folder that a person used the last time, or an empty address for none.
     * @param referenceName Name of the reference that a person made the last time in the dataset mode, or an empty text for none.
     * @param bCameraSdk Whether the program is one with the camera SDK, which has the live mode too.
     * @param liveReferenceName Name of the reference that a person made the last time in the live mode, or an empty text for none.
     * @return Objects that the program gives to `Main.qml`, by the names of its properties.
     */
    Q_INVOKABLE [[nodiscard]] QVariantMap StartProgram(const QUrl& folder, const QString& referenceName, bool bCameraSdk, const QString& liveReferenceName);

    /**
     * @brief Start the whole program without its window as `StartProgram` does, but with a camera workspace over nine cameras, and return when a state of the mockup is reached.
     * @param state `camera-none`, `camera-found`, `camera-grid`, `camera-single` (which only selects the camera to enlarge), `camera-sync` (with 3 captured sets, showing the images of the last one), `camera-lost`, `camera-dropped` or `camera-inspecting` (with 4 captured images, waiting for the next one as after `HoldAfterImages`).
     * @return Objects that the program gives to `Main.qml`, by the names of its properties, with `cameraDesk` among them, or none when the mockup has no such state, which fails the test.
     */
    Q_INVOKABLE [[nodiscard]] QVariantMap StartCameraProgram(const QString& state);

    /**
     * @brief Choose where the program saves results from now on.
     * @param folder Full path of the folder.
     * @param bWritable Whether the program may write there.
     */
    Q_INVOKABLE void SetResultFolder(const QString& folder, bool bWritable);

signals:
    /**
     * @brief Tell that the list of the other mode is on the screen.
     */
    void ListChanged();

    /**
     * @brief Tell that another program was started, with a camera workspace or without one.
     */
    void CameraWorkspaceChanged();

public slots:
    /**
     * @brief Give a new engine what the QML files need. Qt Quick Test calls this for each test file.
     * @param pEngine Engine that loads the test file next.
     */
    // Qt Quick Test finds the function by this name.
    void qmlEngineAvailable(QQmlEngine* pEngine); // NOLINT(readability-identifier-naming)

private:
    /**
     * @brief Where a job can wait until a test lets it go on.
     */
    enum class Place
    {
        Nowhere,
        Read,        ///< While it reads an image
        Calculation, ///< Before the last calculation of a reference
        Search,      ///< While it searches for cameras
        Connection,  ///< While it connects to a camera
        Image,       ///< While it waits for an image from a camera
        Set          ///< While it captures a set
    };

    /** @brief Show another list and select what the program selects by itself. */
    void Show(const std::vector<InspectionItem>& items);

    /** @brief Start a program in place of the last one, with a camera workspace unless that is null. */
    void ReplaceProgram(std::unique_ptr<CCameraWorkspaceSetup> pCameraWorkspace, const std::optional<Settings>& settings, const QString& referenceName, const QString& liveReferenceName, bool bCameraSdk);

    /** @brief Let the camera workspace wait where a test wants it to, and give the inspection images from its first camera. */
    void PrepareCameras(CCameraWorkspaceSetup& cameraWorkspace);

    /** @brief Draw what a camera captures, one nut after another, and keep the images as the files that a program saves in a folder. */
    [[nodiscard]] std::vector<cv::Mat> DrawCaptures(const std::filesystem::path& folder, const std::string& sSerialNumber, int iCount);

    /** @brief Give a capture its next image after the wait that a test may want, or tell that no image arrives when it has all of them. */
    [[nodiscard]] std::expected<cv::Mat, CameraError> GetCapture(const std::vector<cv::Mat>& images, size_t number);

    /** @brief Make the next job wait that comes to a place, and let one go on that waits at another. */
    void HoldAt(Place place);

    /** @brief Wait on the thread of a job, which is at a place, as long as a test wants. */
    void WaitWhileHeld(Place place);

    std::atomic<int> m_readDelay = 0;
    CFakeImageReader m_reader;
    CFakeLogger m_logger;
    CInspectionListModel m_list;
    CInspectionListModel m_otherList;
    CInspectionListModel* m_pList = &m_list; ///< The one of the two that is on the screen
    CSelectionViewModel m_selection{m_list};

    std::atomic<Place> m_heldPlace = Place::Nowhere;    ///< Where jobs wait
    std::atomic<Place> m_waitingPlace = Place::Nowhere; ///< Where a job waits
    std::atomic<Place> m_failingPlace = Place::Nowhere; ///< Where the next job fails that comes to it or waits there
    std::atomic<size_t> m_unheldReads = 0;              ///< Reads by `m_normalReader` since this object was made that do not wait
    std::atomic<size_t> m_unheldImages = 0;             ///< Images of a capture that do not wait
    CFakeImageFolder m_normalFolders;
    CFakeImageReader m_normalReader; ///< Reads what a reference is made from and what a program inspects
    CFakeReferenceRepository m_repository;
    CFakeClock m_clock;
    CReferenceShelf m_references{m_repository, m_logger};
    CReferenceCreation m_creation{m_normalFolders, m_normalReader, m_references, m_clock, m_logger};
    CJobThread m_jobThread{m_logger};
    CReferenceViewModel m_reference;
    std::vector<std::string> m_cameraCalls; ///< Nobody reads it, but the network, the light and the disk of a capture need it
    CFakeCameraGateway m_cameraGateway{m_cameraCalls};

    std::unique_ptr<CCameraWorkspaceSetup> m_pCameraWorkspace; ///< Of the last program, or null when that has none
    std::unique_ptr<CTestProgram> m_pProgram;                  ///< The last one, so that it ends before the objects above
};
