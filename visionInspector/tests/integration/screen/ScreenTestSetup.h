#pragma once

#include <atomic>
#include <cstddef>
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

struct InspectionItem;

/**
 * @brief What the QML tests know as `setup`: the objects that the program gives to its QML files, and functions that change what they show.
 */
class CScreenTestSetup final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(CInspectionListModel* list READ GetList CONSTANT)
    Q_PROPERTY(CSelectionViewModel* selection READ GetSelection CONSTANT)
    Q_PROPERTY(CReferenceViewModel* reference READ GetReference CONSTANT)
    Q_PROPERTY(QString screenshotFolder READ GetScreenshotFolder CONSTANT)

public:
    CScreenTestSetup();
    ~CScreenTestSetup() override;

    CScreenTestSetup(const CScreenTestSetup&) = delete;
    CScreenTestSetup& operator=(const CScreenTestSetup&) = delete;
    CScreenTestSetup(CScreenTestSetup&&) = delete;
    CScreenTestSetup& operator=(CScreenTestSetup&&) = delete;

    /**
     * @brief Get the list that the functions below fill.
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
     * @brief Show nine images: NG with seven regions, OK, without a reference, unreadable, not inspected, a missed defect, a false alarm, without a part, and a broken one that is not inspected.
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
     * @brief Make the next reference wait while it is being made, until `Continue` or `Fail` is called.
     * @param iReadCount Images that are read before the wait; every second one moves the bar by one.
     */
    Q_INVOKABLE void HoldAfterReads(int iReadCount);

    /**
     * @brief Make the next reference wait when all images are read and only the calculation is left, until `Continue` or `Fail` is called.
     */
    Q_INVOKABLE void HoldBeforeCalculation();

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

public slots:
    /**
     * @brief Give a new engine what the QML files need. Qt Quick Test calls this for each test file.
     * @param pEngine Engine that loads the test file next.
     */
    // Qt Quick Test finds the function by this name.
    void qmlEngineAvailable(QQmlEngine* pEngine); // NOLINT(readability-identifier-naming)

private:
    /** @brief Show another list and select what the program selects by itself. */
    void Show(const std::vector<InspectionItem>& items);

    /** @brief Wait on the job thread as long as a test wants. */
    void WaitWhileHeld();

    std::atomic<int> m_readDelay = 0;
    CFakeImageReader m_reader;
    CFakeLogger m_logger;
    CInspectionListModel m_list;
    CSelectionViewModel m_selection{m_list};

    std::atomic<bool> m_bHeld = false;
    std::atomic<bool> m_bFailing = false;
    std::atomic<size_t> m_unheldReads = 0; ///< Reads of normal images since the start of the program that do not wait
    CFakeImageFolder m_normalFolders;
    CFakeImageReader m_normalReader;
    CFakeReferenceRepository m_repository;
    CFakeClock m_clock;
    CReferenceShelf m_references{m_repository, m_logger};
    CReferenceCreation m_creation{m_normalFolders, m_normalReader, m_references, m_clock, m_logger};
    CJobThread m_jobThread{m_logger};
    CReferenceViewModel m_reference{m_jobThread, m_creation, "/home/inspector/Documents/VisionInspector/logs/2026-12-28-01.log"};
};
