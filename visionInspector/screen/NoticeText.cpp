#include "NoticeText.h"

#include <cstdint>

#include <QString>

#include "Notice.h"
#include "PathText.h"

using namespace Qt::StringLiterals;

QString GetNoticeText(const CameraNotFound& /*notice*/)
{
    return u"카메라를 찾지 못했습니다. 카메라의 전원과 케이블을 확인해 주세요. macOS의 시스템 설정 > 개인정보 보호 및 보안 > 로컬 네트워크에서 이 프로그램이 허용되어 있는지도 확인해 주세요."_s;
}

QString GetNoticeText(const CameraNotConnected& notice)
{
    return u"카메라 %1에 연결하지 못했습니다. 다른 프로그램이 쓰고 있지 않은지 확인해 주세요."_s.arg(QString::fromStdString(notice.sCameraName));
}

QString GetNoticeText(const UnexpectedError& notice)
{
    return u"예상하지 못한 오류로 하던 일을 멈췄습니다. 자세한 내용은 로그 파일에 있습니다: %1"_s.arg(GetPathText(notice.logFile));
}

QString GetSpaceText(uint64_t bytes)
{
    constexpr uint64_t BYTES_PER_GB = 1'000'000'000;
    return QString::number(bytes / BYTES_PER_GB);
}
