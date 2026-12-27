#include "ReferenceViewModel.h"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <format>
#include <optional>
#include <stop_token>
#include <string>
#include <utility>
#include <variant>

#include <QMetaObject>
#include <QObject>
#include <QString>
#include <QUrl>
#include <Qt>

#include "JobThread.h"
#include "LocalTime.h"
#include "Mode.h"
#include "Progress.h"
#include "ReferenceCreation.h"
#include "ReferenceInfo.h"

using namespace Qt::StringLiterals;

/** @brief Read which folder an address leads to. */
static std::filesystem::path GetPath(const QUrl& folder)
{
    return folder.toLocalFile().toStdString();
}

/** @brief Write a path for a person to read. */
static QString GetPathText(const std::filesystem::path& path)
{
    return QString::fromStdString(path.string());
}

/** @brief Write a time for a person to read, without the seconds. */
static QString GetTimeText(const LocalTime& time)
{
    return QString::fromStdString(std::format("{:04}-{:02}-{:02} {:02}:{:02}", time.iYear, time.iMonth, time.iDay, time.iHour, time.iMinute));
}

/** @brief Write the line for the status line that tells about a new reference. */
static QString GetStatusText(const ReferenceCreated& created)
{
    // Both values at once, because the name may contain a `%` that must stay.
    const QString status = u"검사 기준을 만들었습니다: %1 (정상 이미지 %2장)."_s.arg(QString::fromStdString(created.info.sName), QString::number(created.info.iImageCount));
    return created.excludedCount > 0 ? status + u" 읽지 못했거나 부품을 찾지 못한 %1장은 뺐습니다."_s.arg(created.excludedCount) : status;
}

// One function for each type of failure, as in the table in the specification. A type without its function does not compile.

static QString GetProblemText(const TooFewImages& failure)
{
    return u"정상 이미지가 20장 이상 필요합니다. 이 폴더에서 쓸 수 있는 이미지는 %1장입니다."_s.arg(failure.usableCount);
}

static QString GetProblemText(const ImageSizeDiffers& failure)
{
    return u"이미지의 크기가 모두 같아야 합니다. 크기가 다른 이미지: %1"_s.arg(GetPathText(failure.file));
}

static QString GetProblemText(const ReferenceNotSaved&)
{
    return u"검사 기준을 저장하지 못했습니다. 디스크의 남은 공간을 확인해 주세요."_s;
}

static QString GetProblemText(const CreationCancelled&)
{
    // Somebody wanted this, so it is no problem.
    return {};
}

CReferenceViewModel::CReferenceViewModel(CJobThread& jobThread, CReferenceCreation& creation, std::filesystem::path logFile)
    : m_jobThread{jobThread},
      m_creation{creation},
      m_logFile{std::move(logFile)}
{
}

void CReferenceViewModel::SetMode(Mode mode)
{
    if (mode == m_mode)
    {
        return;
    }

    m_mode = mode;
    emit InfoChanged();
}

void CReferenceViewModel::SetInfo(Mode mode, const std::optional<ReferenceInfo>& info)
{
    if (info)
    {
        m_infos.insert_or_assign(mode, *info);
    }
    else
    {
        m_infos.erase(mode);
    }

    if (mode == m_mode)
    {
        emit InfoChanged();
    }
}

bool CReferenceViewModel::Has(Mode mode) const noexcept
{
    return m_infos.contains(mode);
}

// The jobs below run on the job thread. They touch no member that changes and only queue copies, which Qt hands over in
// their order and drops when this object is destroyed first.

void CReferenceViewModel::CountImages(const QUrl& folder)
{
    ForgetCount();
    SetErrorText({});

    const int iCounting = m_iLastCounting;
    const CJobThread::Job job = [this, iCounting, path = GetPath(folder)](const std::stop_token& stopToken) {
        const std::optional<ReferenceImageCount> count = m_creation.CountImages(path, stopToken);
        QMetaObject::invokeMethod(this, [this, iCounting, count] { ShowCount(iCounting, count); }, Qt::QueuedConnection);
    };
    const auto showFailure = [this, iCounting] {
        // A creation that started meanwhile tells itself how it ends.
        if (iCounting == m_iLastCounting && !IsCreating())
        {
            ShowUnexpectedError();
        }
    };
    m_countStop = m_jobThread.Post(job, [this, showFailure] { QMetaObject::invokeMethod(this, showFailure, Qt::QueuedConnection); });
}

