#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include "CameraDescriptor.h"

class CCameraSearch;
class CJobThread;
class CNoticeViewModel;
class CSettingsKeeper;
struct CameraSearchOutcome;

/**
 * @brief What the jobs of `CCameraViewModel` use. Nothing else may use the search before those jobs have ended.
 */
struct CameraUseCases
{
    CCameraSearch* pSearch = nullptr; ///< Finds the cameras, on the search thread, or `nullptr` in a program without the camera SDK, which has nothing to search for
    CSettingsKeeper& settings;        ///< Gets the camera that a person selects, on the job thread
};

/**
 * @brief The cameras that a person can choose from, and the search for them. What its jobs report shows later, on the thread of this object.
 */
class CCameraViewModel final : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(CameraViewModel)
    QML_UNCREATABLE("CameraViewModel is made in C++")
    Q_PROPERTY(bool searching READ IsSearching NOTIFY Changed)
    Q_PROPERTY(QStringList names READ GetNames NOTIFY Changed)
    Q_PROPERTY(int selectedIndex READ GetSelectedIndex NOTIFY Changed)

public:
    /**
     * @param jobThread Saves the camera that a person selects; must outlive this object, and end those jobs before this object is destroyed.
     * @param searchThread Runs only the searches, so that other work goes on meanwhile; must live and end its jobs like `jobThread`.
     * @param useCases What the jobs do; must outlive those jobs.
     * @param notice Tells a person that there is no camera; must outlive this object.
     * @param logFile Full path of the log file, which the notice names after an unexpected error.
     */
    CCameraViewModel(CJobThread& jobThread, CJobThread& searchThread, const CameraUseCases& useCases, CNoticeViewModel& notice, std::filesystem::path logFile);

    /**
     * @brief Take over which camera was used last, unless a person has selected one meanwhile.
     * @param lastSerialNumber Serial number of the camera that every search selects when it finds it, or nothing when none was used before.
     */
    void SetLastSerial(const std::optional<std::string>& lastSerialNumber);

    /**
     * @brief Take over that the mode has changed, which starts a search in the live mode unless one runs.
     * @param bLive Whether it is the live mode, in which alone a person is told how a search ends.
     */
    void SetLiveMode(bool bLive);

    /**
     * @brief Take over that an inspection began or ended, during which nobody is told how a search ends.
     * @param bInspecting Whether an inspection runs.
     */
    void SetInspecting(bool bInspecting);

    /**
     * @brief Start to search for the cameras again, unless a search runs.
     */
    Q_INVOKABLE void Find();

    /**
     * @brief Start to search for the cameras, unless somebody did since the program started.
     */
    void FindOnce();

    /**
     * @brief Use another camera from now on, and remember it for the next start.
     * @param iIndex Position in the list of the cameras; another one changes nothing.
     */
    Q_INVOKABLE void Select(int iIndex);

    /**
     * @brief Get the camera to use.
     * @return Camera that a person or the last search selected, or nothing without a camera and during a search.
     */
    [[nodiscard]] std::optional<CameraDescriptor> GetSelected() const;

    /**
     * @brief Tell whether a search runs.
     */
    [[nodiscard]] bool IsSearching() const noexcept;

    /**
     * @brief Get what the cameras are called that the last search found.
     * @return Names in the order of the list, none during a search.
     */
    [[nodiscard]] QStringList GetNames() const;

    /**
     * @brief Get the position of the camera to use.
     * @return Position in the list of the cameras, or -1 without a camera and during a search.
     */
    [[nodiscard]] int GetSelectedIndex() const noexcept;

signals:
    /**
     * @brief Tell that a search began or ended, or that another camera is selected.
     */
    void Changed();

    /**
     * @brief Tell that an unexpected error ended a search, in every mode and also during an inspection.
     */
    void SearchFailed();

private:
    /** @brief Do something later on the thread of this object, which may be called from any thread. */
    void QueueOnScreen(std::function<void()> show);

    /** @brief Show the cameras that a search found, or tell that there is none. */
    void FinishSearch(const CameraSearchOutcome& outcome);

    /** @brief Let a person search again after an unexpected error. */
    void FailSearch();

    /** @brief Tell whether a person in the inspection workspace waits for what a search that ends now has found. */
    [[nodiscard]] bool IsResultAwaited() const noexcept;

    /** @brief Select the camera that was used last, if it is in the list. */
    void SelectLast();

    /** @brief Tell a person about an unexpected error, and where to read about it. */
    void ShowUnexpectedError();

    CJobThread& m_jobThread;
    CJobThread& m_searchThread;
    const CameraUseCases m_useCases; ///< Only for the jobs
    CNoticeViewModel& m_notice;
    const std::filesystem::path m_logFile;
    bool m_bLive = false;
    bool m_bInspecting = false;
    bool m_bSearching = false;
    bool m_bSearched = false;                ///< A search has begun since the program started
    std::vector<CameraDescriptor> m_cameras; ///< Empty during a search
    std::optional<size_t> m_selectedIndex;   ///< Position in `m_cameras`; there is one unless that is empty
    std::optional<std::string> m_lastSerialNumber;
};
