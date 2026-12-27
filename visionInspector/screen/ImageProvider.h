#pragma once

#include <filesystem>

#include <QImage>
#include <QQuickImageProvider>
#include <QSize>
#include <QString>
#include <QUrl>

class IImageReader;
class ILogger;

/**
 * @brief Images for the QML address `image://inspection/…`, read from the file each time. An engine must have it under the name `inspection`.
 */
class CImageProvider final : public QQuickImageProvider
{
public:
    /**
     * @param reader Reads the files on the threads of Qt, and must outlive this object.
     * @param logger Logger for the exceptions that nobody expected, which must outlive this object.
     */
    CImageProvider(const IImageReader& reader, ILogger& logger);

    /** @brief Shrink the image to fit the sides above 0 of the requested size, and give an empty one when the file cannot be read. */
    QImage requestImage(const QString& id, QSize* pSize, const QSize& requestedSize) override;

private:
    const IImageReader& m_reader;
    ILogger& m_logger;
};

/**
 * @brief Make the address that shows an image file in QML.
 * @param file Full path of the file, with any characters.
 * @return Address that `CImageProvider` finds the file by.
 */
[[nodiscard]] QUrl MakeImageUrl(const std::filesystem::path& file);
