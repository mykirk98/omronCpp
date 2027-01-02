#include "CameraNoticeViewModel.h"

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <QObject>
#include <QString>
#include <QStringList>
#include <QStringView>

#include "CameraDescriptor.h"
#include "CameraEvents.h"
#include "CameraNotice.h"
#include "CameraSettings.h"
#include "Notice.h"
#include "NoticeText.h"
#include "Overloaded.h"
#include "PathText.h"
#include "SetText.h"
#include "SettingText.h"

using namespace Qt::StringLiterals;

namespace
{
/**
 * @brief What a notice shows.
 */
struct NoticeContent
{
    QString text;           ///< What it tells a person
    QStringView buttonText; ///< Name of its button, which is a constant
};
} // namespace

/** @brief Name a camera the way the screen does. */
static QString GetNameText(const CameraDescriptor& camera)
{
    return QString::fromStdString(GetCameraName(camera));
}

/** @brief Write the names of several cameras with a comma between them. */
static QString GetNamesText(const std::vector<std::string>& cameraNames)
{
    QStringList names;
    for (const std::string& sName : cameraNames)
    {
        names.push_back(QString::fromStdString(sName));
    }

    return names.join(u", "_s);
}

/** @brief Name a setting together with the one of two particles that fits the end of its name. */
static QString GetNameWithParticle(CameraSetting setting, QStringView afterConsonant, QStringView afterVowel)
{
    // Unicode has the Hangul syllables in groups of 28, and only the first one of a group ends in a vowel.
    constexpr int FIRST_SYLLABLE = u'가';
    constexpr int SYLLABLES_PER_GROUP = 28;

    const QString name = GetSettingName(setting);
    const bool bEndsInVowel = (name.back().unicode() - FIRST_SYLLABLE) % SYLLABLES_PER_GROUP == 0;
    return name + (bEndsInVowel ? afterVowel : afterConsonant);
}

/** @brief Look up the text and the button of a notice. One line is one row of the table in the specification. */
static NoticeContent MakeContent(const CameraNotice& notice)
{
    // Every text gets all its values in one call. A second call would put its value into a %2 that a person typed in the name of a preset.
    return std::visit(
        Overloaded{
            [](const CameraNotFound& value) { return NoticeContent{.text = GetNoticeText(value), .buttonText = FIND_AGAIN_BUTTON}; },
            [](const CameraNotConnected& value) { return NoticeContent{.text = GetNoticeText(value), .buttonText = CLOSE_BUTTON}; },
            [](const PixelFormatNotSupported& value) { return NoticeContent{.text = u"카메라 %1의 픽셀 형식(%2)은 볼 수 없습니다. 8비트 흑백이나 8비트 베이어 형식으로 바꾼 뒤 다시 연결해 주세요."_s.arg(GetNameText(value.camera), QString::fromStdString(value.sPixelFormat)), .buttonText = CLOSE_BUTTON}; },
            [](const CameraLost& value) { return NoticeContent{.text = u"카메라 %1의 연결이 끊겼습니다. 케이블을 확인해 주세요. 다시 연결되면 영상이 이어집니다."_s.arg(GetNameText(value.camera)), .buttonText = CLOSE_BUTTON}; },
            [](const ImagesNotReceived& value) { return NoticeContent{.text = u"카메라 %1의 이미지 %2장을 받지 못했습니다. 초당 장수를 낮춰 주세요."_s.arg(GetNameText(value.camera), QString::number(value.lostCount)), .buttonText = u"초당 장수 반으로 낮추기"}; },
            [](const CameraValueNotChanged& value) { return NoticeContent{.text = u"카메라 %1의 %2 바꾸지 못했습니다. 카메라가 쓰는 값은 %3입니다."_s.arg(GetNameText(value.camera), GetNameWithParticle(value.setting, u"을", u"를"), GetSettingText(value.setting, value.usedValue)), .buttonText = CLOSE_BUTTON}; },
            [](const WhiteBalanceNotDone& value) { return NoticeContent{.text = u"카메라 %1의 화이트 밸런스를 2분 안에 맞추지 못했습니다. 초당 장수를 올린 뒤 다시 해 주세요."_s.arg(GetNameText(value.camera)), .buttonText = CLOSE_BUTTON}; },
            [](const PresetValueOutOfRange& value) { return NoticeContent{.text = u"설정 %1의 %2 카메라 %3의 범위를 벗어나 보내지 않았습니다."_s.arg(QString::fromStdString(value.sPresetName), GetNameWithParticle(value.setting, u"은", u"는"), GetNameText(value.camera)), .buttonText = CLOSE_BUTTON}; },
            [](const SetImageNotArrived& value) { return NoticeContent{.text = u"묶음 %1에서 카메라 %2의 이미지가 오지 않았습니다. 온 이미지 %3장은 저장했습니다."_s.arg(GetSetNumberText(value.setNumber), GetNamesText(value.cameraNames), QString::number(value.savedCount)), .buttonText = CLOSE_BUTTON}; },
            [](const SetNotSaved& value) { return NoticeContent{.text = u"묶음 %1의 이미지를 저장하지 못했습니다. 디스크의 남은 공간과 %2에 쓸 수 있는지 확인해 주세요."_s.arg(GetSetNumberText(value.setNumber), GetPathText(value.folder)), .buttonText = CLOSE_BUTTON}; },
            [](const SetNotCaptured&) { return NoticeContent{.text = u"카메라에서 이미지가 한 장도 오지 않아 묶음을 만들지 못했습니다."_s, .buttonText = CLOSE_BUTTON}; },
            [](const DiskSpaceLow& value) { return NoticeContent{.text = u"디스크의 남은 공간이 100GB보다 적어 촬영할 수 없습니다. 공간을 비운 뒤 다시 눌러 주세요. 지금 남은 공간은 %1GB입니다."_s.arg(GetSpaceText(value.availableBytes)), .buttonText = CLOSE_BUTTON}; },
            [](const PresetsUnreadable&) { return NoticeContent{.text = u"저장한 카메라 설정을 읽지 못했습니다. 설정을 다시 저장해 주세요."_s, .buttonText = CLOSE_BUTTON}; },
            [](const UnexpectedError& value) { return NoticeContent{.text = GetNoticeText(value), .buttonText = CLOSE_BUTTON}; },
        },
        notice);
}

CCameraNoticeViewModel::CCameraNoticeViewModel(const CCameraEvents& events)
{
    connect(&events, &CCameraEvents::NoticeChanged, this, [this](const std::optional<CameraNotice>& notice) {
        m_notice = notice;
        emit Changed();
    });
}

void CCameraNoticeViewModel::InvokeAction()
{
    if (!m_notice.has_value())
    {
        return;
    }

    const CameraNotice notice = *m_notice;
    m_notice.reset();
    emit Changed();
    emit ActionRequested(notice);
}

bool CCameraNoticeViewModel::IsVisible() const noexcept
{
    return m_notice.has_value();
}

bool CCameraNoticeViewModel::IsError() const noexcept
{
    return m_notice.has_value() && IsErrorCameraNotice(*m_notice);
}

QString CCameraNoticeViewModel::GetText() const
{
    return m_notice.has_value() ? MakeContent(*m_notice).text : QString{};
}

QString CCameraNoticeViewModel::GetButtonText() const
{
    return m_notice.has_value() ? MakeContent(*m_notice).buttonText.toString() : QString{};
}
