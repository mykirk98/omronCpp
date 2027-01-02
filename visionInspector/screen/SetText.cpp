#include "SetText.h"

#include <cstddef>
#include <format>

#include <QString>

QString GetSetNumberText(size_t number)
{
    return QString::fromStdString(std::format("{:03}", number));
}
