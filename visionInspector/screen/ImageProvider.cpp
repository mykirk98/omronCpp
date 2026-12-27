#include "ImageProvider.h"

#include <cstddef>
#include <exception>
#include <filesystem>
#include <optional>
#include <string>

#include <QByteArray>
#include <QImage>
#include <QQuickImageProvider>
#include <QSize>
#include <QString>
#include <QUrl>
#include <Qt>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include "IImageReader.h"
#include "ILogger.h"
#include "LogEvent.h"

/** @brief Find the file that `MakeImageUrl` put into an address. */
static std::filesystem::path FindFile(const QString& id)
{
    return QByteArray::fromBase64(id.toLatin1(), QByteArray::Base64UrlEncoding).toStdString();
}

/** @brief Log an exception that nobody expected. */
static void LogUnexpectedError(ILogger& logger, const std::filesystem::path& file, const std::string& sCause)
{
    LogEvent(logger, LogLevel::Error, "unexpected_error", {{.key = "file", .sValue = file.string()}, {.key = "cause", .sValue = sCause}});
}

/** @brief Find the largest size that fits the sides above 0 of the requested size, keeps the ratio and does not enlarge. */
static QSize FitSize(const QSize& originalSize, const QSize& requestedSize) noexcept
{
    const QSize limit{requestedSize.width() > 0 ? requestedSize.width() : originalSize.width(),
                      requestedSize.height() > 0 ? requestedSize.height() : originalSize.height()};

    // The short side of a thin image could shrink to nothing.
    return originalSize.scaled(limit.boundedTo(originalSize), Qt::KeepAspectRatio).expandedTo(QSize{1, 1});
}

/** @brief Copy an image into one of Qt, shrunk to a size. */
static QImage ShrinkTo(const cv::Mat& image, const QSize& size)
{
    QImage shrunk{size, image.channels() == 1 ? QImage::Format_Grayscale8 : QImage::Format_BGR888};

    // OpenCV writes right into the memory of `shrunk`, because this has the size and the type of the result.
    cv::Mat pixels{shrunk.height(), shrunk.width(), image.type(), shrunk.bits(), static_cast<std::size_t>(shrunk.bytesPerLine())};
    cv::resize(image, pixels, pixels.size(), 0.0, 0.0, cv::INTER_AREA);

    return shrunk;
}

CImageProvider::CImageProvider(const IImageReader& reader, ILogger& logger)
    : QQuickImageProvider(QQuickImageProvider::Image),
      m_reader(reader),
      m_logger(logger)
{
}

QImage CImageProvider::requestImage(const QString& id, QSize* pSize, const QSize& requestedSize)
{
    std::filesystem::path file;

    // Nobody catches an exception on the threads of Qt, so it would end the program.
    try
    {
        file = FindFile(id);
        const std::optional<cv::Mat> image = m_reader.Read(file);
        if (!image)
        {
            return {};
        }

        const QSize originalSize{image->cols, image->rows};
        if (pSize != nullptr)
        {
            *pSize = originalSize;
        }

        return ShrinkTo(*image, FitSize(originalSize, requestedSize));
    }
    catch (const std::exception& e)
    {
        LogUnexpectedError(m_logger, file, e.what());
    }
    catch (...)
    {
        LogUnexpectedError(m_logger, file, "not a std::exception");
    }

    return {};
}

QUrl MakeImageUrl(const std::filesystem::path& file)
{
    // QML decodes or cuts off `%`, `#` and `?` in an address, but keeps the characters of this encoding.
    const QByteArray id = QByteArray::fromStdString(file.string()).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    return QUrl{"image://inspection/" + QString::fromLatin1(id)};
}
