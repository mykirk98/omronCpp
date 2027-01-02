#pragma once

#include <chrono>
#include <compare>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include "Brightness.h"
#include "CameraActions.h"
#include "CameraPreset.h"
#include "CameraRow.h"
#include "CameraSettings.h"

class CCameraEvents;
class CCameraNoticeBoard;
class CCameraTuning;
class CJobThread;

/**
 * @brief The settings, the brightness and the presets of the selected camera. A slider that a person moves stays under the hand and belongs to the camera on which the hand took it, while the texts always tell what the camera uses.
 */
class CCameraSettingsViewModel final : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(CameraSettingsViewModel)
    QML_UNCREATABLE("CameraSettingsViewModel is made in C++")
    Q_PROPERTY(QString kind READ GetKind NOTIFY Changed)
    Q_PROPERTY(QString hintText READ GetHintText NOTIFY Changed)
    Q_PROPERTY(bool canChange READ CanChange NOTIFY Changed)
    Q_PROPERTY(bool canUsePresets READ CanUsePresets NOTIFY Changed)
    Q_PROPERTY(QString exposureText READ GetExposureText NOTIFY Changed)
    Q_PROPERTY(QString gainText READ GetGainText NOTIFY Changed)
    Q_PROPERTY(QString frameRateText READ GetFrameRateText NOTIFY Changed)
    Q_PROPERTY(QString balanceText READ GetBalanceText NOTIFY Changed)
    Q_PROPERTY(double exposurePosition READ GetExposurePosition NOTIFY Changed)
    Q_PROPERTY(double gain READ GetGain NOTIFY Changed)
    Q_PROPERTY(double gainMinimum READ GetGainMinimum NOTIFY Changed)
    Q_PROPERTY(double gainMaximum READ GetGainMaximum NOTIFY Changed)
    Q_PROPERTY(int frameRate READ GetFrameRate NOTIFY Changed)
    Q_PROPERTY(int frameRateMaximum READ GetFrameRateMaximum NOTIFY Changed)
    Q_PROPERTY(bool color READ IsColor NOTIFY Changed)
    Q_PROPERTY(bool balancing READ IsBalancing NOTIFY Changed)
    Q_PROPERTY(QList<double> histogram READ GetHistogram NOTIFY HistogramChanged)
    Q_PROPERTY(QString clippedText READ GetClippedText NOTIFY HistogramChanged)
    Q_PROPERTY(bool clippedHigh READ IsClippedHigh NOTIFY HistogramChanged)
    Q_PROPERTY(QStringList presetNames READ GetPresetNames NOTIFY PresetNamesChanged)
    Q_PROPERTY(QString defaultPresetName READ GetDefaultPresetName NOTIFY Changed)
    Q_PROPERTY(QString saveErrorText READ GetSaveErrorText NOTIFY SaveErrorTextChanged)