void CReferenceViewModel::Create(const QString& name, const QUrl& folder)
{
    if (IsCreating())
    {
        return;
    }

    SetErrorText({});

    const CJobThread::Job job = [this, mode = m_mode, sName = name.toStdString(), path = GetPath(folder)](const std::stop_token& stopToken) {
        const ProgressCallback onProgress = [this](size_t done, size_t total) {
            QMetaObject::invokeMethod(this, [this, done, total] { ShowProgress(done, total); }, Qt::QueuedConnection);
        };
        const std::expected<ReferenceCreated, ReferenceCreationFailure> result = m_creation.Run(mode, sName, path, onProgress, stopToken);
        QMetaObject::invokeMethod(this, [this, mode, result] { FinishCreation(mode, result); }, Qt::QueuedConnection);
    };
    const auto showFailure = [this] {
        ShowUnexpectedError();
        EndCreation();
    };
    m_running = RunningCreation{.stopSource = m_jobThread.Post(job, [this, showFailure] { QMetaObject::invokeMethod(this, showFailure, Qt::QueuedConnection); })};
    emit CreatingChanged();
}

void CReferenceViewModel::Cancel()
{
    // The job of a creation may still wait for the counting to end.
    ForgetCount();
    SetErrorText({});
    if (m_running)
    {
        m_running->stopSource.request_stop();
    }
}

bool CReferenceViewModel::Exists() const noexcept
{
    return Has(m_mode);
}

QString CReferenceViewModel::GetName() const
{
    const ReferenceInfo* const pInfo = FindInfo();
    return pInfo != nullptr ? QString::fromStdString(pInfo->sName) : QString{};
}

QString CReferenceViewModel::GetDetailText() const
{
    const ReferenceInfo* const pInfo = FindInfo();
    return pInfo != nullptr ? u"정상 이미지 %1장 · %2"_s.arg(QString::number(pInfo->iImageCount), GetTimeText(pInfo->createdAt)) : QString{};
}

QString CReferenceViewModel::GetFoundText() const
{
    return m_foundText;
}

bool CReferenceViewModel::IsCreating() const noexcept
{
    return m_running.has_value();
}

int CReferenceViewModel::GetProgressDone() const noexcept
{
    return m_running ? m_running->iDone : 0;
}

int CReferenceViewModel::GetProgressTotal() const noexcept
{
    return m_running ? m_running->iTotal : 0;
}

bool CReferenceViewModel::IsComputing() const noexcept
{
    return GetProgressTotal() > 0 && GetProgressDone() == GetProgressTotal();
}

QString CReferenceViewModel::GetErrorText() const
{
    return m_errorText;
}

void CReferenceViewModel::ForgetCount()
{
    m_countStop.request_stop();
    ++m_iLastCounting;
    SetFoundText({});
}

void CReferenceViewModel::ShowCount(int iCounting, const std::optional<ReferenceImageCount>& count)
{
    if (iCounting != m_iLastCounting || !count)
    {
        return;
    }

    const QString found = u"정상 이미지 %1장을 찾았습니다."_s.arg(count->foundCount);
    SetFoundText(count->foundCount > count->usedCount ? found + u" 그 가운데 %1장을 고르게 골라 씁니다."_s.arg(count->usedCount) : found);
}

void CReferenceViewModel::ShowProgress(size_t done, size_t total)
{
    const int iDone = static_cast<int>(done);
    const int iTotal = static_cast<int>(total);
    if (m_running->stopSource.stop_requested() || (iDone == m_running->iDone && iTotal == m_running->iTotal))
    {
        return;
    }

    m_running->iDone = iDone;
    m_running->iTotal = iTotal;
    emit ProgressChanged();
}

void CReferenceViewModel::FinishCreation(Mode mode, const std::expected<ReferenceCreated, ReferenceCreationFailure>& result)
{
    // After a cancel the window may already show another folder, so its texts stay as they are.
    const bool bCancelled = m_running->stopSource.stop_requested();
    if (result)
    {
        // The reference is in use even when somebody cancelled while it was being saved.
        if (!bCancelled)
        {
            ForgetCount();
        }

        SetInfo(mode, result->info);
        EndCreation();
        emit Created(GetStatusText(*result));
        return;
    }

    if (!bCancelled)
    {
        SetErrorText(std::visit([](const auto& failure) { return GetProblemText(failure); }, result.error()));
    }

    EndCreation();
}

void CReferenceViewModel::EndCreation()
{
    const bool bProgressShown = m_running->iTotal > 0;
    m_running.reset();
    emit CreatingChanged();
    if (bProgressShown)
    {
        emit ProgressChanged();
    }
}

void CReferenceViewModel::ShowUnexpectedError()
{
    SetErrorText(u"예상하지 못한 오류로 검사 기준을 만들지 못했습니다. 자세한 내용은 로그 파일에 있습니다: %1"_s.arg(GetPathText(m_logFile)));
}

void CReferenceViewModel::SetFoundText(const QString& text)
{
    if (text == m_foundText)
    {
        return;
    }

    m_foundText = text;
    emit FoundTextChanged();
}

void CReferenceViewModel::SetErrorText(const QString& text)
{
    if (text == m_errorText)
    {
        return;
    }

    m_errorText = text;
    emit ErrorTextChanged();
}

const ReferenceInfo* CReferenceViewModel::FindInfo() const noexcept
{
    const auto found = m_infos.find(m_mode);
    return found != m_infos.end() ? &found->second : nullptr;
}
