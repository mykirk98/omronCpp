#include "CameraSettingsViewModel.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <ranges>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

#include <QList>
#include <QMetaObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <Qt>

#include "Brightness.h"
#include "CameraActions.h"
#include "CameraDescriptor.h"
#include "CameraEvents.h"
#include "CameraNoticeBoard.h"
#include "CameraPreset.h"
#include "CameraRow.h"
#include "CameraSettings.h"
#include "CameraStatus.h"
#include "CameraTuning.h"
#include "JobThread.h"
#include "NameOrder.h"
#include "Notice.h"
#include "SettingRules.h"
#include "SettingText.h"

using namespace Qt::StringLiterals;

/** @brief Largest share of an image that may be as bright as it can be without a warning. */
static constexpr double HIGH_CLIPPED_SHARE = 0.01;

/** @brief Tell whether a camera has values from its connection to the camera workspace, unlike one that only the inspection is connected to. */
static bool HasValues(const CameraRow& row) noexcept
{
    return row.bChecked && (row.status == CameraStatus::Connected || row.status == CameraStatus::Lost || row.status == CameraStatus::Inspecting);
}

/** @brief Look up what a person should know about a camera that cannot be changed now, or give an empty text for one that can. */
static QString GetHint(CameraStatus status)
{
    switch (status)
    {
    case CameraStatus::Found:
    case CameraStatus::Connecting:
        return u"카메라를 연결하고 고르면 설정이 여기에 나옵니다."_s;
    case CameraStatus::Connected:
        return {};
    case CameraStatus::Lost:
        return u"다시 연결되면 이 값을 다시 보냅니다."_s;
    case CameraStatus::InUse:
        return u"다른 프로그램이 쓰고 있는 카메라입니다."_s;
    case CameraStatus::Inspecting:
        return u"검사가 쓰는 동안에는 바꿀 수 없습니다."_s;
    }

    return {};
}

/** @brief Find where a value is between the ends of its range on a logarithmic scale, from 0 to 1. */
static double GetLogPosition(const SettingValue& value)
{
    return std::log(value.value / value.minimum) / std::log(value.maximum / value.minimum);
}

/** @brief Find the value at a position from 0 to 1 on the logarithmic scale of a range. */
static double GetValueAt(double position, const SettingValue& range)
{
    // Rounding must not carry the value over an end of the range, because the camera would refuse it.
    return std::clamp(range.minimum * std::pow(range.maximum / range.minimum, position), range.minimum, range.maximum);
}

CCameraSettingsViewModel::CCameraSettingsViewModel(CJobThread& cameraThread, CCameraTuning& tuning, CCameraNoticeBoard& notices, const CCameraEvents& events, std::filesystem::path logFile)
    : m_cameraThread{cameraThread},
      m_tuning{tuning},
      m_notices{notices},
      m_logFile{std::move(logFile)}
{
    connect(&events, &CCameraEvents::RosterChanged, this, &CCameraSettingsViewModel::ShowRows);
    connect(&events, &CCameraEvents::SettingsChanged, this, &CCameraSettingsViewModel::ShowSettings);
    connect(&events, &CCameraEvents::BrightnessChanged, this, &CCameraSettingsViewModel::ShowBrightness);
    connect(&events, &CCameraEvents::CaptureChanged, this, &CCameraSettingsViewModel::ShowCapture);
}

// The jobs below run on the camera thread. They touch no member that changes and only queue copies, which Qt hands over
// in their order, after what CCameraEvents got from the same job, and drops when this object is destroyed first.

void CCameraSettingsViewModel::StartUp()
{
    const auto load = [this] {
        const std::vector<CCameraPreset> presets = m_tuning.StartUp();
        QueueOnScreen([this, presets] { ShowPresets(presets); });
    };
    PostJob(load, [] {});
}

void CCameraSettingsViewModel::SetSelected(const std::optional<std::string>& serialNumber)
{
    m_selected = serialNumber;
    ShowSelected();
}

void CCameraSettingsViewModel::SetExposurePosition(double position, bool bReleased)
{
    ChooseValue(CameraSetting::Exposure, GetValueAt(position, GetSliderValue(CameraSetting::Exposure)), bReleased);
}

void CCameraSettingsViewModel::SetGain(double value, bool bReleased)
{
    ChooseValue(CameraSetting::Gain, value, bReleased);
}

void CCameraSettingsViewModel::SetFrameRate(int iValue, bool bReleased)
{
    ChooseValue(CameraSetting::FrameRate, iValue, bReleased);
}