public:
    static constexpr std::chrono::milliseconds SEND_INTERVAL{100}; ///< Shortest time from when a camera took a value of a slider to when it gets the next one

    /**
     * @param cameraThread Runs the jobs of this object; must outlive this object, and end those jobs before this object is destroyed.
     * @param tuning Changes the cameras and keeps the presets, on the camera thread; must outlive those jobs.
     * @param notices Tells a person about an unexpected error, on the camera thread; must outlive those jobs.
     * @param events Tells how the cameras are doing, what they use and how bright their images are.
     * @param logFile Full path of the log file, which the notice names after an unexpected error.
     */
    CCameraSettingsViewModel(CJobThread& cameraThread, CCameraTuning& tuning, CCameraNoticeBoard& notices, const CCameraEvents& events, std::filesystem::path logFile);

    /**
     * @brief Load the presets, once when the program starts and before a person can save one.
     */
    void StartUp();

    /**
     * @brief Show what is known about another camera at once, which only `CCameraDeskViewModel` decides, because the selection that `CCameraEvents` tells can be older than the last click.
     * @param serialNumber Serial number of the selected camera, or nothing when none is selected.
     */
    void SetSelected(const std::optional<std::string>& serialNumber);

    /**
     * @brief Send an exposure time to the camera, or the newest one as soon as `SEND_INTERVAL` allows it.
     * @param position Position of the slider on its logarithmic scale, from 0 to 1.
     * @param bReleased Whether no hand is on the slider any more, which QML must tell once after each time that it told otherwise.
     */
    Q_INVOKABLE void SetExposurePosition(double position, bool bReleased);

    /**
     * @brief Send a gain to the camera, or the newest one as soon as `SEND_INTERVAL` allows it.
     * @param value Gain in dB, from `GetGainMinimum` to `GetGainMaximum`.
     * @param bReleased Same as for `SetExposurePosition`.
     */
    Q_INVOKABLE void SetGain(double value, bool bReleased);

    /**
     * @brief Send a frame rate to the camera, or the newest one as soon as `SEND_INTERVAL` allows it.
     * @param iValue Images per second, from 1 to `GetFrameRateMaximum`.
     * @param bReleased Same as for `SetExposurePosition`.
     */
    Q_INVOKABLE void SetFrameRate(int iValue, bool bReleased);

    /**
     * @brief Let the selected camera adjust its white balance once, unless it is a grey one.
     */
    Q_INVOKABLE void BalanceOnce();

    /**
     * @brief Let the selected camera give up adjusting its white balance.
     */
    Q_INVOKABLE void StopBalance();

    /**
     * @brief Send the values of a preset to the selected camera, after every value that a slider still has for it.
     * @param iIndex Position in the list of `GetPresetNames`; another one changes nothing.
     */
    Q_INVOKABLE void LoadPreset(int iIndex);

    /**
     * @brief Tell whether saving under a name would replace a preset for the model of the selected camera.
     * @param name Name that a person typed, whose blanks at the ends do not count.
     */
    [[nodiscard]] Q_INVOKABLE bool HasPreset(const QString& name) const;

    /**
     * @brief Save the values of the selected camera as a preset, which ends with `PresetSaved` or with a text from `GetSaveErrorText`.
     * @param name Name that a person typed, with more than blanks in it.
     */
    Q_INVOKABLE void SavePreset(const QString& name);

    /**
     * @brief Send every value that still waits for a camera at once, so that a set requested after this call is captured with it, while one that a person chooses later may reach its camera only after that set.
     */
    void SendWaiting();

    /**
     * @brief Tell whether there are values to show.
     * @return `values`, or `hint` when only `GetHintText` has something to show.
     */
    [[nodiscard]] QString GetKind() const;

    /**
     * @brief Get what a person should know instead of the values, or below them when they cannot be changed.
     * @return Text about the state of the selected camera, empty while it is connected.
     */
    [[nodiscard]] QString GetHintText() const;

    /**
     * @brief Tell whether the settings of the selected camera can be changed.
     */
    [[nodiscard]] bool CanChange() const;

    /**
     * @brief Tell whether a preset can be loaded and saved, which has to wait from the press on `BalanceOnce` until the white balance is adjusted.
     */
    [[nodiscard]] bool CanUsePresets() const;

    /**
     * @brief Get the exposure time that the camera uses.
     * @return Value with its unit, or an empty text without values.
     */
    [[nodiscard]] QString GetExposureText() const;

    /**
     * @brief Get the gain that the camera uses.
     * @return Value with its unit, or an empty text without values.
     */
    [[nodiscard]] QString GetGainText() const;

    /**
     * @brief Get the frame rate that the camera uses.
     * @return Whole number with its unit, or an empty text without values.
     */
    [[nodiscard]] QString GetFrameRateText() const;

    /**
     * @brief Get the white balance that the camera uses.
     * @return Values of red and blue, or that the camera has none, or an empty text without values.
     */
    [[nodiscard]] QString GetBalanceText() const;

    /**
     * @brief Get where the slider of the exposure time is.
     * @return Position on its logarithmic scale from 0 to 1, or 0 without values.
     */
    [[nodiscard]] double GetExposurePosition() const;

    /**
     * @brief Get where the slider of the gain is.
     * @return Gain in dB, or 0 without values.
     */
    [[nodiscard]] double GetGain() const;

    /**
     * @brief Get the lower end of the slider of the gain.
     * @return Gain in dB, or 0 without values.
     */
    [[nodiscard]] double GetGainMinimum() const;

    /**
     * @brief Get the upper end of the slider of the gain.
     * @return Gain in dB, or 0 without values.
     */
    [[nodiscard]] double GetGainMaximum() const;

    /**
     * @brief Get where the slider of the frame rate is.
     * @return Images per second, or 0 without values.
     */
    [[nodiscard]] int GetFrameRate() const;

    /**
     * @brief Get the upper end of the slider of the frame rate, whose lower end is 1.
     * @return Images per second, or 0 without values.
     */
    [[nodiscard]] int GetFrameRateMaximum() const;

    /**
     * @brief Tell whether the values are those of a color camera.
     */
    [[nodiscard]] bool IsColor() const;

    /**
     * @brief Tell whether the selected camera says that it adjusts its white balance.
     */
    [[nodiscard]] bool IsBalancing() const;

    /**
     * @brief Get how the brightness of the newest image of the selected camera is distributed.
     * @return Share of the pixels in each of the `Brightness::BIN_COUNT` bins, or an empty list unless the camera is connected and sent an image.
     */
    [[nodiscard]] QList<double> GetHistogram() const;

    /**
     * @brief Get how much of that image is as bright as it can be.
     * @return Share in percent, or an empty text without an image.
     */
    [[nodiscard]] QString GetClippedText() const;

    /**
     * @brief Tell whether so much of that image is as bright as it can be that a person should do something about it.
     */
    [[nodiscard]] bool IsClippedHigh() const;

    /**
     * @brief Get the presets for the model of the selected camera.
     * @return Names in their order.
     */
    [[nodiscard]] QStringList GetPresetNames() const;

    /**
     * @brief Get the name that a person can start from when saving a preset.
     * @return Name of the selected camera, or an empty text without one.
     */
    [[nodiscard]] QString GetDefaultPresetName() const;

    /**
     * @brief Get why the last preset was not saved, which stays until the next `SavePreset`, so that a window opened after that try must not show it.
     * @return Text of the problem, or an empty text without one.
     */
    [[nodiscard]] QString GetSaveErrorText() const;

