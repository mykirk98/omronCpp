#include "PathText.h"

#include <filesystem>

#include <QString>

QString GetPathText(const std::filesystem::path& path)
{
    return QString::fromStdString(path.string());
}
