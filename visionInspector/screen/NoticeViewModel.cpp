#include "NoticeViewModel.h"

#include <variant>

#include <QString>

#include "Mode.h"
#include "Notice.h"
#include "NoticeText.h"
#include "Overloaded.h"
#include "PathText.h"

using namespace Qt::StringLiterals;

namespace
{
/**
 * @brief What a notice shows.
 */
struct NoticeContent
{
    QString text;                              ///< What it tells a person
    NoticeAction action = NoticeAction::Close; ///< What its button asks for
};
} // namespace

/** @brief Name a mode the way the screen does. */
static QString GetModeText(Mode mode)
{
    return mode == Mode::Live ? u"실시간 캡처"_s : u"데이터셋"_s;
}

/** @brief Look up the text and the button of a notice. One line is one row of the table in the specification. */
static NoticeContent MakeContent(const Notice& notice)
{
    using enum NoticeAction;

    return std::visit(
        Overloaded{
            [](const CameraNotFound& value) { return NoticeContent{.text = GetNoticeText(value), .action = FindCameras}; },
            [](const CameraNotConnected& value) { return NoticeContent{.text = GetNoticeText(value), .action = Restart}; },
            [](const ImageNotArrived& value) { return NoticeContent{.text = u"카메라에서 이미지가 오지 않았습니다. 5초 동안 기다린 뒤 검사를 멈췄습니다. 그때까지 찍은 이미지 %1장은 남아 있습니다."_s.arg(value.capturedCount), .action = Restart}; },
            [](const LightNotResponding&) { return NoticeContent{.text = u"조명이 응답하지 않아 검사를 멈췄습니다."_s, .action = Restart}; },
            [](const ImageNotSaved& value) { return NoticeContent{.text = u"이미지를 저장하지 못해 검사를 멈췄습니다. 디스크의 남은 공간과 %1에 쓸 수 있는지 확인해 주세요."_s.arg(GetPathText(value.folder)), .action = Restart}; },
            [](const DiskSpaceLow& value) { return NoticeContent{.text = u"디스크의 남은 공간이 100GB보다 적어 촬영할 수 없습니다. 공간을 비운 뒤 다시 시작해 주세요. 지금 남은 공간은 %1GB입니다."_s.arg(GetSpaceText(value.availableBytes)), .action = Restart}; },
            [](const ResultNotSaved& value) { return NoticeContent{.text = u"결과를 저장하지 못했습니다. 디스크의 남은 공간과 %1에 쓸 수 있는지 확인해 주세요."_s.arg(GetPathText(value.folder)), .action = SaveAgain}; },
            [](const ImagesUnreadable& value) { return NoticeContent{.text = u"이미지 %1장을 읽지 못해 건너뛰었습니다. 나머지 %2장은 검사했습니다."_s.arg(value.unreadableCount).arg(value.inspectedCount), .action = ShowInList}; },
            [](const FolderHasNoImages&) { return NoticeContent{.text = u"고른 폴더에 이미지가 없습니다. png, jpg, bmp, tif 파일이 든 폴더를 골라 주세요."_s, .action = SelectFolder}; },
            [](const LastFolderMissing& value) { return NoticeContent{.text = u"마지막에 쓴 이미지 폴더를 찾지 못했습니다: %1"_s.arg(GetPathText(value.folder)), .action = SelectFolder}; },
            [](const ReferenceUnreadable& value) { return NoticeContent{.text = u"%1 모드의 검사 기준을 읽지 못했습니다. 다시 만들어 주세요."_s.arg(GetModeText(value.mode)), .action = CreateReference}; },
            [](const SettingsUnreadable&) { return NoticeContent{.text = u"저장된 설정을 읽지 못해 처음 상태로 시작했습니다."_s, .action = Close}; },
            [](const UnexpectedError& value) { return NoticeContent{.text = GetNoticeText(value), .action = Close}; },
        },
        notice);
}

/** @brief Name the button that asks for an action. */
static QString GetActionText(NoticeAction action)
{
    switch (action)
    {
    case NoticeAction::FindCameras:
        return FIND_AGAIN_BUTTON.toString();
    case NoticeAction::Restart:
        return u"다시 시작"_s;
    case NoticeAction::SaveAgain:
        return u"다시 저장"_s;
    case NoticeAction::ShowInList:
        return u"목록에서 보기"_s;
    case NoticeAction::SelectFolder:
        return u"폴더 선택"_s;
    case NoticeAction::CreateReference:
        return u"검사 기준 만들기"_s;
    case NoticeAction::Close:
        return CLOSE_BUTTON.toString();
    }

    return {};
}

void CNoticeViewModel::Show(const Notice& notice)
{
    m_notice = notice;
    emit Changed();
}

void CNoticeViewModel::Clear()
{
    if (!m_notice.has_value())
    {
        return;
    }

    m_notice.reset();
    emit Changed();
}

void CNoticeViewModel::ClearCameraNotFound()
{
    if (m_notice.has_value() && std::holds_alternative<CameraNotFound>(*m_notice))
    {
        Clear();
    }
}

void CNoticeViewModel::ClearResultNotSaved()
{
    if (m_notice.has_value() && std::holds_alternative<ResultNotSaved>(*m_notice))
    {
        Clear();
    }
}

void CNoticeViewModel::ClearReferenceUnreadable(Mode mode)
{
    const ReferenceUnreadable* const pUnreadable = m_notice.has_value() ? std::get_if<ReferenceUnreadable>(&*m_notice) : nullptr;
    if (pUnreadable != nullptr && pUnreadable->mode == mode)
    {
        Clear();
    }
}

void CNoticeViewModel::InvokeAction()
{
    if (!m_notice.has_value())
    {
        return;
    }

    const NoticeAction action = MakeContent(*m_notice).action;
    Clear();
    emit ActionRequested(action);
}

bool CNoticeViewModel::IsVisible() const noexcept
{
    return m_notice.has_value();
}

bool CNoticeViewModel::IsError() const noexcept
{
    return m_notice.has_value() && IsErrorNotice(*m_notice);
}

QString CNoticeViewModel::GetText() const
{
    return m_notice.has_value() ? MakeContent(*m_notice).text : QString{};
}

QString CNoticeViewModel::GetButtonText() const
{
    return m_notice.has_value() ? GetActionText(MakeContent(*m_notice).action) : QString{};
}