signals:
    /**
     * @brief Tell that anything may be different for which no other signal is there.
     */
    void Changed();

    /**
     * @brief Tell that the brightness of another image is there, or none any more.
     */
    void HistogramChanged();

    /**
     * @brief Tell that the list of presets is a different one.
     */
    void PresetNamesChanged();

    /**
     * @brief Tell that there is another problem with saving, or none any more.
     */
    void SaveErrorTextChanged();

    /**
     * @brief Tell that a preset was saved, after the list of presets has it.
     */
    void PresetSaved();

private:
    /** @brief The slider of a setting for one camera. */
    struct Slider
    {
        std::string sSerialNumber;                       ///< Serial number of the camera
        CameraSetting setting = CameraSetting::Exposure; ///< Setting that it changes

        auto operator<=>(const Slider&) const = default;
    };

    /** @brief What a person chose with a slider, on its way to the camera. */
    struct Outbox
    {
        double newest = 0.0;   ///< Last value that a person chose, in the unit of the setting
        bool bWaiting = false; ///< `newest` still has to be sent, or sent again because a set kept the camera from taking it
        int iRunning = 0;      ///< Jobs that send a value and have not ended
        QTimer pause;          ///< Runs for `SEND_INTERVAL` after the last of those jobs
    };

    /** @brief What a camera told about its settings. */
    struct ToldSettings
    {
        CameraSettings settings; ///< Values that the camera uses, or used until it was lost or lent
        bool bBalancing = false; ///< The camera is adjusting its white balance
    };

    /** @brief Do something later on the thread of this object, which may be called from any thread. */
    void QueueOnScreen(std::function<void()> show);

    /** @brief Do something on the camera thread, and then something on this thread, also after an unexpected error, which a person is told about. */
    void PostJob(const std::function<void()>& work, const std::function<void()>& onEnded);

    /** @brief Take over another list of cameras. */
    void ShowRows(const std::vector<CameraRow>& rows);

    /** @brief Take over what a camera uses. */
    void ShowSettings(const std::string& sSerialNumber, const CameraSettings& settings, bool bBalancing);

    /** @brief Take over the brightness of an image. */
    void ShowBrightness(const std::optional<CameraBrightness>& brightness);

    /** @brief Take over which set is being captured, if any, during which no camera takes a value. */
    void ShowCapture(const std::optional<size_t>& capturingSetNumber);

    /** @brief Take over the presets of every model. */
    void ShowPresets(const std::vector<CCameraPreset>& presets);

    /** @brief Show the selected camera after another one was selected or the list changed. */
    void ShowSelected();

    /** @brief List the presets for the model of the selected camera again. */
    void ListPresetNames();

    /** @brief Take over a value from a slider and send it as soon as possible. */
    void ChooseValue(CameraSetting setting, double value, bool bReleased);

    /** @brief Get the outbox of a slider, which is made for its first value. */
    Outbox& GetOutbox(const Slider& slider);

    /** @brief Send the value that waits in an outbox now, if there is one and no set is being captured. */
    void SendOutbox(const Slider& slider);

    /** @brief Send every value that waits for a camera now, so that a job posted after this comes after them. */
    void SendOutboxesOf(const std::string& sSerialNumber);

    /** @brief Count a job that sent a value as ended, and let the camera rest before the next one. */
    void FinishSending(const Slider& slider);

    /** @brief Show how the saving of a preset ended. */
    void FinishSaving(const std::optional<std::vector<CCameraPreset>>& saved);

    void SetSaveErrorText(const QString& text);

    /** @brief Find the line of the selected camera, or `nullptr` when there is none. */
    [[nodiscard]] const CameraRow* FindSelectedRow() const;

    /** @brief Find what the selected camera told about its settings, or `nullptr` when a person sees a hint instead. */
    [[nodiscard]] const ToldSettings* FindShown() const;

    /** @brief Find the brightness to show, or `nullptr` when there is none of the selected camera. */
    [[nodiscard]] const Brightness* FindBrightness() const;

    [[nodiscard]] CameraActions GetActions() const;

    /** @brief Write a value that the selected camera uses, or an empty text without values. */
    [[nodiscard]] QString GetText(CameraSetting setting) const;

    /** @brief Find out which camera the slider on the screen changes: the one on which a hand took it, or else the selected one, which there must be. */
    [[nodiscard]] Slider GetSlider(CameraSetting setting) const;

    /** @brief Get the range of the slider on the screen and where it is, which are 0 without values. */
    [[nodiscard]] SettingValue GetSliderValue(CameraSetting setting) const;

    CJobThread& m_cameraThread;
    CCameraTuning& m_tuning;       ///< Only for the jobs
    CCameraNoticeBoard& m_notices; ///< Only for the jobs
    const std::filesystem::path m_logFile;
    std::vector<CameraRow> m_rows;
    std::optional<std::string> m_selected;        ///< Serial number of a camera
    std::map<std::string, ToldSettings> m_told;   ///< By serial number, for every camera that was ever connected
    std::set<std::string> m_startingBalances;     ///< Serial numbers of the cameras whose job to start the white balance has not ended
    std::map<Slider, Outbox> m_outboxes;          ///< For every slider that was ever moved
    std::optional<Slider> m_held;                 ///< Slider with a hand on it; there is none while `CanChange` is false, because QML disables the sliders then
    bool m_bCapturing = false;                    ///< A set is being captured
    std::optional<CameraBrightness> m_brightness; ///< What came last, which can be that of a camera selected before
    std::vector<CCameraPreset> m_presets;         ///< Presets of every model
    std::vector<std::string> m_presetNames;       ///< Names in the order of the list
    QString m_saveErrorText;
};
