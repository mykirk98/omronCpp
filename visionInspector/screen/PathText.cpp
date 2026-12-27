#include "PathText.h"

#include <filesystem>

#include <QString>
#include <QUrl>

QString GetPathText(const std::filesystem::path& path)
{
    return QString::fromStdString(path.string());
}

std::filesystem::path GetPath(const QUrl& address)
{
    return address.toLocalFile().toStdString();
}
