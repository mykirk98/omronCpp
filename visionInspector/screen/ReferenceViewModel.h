#pragma once

#include <cstddef>
#include <expected>
#include <filesystem>
#include <map>
#include <optional>
#include <stop_token>

#include <QObject>
#include <QString>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include "Mode.h"
#include "ReferenceCreation.h"
#include "ReferenceInfo.h"

class CJobThread;

/**
 * @brief The reference of the mode on the screen, and the window that makes a new one. What its jobs report shows later, on the thread of this object.
 */
class CReferenceViewModel final : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(ReferenceViewModel)
    QML_UNCREATABLE("ReferenceViewModel is made in C++")
    Q_PROPERTY(bool exists READ Exists NOTIFY InfoChanged)
    Q_PROPERTY(QString name READ GetName NOTIFY InfoChanged)
    Q_PROPERTY(QString detailText READ GetDetailText NOTIFY InfoChanged)
    Q_PROPERTY(QString foundText READ GetFoundText NOTIFY FoundTextChanged)
    Q_PROPERTY(bool creating READ IsCreating NOTIFY CreatingChanged)
    Q_PROPERTY(int progressDone READ GetProgressDone NOTIFY ProgressChanged)
    Q_PROPERTY(int progressTotal READ GetProgressTotal NOTIFY ProgressChanged)
    Q_PROPERTY(bool computing READ IsComputing NOTIFY ProgressChanged)
    Q_PROPERTY(QString errorText READ GetErrorText NOTIFY ErrorTextChanged)

public:
    /**
     * @param jobThread Runs the jobs of this object; must outlive this object, and end those jobs before this object is destroyed.
     * @param creation Counts images and makes references on the job thread; must outlive this object.
     * @param logFile Full path of the log file, which the window names after an unexpected error.
     */
    CReferenceViewModel(CJobThread& jobThread, CReferenceCreation& creation, std::filesystem::path logFile);

    /**
     * @brief Show the reference of another mode.
     * @param mode Mode that is on the screen from now on; a reference that is being made still goes to the one it was started in.
     */
    void SetMode(Mode mode);

    /**
     * @brief Take over what is known about the reference of a mode.
     * @param mode Mode that the reference was made in.
     * @param info What the screen shows about the reference, or nothing when the mode has none.
     */
    void SetInfo(Mode mode, const std::optional<ReferenceInfo>& info);

    /**
     * @brief Tell whether a mode has a reference.
     * @param mode Mode that the reference was made in.
     */
    [[nodiscard]] bool Has(Mode mode) const noexcept;

    /**
     * @brief Count the images of the folder that was chosen in the window, in place of the folder before.
     * @param folder Address of a local folder.
     */
    Q_INVOKABLE void CountImages(const QUrl& folder);

    /**
     * @brief Start to make a reference for the mode on the screen, unless one is being made already.
     * @param name Name of the reference, not empty.
     * @param folder Address of a local folder with normal images.
     */
    Q_INVOKABLE void Create(const QString& name, const QUrl& folder);

    /**
     * @brief Stop what the window started and forget what it shows, but count a reference as being made until its job has ended.
     */
    Q_INVOKABLE void Cancel();

    /**
     * @brief Tell whether the mode on the screen has a reference.
     */
    [[nodiscard]] bool Exists() const noexcept;

    /**
     * @brief Get the name of the reference of the mode on the screen.
     * @return Name that a person gave it, or an empty text without a reference.
     */
    [[nodiscard]] QString GetName() const;

    /**
     * @brief Get what the reference of the mode on the screen was made from, and when.
     * @return Text with the number of images and the time, or an empty text without a reference.
     */
    [[nodiscard]] QString GetDetailText() const;

    /**
     * @brief Get how many images the chosen folder has.
     * @return Text with the number, and with how many are used when these are fewer, or an empty text until they are counted.
     */
    [[nodiscard]] QString GetFoundText() const;

    /**
     * @brief Tell whether a reference is being made.
     */
    [[nodiscard]] bool IsCreating() const noexcept;

    /**
     * @brief Get how many images were handled for the reference that is being made.
     * @return Number that grows up to that of `GetProgressTotal`, or 0 while no reference is being made.
     */
    [[nodiscard]] int GetProgressDone() const noexcept;

    /**
     * @brief Get how many images the reference is being made from.
     * @return Number of images, or 0 until it is known and while no reference is being made.
     */
    [[nodiscard]] int GetProgressTotal() const noexcept;

    /**
     * @brief Tell whether all images were read for the reference that is being made, so that only the calculation is left.
     */
    [[nodiscard]] bool IsComputing() const noexcept;

    /**
     * @brief Get the problem to show in the window.
     * @return Text of the problem, or an empty text without one.
     */
    [[nodiscard]] QString GetErrorText() const;

signals:
    /**
     * @brief Tell that the mode on the screen has another reference, or that another mode is on the screen.
     */
    void InfoChanged();

    /**
     * @brief Tell that there is another text about the images of the folder.
     */
    void FoundTextChanged();

    /**
     * @brief Tell that the making of a reference started or ended, after the problem it ended with is shown.
     */
    void CreatingChanged();

    /**
     * @brief Tell that more images were handled, or that the numbers start again from 0.
     */
    void ProgressChanged();

    /**
     * @brief Tell that there is another problem to show, or none any more.
     */
    void ErrorTextChanged();

    /**
     * @brief Tell that a new reference is in use, after everything else about it was told.
     * @param status Text for the status line.
     */
    void Created(const QString& status);

private:
    /**
     * @brief The reference that is being made.
     */
    struct RunningCreation
    {
        std::stop_source stopSource; ///< Stops its job only
        int iDone = 0;               ///< Handled images
        int iTotal = 0;              ///< All images, or 0 until the number is known
    };

    /** @brief Stop the counting that may still run, and forget the number. */
    void ForgetCount();

    /** @brief Show the number of images that a job counted, unless that is no longer the last counting. */
    void ShowCount(int iCounting, const std::optional<ReferenceImageCount>& count);

    /** @brief Show how many images were handled, unless somebody cancelled. */
    void ShowProgress(size_t done, size_t total);

    /** @brief Show how the making of a reference ended. */
    void FinishCreation(Mode mode, const std::expected<ReferenceCreated, ReferenceCreationFailure>& result);

    /** @brief Forget the reference that is no longer being made. */
    void EndCreation();

    /** @brief Show that something unexpected happened, and where to read about it. */
    void ShowUnexpectedError();

    void SetFoundText(const QString& text);
    void SetErrorText(const QString& text);

    /** @brief Get what is known about the reference of the mode on the screen, or `nullptr` when it has none. */
    [[nodiscard]] const ReferenceInfo* FindInfo() const noexcept;

    CJobThread& m_jobThread;
    CReferenceCreation& m_creation;
    const std::filesystem::path m_logFile;
    Mode m_mode = Mode::Dataset;
    std::map<Mode, ReferenceInfo> m_infos; ///< A mode without a reference is not in it
    std::stop_source m_countStop;          ///< Stops the last counting only
    int m_iLastCounting = 0;               ///< Tells the last counting from those before it
    std::optional<RunningCreation> m_running;
    QString m_foundText;
    QString m_errorText;
};