void CCameraSettingsViewModel::BalanceOnce()
{
    if (!CanChange() || !IsColor() || !m_startingBalances.insert(*m_selected).second)
    {
        return;
    }

    const auto start = [this, sSerialNumber = *m_selected, now = std::chrono::steady_clock::now()] { m_tuning.BalanceOnce(sSerialNumber, now); };
    PostJob(start, [this, sSerialNumber = *m_selected] {
        // The camera has told by now that it began, so the presets stay out of reach without a gap.
        m_startingBalances.erase(sSerialNumber);
        emit Changed();
    });
    emit Changed();
}

void CCameraSettingsViewModel::StopBalance()
{
    if (CanChange())
    {
        PostJob([this, sSerialNumber = *m_selected] { m_tuning.StopBalance(sSerialNumber); }, [] {});
    }
}

void CCameraSettingsViewModel::LoadPreset(int iIndex)
{
    if (!CanUsePresets() || iIndex < 0 || static_cast<size_t>(iIndex) >= m_presetNames.size())
    {
        return;
    }

    SendOutboxesOf(*m_selected);
    PostJob([this, sSerialNumber = *m_selected, sName = m_presetNames[static_cast<size_t>(iIndex)]] { m_tuning.LoadPreset(sSerialNumber, sName, std::chrono::steady_clock::now()); }, [] {});
}

bool CCameraSettingsViewModel::HasPreset(const QString& name) const
{
    return std::ranges::contains(m_presetNames, presets::TrimName(name.toStdString()));
}

void CCameraSettingsViewModel::SavePreset(const QString& name)
{
    if (!CanUsePresets())
    {
        // The connection may have ended while a person typed the name.
        FinishSaving(std::nullopt);
        return;
    }

    SetSaveErrorText({});
    SendOutboxesOf(*m_selected);
    const CJobThread::Job job = [this, sSerialNumber = *m_selected, sName = name.toStdString()](const std::stop_token&) {
        const std::optional<std::vector<CCameraPreset>> saved = m_tuning.SavePreset(sSerialNumber, sName);
        QueueOnScreen([this, saved] { FinishSaving(saved); });
    };
    m_cameraThread.Post(job, [this] { QueueOnScreen([this] { FinishSaving(std::nullopt); }); });
}

void CCameraSettingsViewModel::SendWaiting()
{
    for (const Slider& slider : std::views::keys(m_outboxes))
    {
        SendOutbox(slider);
    }
}

QString CCameraSettingsViewModel::GetKind() const
{
    return FindShown() != nullptr ? u"values"_s : u"hint"_s;
}

QString CCameraSettingsViewModel::GetHintText() const
{
    const CameraRow* const pRow = FindSelectedRow();
    return GetHint(pRow != nullptr ? pRow->status : CameraStatus::Found);
}

bool CCameraSettingsViewModel::CanChange() const
{
    return GetActions().bChangeSettings;
}

bool CCameraSettingsViewModel::CanUsePresets() const
{
    return GetActions().bUsePresets;
}

QString CCameraSettingsViewModel::GetExposureText() const
{
    return GetText(CameraSetting::Exposure);
}

QString CCameraSettingsViewModel::GetGainText() const
{
    return GetText(CameraSetting::Gain);
}

QString CCameraSettingsViewModel::GetFrameRateText() const
{
    return GetText(CameraSetting::FrameRate);
}

QString CCameraSettingsViewModel::GetBalanceText() const
{
    if (FindShown() == nullptr)
    {
        return {};
    }

    return IsColor() ? u"빨강 %1 · 파랑 %2"_s.arg(GetText(CameraSetting::BalanceRed), GetText(CameraSetting::BalanceBlue)) : u"흑백 카메라에는 없음"_s;
}

double CCameraSettingsViewModel::GetExposurePosition() const
{
    return FindShown() != nullptr ? GetLogPosition(GetSliderValue(CameraSetting::Exposure)) : 0.0;
}

double CCameraSettingsViewModel::GetGain() const
{
    return GetSliderValue(CameraSetting::Gain).value;
}

double CCameraSettingsViewModel::GetGainMinimum() const
{
    return GetSliderValue(CameraSetting::Gain).minimum;
}

double CCameraSettingsViewModel::GetGainMaximum() const
{
    return GetSliderValue(CameraSetting::Gain).maximum;
}

int CCameraSettingsViewModel::GetFrameRate() const
{
    return static_cast<int>(GetSliderValue(CameraSetting::FrameRate).value);
}

int CCameraSettingsViewModel::GetFrameRateMaximum() const
{
    return static_cast<int>(GetSliderValue(CameraSetting::FrameRate).maximum);
}

bool CCameraSettingsViewModel::IsColor() const
{
    const ToldSettings* const pShown = FindShown();
    return pShown != nullptr && pShown->settings.balance.has_value();
}

bool CCameraSettingsViewModel::IsBalancing() const
{
    const ToldSettings* const pShown = FindShown();
    return pShown != nullptr && pShown->bBalancing;
}

