#include "SettingText.h"

#include <QLocale>
#include <QString>

#include "CameraSettings.h"
#include "SettingRules.h"

using namespace Qt::StringLiterals;

/** @brief Write a number with only the digits it needs, and never with an exponent. */
static QString GetNumberText(double number)
{
    return QString::number(number, 'f', QLocale::FloatingPointShortest);
}

/** @brief Round a number to three significant digits. */
static double RoundToThreeDigits(double number)
{
    // The exponent form has one digit before the point, so two after it make three for a number of any size.
    return QString::number(number, 'e', 2).toDouble();
}

QString GetSettingName(CameraSetting setting)
{
    switch (setting)
    {
    case CameraSetting::Exposure:
        return u"노출 시간"_s;
    case CameraSetting::Gain:
        return u"게인"_s;
    case CameraSetting::FrameRate:
        return u"초당 장수"_s;
    case CameraSetting::BalanceRed:
        return u"화이트 밸런스의 빨강"_s;
    case CameraSetting::BalanceBlue:
        return u"화이트 밸런스의 파랑"_s;
    }

    return {};
}

QString GetSettingText(CameraSetting setting, double value)
{
    switch (setting)
    {
    case CameraSetting::Exposure:
        return u"%1 ms"_s.arg(GetNumberText(RoundToThreeDigits(value)));
    case CameraSetting::Gain:
        return u"%1 dB"_s.arg(QString::number(value, 'f', 1));
    case CameraSetting::FrameRate:
        return u"%1장"_s.arg(tuning::GetWholeFrameRate(value));
    case CameraSetting::BalanceRed:
    case CameraSetting::BalanceBlue:
        return GetNumberText(value);
    }

    return {};
}
