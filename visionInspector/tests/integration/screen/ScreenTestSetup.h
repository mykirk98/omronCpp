#pragma once

#include <atomic>
#include <vector>

#include <QList>
#include <QObject>
#include <QQmlEngine>
#include <QQuickItem>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>

#include "FakeImageReader.h"
#include "FakeLogger.h"
#include "InspectionListModel.h"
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
    Q_PROPERTY(QString screenshotFolder READ GetScreenshotFolder CONSTANT)

public:
    CScreenTestSetup();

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
     * @brief Read what a person reads in a part of the window.
     * @param pItem Part of the window.
     * @return Every visible text in it that is not empty, from the back to the front, without what is taken for markup.
     */
    Q_INVOKABLE [[nodiscard]] QStringList GetTexts(QQuickItem* pItem) const;

    /**
     * @brief Find the visible items with a name in a part of the window.
     * @param pItem Part of the window.
     * @param name `objectName` of the items.
     * @return Items from the back to the front.
     */
    Q_INVOKABLE [[nodiscard]] QList<QObject*> FindItems(QQuickItem* pItem, const QString& name) const;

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

    std::atomic<int> m_readDelay = 0;
    CFakeImageReader m_reader;
    CFakeLogger m_logger;
    CInspectionListModel m_list;
    CSelectionViewModel m_selection{m_list};
};