QList<double> CCameraSettingsViewModel::GetHistogram() const
{
    const Brightness* const pBrightness = FindBrightness();
    return pBrightness != nullptr ? QList<double>{pBrightness->shares.begin(), pBrightness->shares.end()} : QList<double>{};
}

QString CCameraSettingsViewModel::GetClippedText() const
{
    const Brightness* const pBrightness = FindBrightness();
    return pBrightness != nullptr ? QString::number(pBrightness->clippedShare * 100.0, 'f', 1) + u'%' : QString{};
}

bool CCameraSettingsViewModel::IsClippedHigh() const
{
    const Brightness* const pBrightness = FindBrightness();
    return pBrightness != nullptr && pBrightness->clippedShare > HIGH_CLIPPED_SHARE;
}

QStringList CCameraSettingsViewModel::GetPresetNames() const
{
    QStringList names;
    for (const std::string& sName : m_presetNames)
    {
        names.append(QString::fromStdString(sName));
    }

    return names;
}

QString CCameraSettingsViewModel::GetDefaultPresetName() const
{
    const CameraRow* const pRow = FindSelectedRow();
    return pRow != nullptr ? QString::fromStdString(GetCameraName(pRow->camera)) : QString{};
}

QString CCameraSettingsViewModel::GetSaveErrorText() const
{
    return m_saveErrorText;
}

void CCameraSettingsViewModel::QueueOnScreen(std::function<void()> show)
{
    QMetaObject::invokeMethod(this, std::move(show), Qt::QueuedConnection);
}

void CCameraSettingsViewModel::PostJob(const std::function<void()>& work, const std::function<void()>& onEnded)
{
    const CJobThread::Job job = [this, work, onEnded](const std::stop_token&) {
        work();
        QueueOnScreen(onEnded);
    };
    m_cameraThread.Post(job, [this, onEnded] {
        m_notices.ShowLogged(UnexpectedError{.logFile = m_logFile});
        QueueOnScreen(onEnded);
    });
}

void CCameraSettingsViewModel::ShowRows(const std::vector<CameraRow>& rows)
{
    m_rows = rows;
    ShowSelected();
}

void CCameraSettingsViewModel::ShowSettings(const std::string& sSerialNumber, const CameraSettings& settings, bool bBalancing)
{
    m_told.insert_or_assign(sSerialNumber, ToldSettings{.settings = settings, .bBalancing = bBalancing});
    emit Changed();
}

void CCameraSettingsViewModel::ShowBrightness(const std::optional<CameraBrightness>& brightness)
{
    m_brightness = brightness;
    emit HistogramChanged();
}

void CCameraSettingsViewModel::ShowCapture(const std::optional<size_t>& capturingSetNumber)
{
    m_bCapturing = capturingSetNumber.has_value();
    if (m_bCapturing)
    {
        m_held.reset();
        for (Outbox& outbox : std::views::values(m_outboxes))
        {
            // The jobs before the request have ended, so one that still runs came behind it, and no camera takes its value.
            outbox.bWaiting = outbox.bWaiting || outbox.iRunning > 0;
        }
    }
    else
    {
        SendWaiting();
    }

    emit Changed();
}

void CCameraSettingsViewModel::ShowPresets(const std::vector<CCameraPreset>& presets)
{
    m_presets = presets;
    ListPresetNames();
}

void CCameraSettingsViewModel::ShowSelected()
{
    if (!CanChange())
    {
        // Its last value is in the outbox and still goes to its camera.
        m_held.reset();
    }

    ListPresetNames();
    emit Changed();
    emit HistogramChanged();
}

void CCameraSettingsViewModel::ListPresetNames()
{
    std::vector<std::string> listed;
    if (const CameraRow* const pRow = FindSelectedRow())
    {
        for (const CCameraPreset& preset : m_presets)
        {
            if (preset.GetData().sModel == pRow->camera.sModelName)
            {
                listed.push_back(preset.GetData().sName);
            }
        }
    }
    std::ranges::sort(listed, names::Less);

    // Told only then, because the list on the screen would lose the choice of a person each time.
    if (listed != m_presetNames)
    {
        m_presetNames = std::move(listed);
        emit PresetNamesChanged();
    }
}

void CCameraSettingsViewModel::ChooseValue(CameraSetting setting, double value, bool bReleased)
{
    if (!CanChange())
    {
        return;
    }

    const Slider slider = GetSlider(setting);
    m_held = bReleased ? std::nullopt : std::optional{slider};

    Outbox& outbox = GetOutbox(slider);
    outbox.newest = value;
    outbox.bWaiting = true;
    if (outbox.iRunning == 0 && !outbox.pause.isActive())
    {
        SendOutbox(slider);
    }

    emit Changed();
}

CCameraSettingsViewModel::Outbox& CCameraSettingsViewModel::GetOutbox(const Slider& slider)
{
    const auto [entry, bNew] = m_outboxes.try_emplace(slider);
    if (bNew)
    {
        QTimer& pause = entry->second.pause;
        pause.setSingleShot(true);
        pause.setTimerType(Qt::PreciseTimer);
        pause.setInterval(SEND_INTERVAL);
        connect(&pause, &QTimer::timeout, this, [this, slider] { SendOutbox(slider); });
    }

    return entry->second;
}

void CCameraSettingsViewModel::SendOutbox(const Slider& slider)
{
    Outbox& outbox = m_outboxes.at(slider);
    if (!outbox.bWaiting || m_bCapturing)
    {
        return;
    }

    outbox.bWaiting = false;
    outbox.pause.stop();
    ++outbox.iRunning;
    PostJob([this, slider, value = outbox.newest] { m_tuning.Set(slider.sSerialNumber, slider.setting, value, std::chrono::steady_clock::now()); }, [this, slider] { FinishSending(slider); });
}

void CCameraSettingsViewModel::SendOutboxesOf(const std::string& sSerialNumber)
{
    for (const Slider& slider : std::views::keys(m_outboxes))
    {
        if (slider.sSerialNumber == sSerialNumber)
        {
            SendOutbox(slider);
        }
    }
}

void CCameraSettingsViewModel::FinishSending(const Slider& slider)
{
    Outbox& outbox = m_outboxes.at(slider);
    --outbox.iRunning;
    if (outbox.iRunning == 0)
    {
        outbox.pause.start();
    }

    emit Changed();
}

void CCameraSettingsViewModel::FinishSaving(const std::optional<std::vector<CCameraPreset>>& saved)
{
    if (!saved)
    {
        SetSaveErrorText(u"설정을 저장하지 못했습니다. 디스크의 남은 공간을 확인해 주세요."_s);
        return;
    }

    ShowPresets(*saved);
    emit PresetSaved();
}

void CCameraSettingsViewModel::SetSaveErrorText(const QString& text)
{
    if (text == m_saveErrorText)
    {
        return;
    }

    m_saveErrorText = text;
    emit SaveErrorTextChanged();
}

const CameraRow* CCameraSettingsViewModel::FindSelectedRow() const
{
    const auto selected = std::ranges::find_if(m_rows, [this](const CameraRow& row) { return row.camera.sSerialNumber == m_selected; });
    return selected != m_rows.end() ? &*selected : nullptr;
}

const CCameraSettingsViewModel::ToldSettings* CCameraSettingsViewModel::FindShown() const
{
    const CameraRow* const pRow = FindSelectedRow();
    if (pRow == nullptr || !HasValues(*pRow))
    {
        return nullptr;
    }

    // A camera tells its settings before the list calls it connected.
    const auto told = m_told.find(pRow->camera.sSerialNumber);
    return told != m_told.end() ? &told->second : nullptr;
}

const Brightness* CCameraSettingsViewModel::FindBrightness() const
{
    const CameraRow* const pRow = FindSelectedRow();
    const bool bConnected = pRow != nullptr && pRow->status == CameraStatus::Connected;
    return bConnected && m_brightness && m_brightness->sSerialNumber == m_selected ? &m_brightness->brightness : nullptr;
}

CameraActions CCameraSettingsViewModel::GetActions() const
{
    const CameraRow* const pRow = FindSelectedRow();
    return GetCameraActions({
        .bCapturingSet = m_bCapturing,
        .selectedStatus = pRow != nullptr ? std::optional{pRow->status} : std::nullopt,
        .bBalancing = IsBalancing() || (m_selected && m_startingBalances.contains(*m_selected)),
    });
}

QString CCameraSettingsViewModel::GetText(CameraSetting setting) const
{
    const ToldSettings* const pShown = FindShown();
    return pShown != nullptr ? GetSettingText(setting, tuning::GetShownValue(setting, *tuning::FindValue(pShown->settings, setting))) : QString{};
}

CCameraSettingsViewModel::Slider CCameraSettingsViewModel::GetSlider(CameraSetting setting) const
{
    return m_held && m_held->setting == setting ? *m_held : Slider{.sSerialNumber = *m_selected, .setting = setting};
}

SettingValue CCameraSettingsViewModel::GetSliderValue(CameraSetting setting) const
{
    if (FindShown() == nullptr)
    {
        return {};
    }

    const Slider slider = GetSlider(setting);
    SettingValue shown = tuning::GetAdjustable(setting, *tuning::FindValue(m_told.at(slider.sSerialNumber).settings, setting));
    const auto outbox = m_outboxes.find(slider);
    if (outbox != m_outboxes.end() && (m_held == slider || outbox->second.bWaiting || outbox->second.iRunning > 0))
    {
        // The camera answers for a value from before, so its own one would pull the slider out of the hand or back for a moment.
        shown.value = outbox->second.newest;
    }

    return shown;
}
