#include "ImageProvider.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <QColor>
#include <QCoreApplication>
#include <QEventLoop>
#include <QImage>
#include <QObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QSize>
#include <QString>
#include <QUrl>
#include <QVariant>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "FakeImageReader.h"
#include "FakeLogger.h"
#include "IImageReader.h"
#include "ILogger.h"

using testing::Each;
using testing::ElementsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::StartsWith;

static const std::filesystem::path FILE_PATH = "/datasets/metal_nut/000.png";
constexpr QSize AS_IT_IS{0, 0};

/**
 * @brief Ask for the image of a file like QML does, which passes on only what follows the name of the provider.
 * @param reader Reads the file.
 * @param logger Logger of the provider.
 * @param file Full path of the file.
 * @param requestedSize Size to fit the image into.
 * @param pOriginalSize Gets the size of the image in the file.
 * @return Image to show.
 */
static QImage RequestImage(const IImageReader& reader, ILogger& logger, const std::filesystem::path& file, const QSize& requestedSize, QSize* pOriginalSize = nullptr)
{
    const QString id = MakeImageUrl(file).toString(QUrl::RemoveScheme | QUrl::RemoveAuthority).mid(1);
    CImageProvider provider{reader, logger};
    return provider.requestImage(id, pOriginalSize, requestedSize);
}

/** @brief Ask for an image that a file has. */
static QImage RequestImage(const cv::Mat& image, const QSize& requestedSize, QSize* pOriginalSize = nullptr)
{
    CFakeImageReader reader;
    reader.SetImage(FILE_PATH, image);
    CFakeLogger logger;
    const QImage shown = RequestImage(reader, logger, FILE_PATH, requestedSize, pOriginalSize);
    EXPECT_THAT(logger.GetLines(), IsEmpty());

    return shown;
}

/** @brief Write a size as `<width>x<height>`. */
static std::string FormatSize(const QSize& size)
{
    return std::to_string(size.width()) + "x" + std::to_string(size.height());
}

/** @brief Ask for an image of 400x200 pixels and tell the size of what comes. */
static std::string RequestSize(int iWidth, int iHeight)
{
    const cv::Mat image(200, 400, CV_8UC3, cv::Scalar::all(90));
    return FormatSize(RequestImage(image, QSize{iWidth, iHeight}).size());
}

/** @brief Read the colors of all pixels as `#<red><green><blue>`, row by row from the top. */
static std::vector<std::string> ReadPixels(const QImage& image)
{
    std::vector<std::string> colors;
    for (int y = 0; y < image.height(); ++y)
    {
        for (int x = 0; x < image.width(); ++x)
        {
            colors.push_back(image.pixelColor(x, y).name().toStdString());
        }
    }

    return colors;
}

/** @brief Load a file with the QML type `Image`, and tell whether it has an image to show. */
static bool IsShownInQml(const IImageReader& reader, const std::filesystem::path& file)
{
    CFakeLogger logger;
    QQmlEngine engine;
    engine.addImageProvider("inspection", std::make_unique<CImageProvider>(reader, logger).release()); // The engine deletes it.
    QQmlComponent component{&engine};
    component.setData(R"(
        import QtQuick
        Image {
            readonly property bool loading: status === Image.Loading
            readonly property bool ready: status === Image.Ready
            asynchronous: true
            cache: false
            sourceSize.width: 10
        })",
                      QUrl{});
    const std::unique_ptr<QObject> pImage{component.createWithInitialProperties({{"source", MakeImageUrl(file)}})};
    if (!pImage)
    {
        ADD_FAILURE() << component.errorString().toStdString();
        return false;
    }

    while (pImage->property("loading").toBool())
    {
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
    }

    return pImage->property("ready").toBool();
}

TEST(ImageProviderTest, shouldFitTheImageIntoTheRequestedSize)
{
    EXPECT_EQ(RequestSize(100, 100), "100x50");
    EXPECT_EQ(RequestSize(300, 50), "100x50");
    EXPECT_EQ(RequestSize(100, 50), "100x50");
}

TEST(ImageProviderTest, shouldFitTheOtherSideWhenOneIsNotGiven)
{
    EXPECT_EQ(RequestSize(100, 0), "100x50");
    EXPECT_EQ(RequestSize(0, 50), "100x50");
    EXPECT_EQ(RequestSize(100, -1), "100x50");
    EXPECT_EQ(RequestSize(-1, 50), "100x50");
    EXPECT_EQ(RequestSize(1, 0), "1x1");
}

TEST(ImageProviderTest, shouldNotShrinkWhenNoSideIsGiven)
{
    EXPECT_EQ(RequestSize(0, 0), "400x200");
    EXPECT_EQ(RequestSize(-1, -1), "400x200");
}

TEST(ImageProviderTest, shouldNotEnlarge)
{
    EXPECT_EQ(RequestSize(398, 0), "398x199");
    EXPECT_EQ(RequestSize(400, 0), "400x200");
    EXPECT_EQ(RequestSize(402, 0), "400x200");
    EXPECT_EQ(RequestSize(0, 201), "400x200");
    EXPECT_EQ(RequestSize(800, 800), "400x200");
    EXPECT_EQ(RequestSize(800, 50), "100x50");
    EXPECT_EQ(RequestSize(100, 800), "100x50");
}

TEST(ImageProviderTest, shouldKeepOnePixelOfAThinImage)
{
    EXPECT_EQ(FormatSize(RequestImage(cv::Mat(1, 1000, CV_8UC1, cv::Scalar{90}), QSize{100, 0}).size()), "100x1");
    EXPECT_EQ(FormatSize(RequestImage(cv::Mat(1000, 1, CV_8UC1, cv::Scalar{90}), QSize{0, 100}).size()), "1x100");
}

TEST(ImageProviderTest, shouldTellTheSizeOfTheImageInTheFile)
{
    QSize originalSize;
    static_cast<void>(RequestImage(cv::Mat(200, 400, CV_8UC3, cv::Scalar::all(90)), QSize{100, 0}, &originalSize));

    EXPECT_EQ(FormatSize(originalSize), "400x200");
}

// The images below are 3 pixels wide, so their rows have no whole number of 4 bytes, which is how Qt lays out rows.

TEST(ImageProviderTest, shouldKeepTheGrayLevelOfEveryPixel)
{
    const cv::Mat_<uchar> image({2, 3}, {0, 1, 127, 200, 254, 255});

    EXPECT_THAT(ReadPixels(RequestImage(image, AS_IT_IS)), ElementsAre("#000000", "#010101", "#7f7f7f", "#c8c8c8", "#fefefe", "#ffffff"));
}

TEST(ImageProviderTest, shouldKeepTheColorOfEveryPixel)
{
    const cv::Mat_<cv::Vec3b> image({2, 3}, {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {0x30, 0x20, 0x10}, {0, 0, 0}, {255, 255, 255}});

    EXPECT_THAT(ReadPixels(RequestImage(image, AS_IT_IS)), ElementsAre("#0000ff", "#00ff00", "#ff0000", "#102030", "#000000", "#ffffff"));
}

TEST(ImageProviderTest, shouldKeepTheColorsWhenShrinking)
{
    cv::Mat grayImage(200, 300, CV_8UC1, cv::Scalar{200});
    grayImage.rowRange(100, 200).setTo(50);
    cv::Mat colorImage(200, 300, CV_8UC3, cv::Scalar{0x30, 0x20, 0x10});
    colorImage.rowRange(100, 200).setTo(cv::Scalar{0, 0, 255});

    EXPECT_THAT(ReadPixels(RequestImage(grayImage, QSize{3, 0})), ElementsAre("#c8c8c8", "#c8c8c8", "#c8c8c8", "#323232", "#323232", "#323232"));
    EXPECT_THAT(ReadPixels(RequestImage(colorImage, QSize{3, 0})), ElementsAre("#102030", "#102030", "#102030", "#ff0000", "#ff0000", "#ff0000"));
}

TEST(ImageProviderTest, shouldKeepAThinScratchVisibleWhenShrinking)
{
    cv::Mat image(200, 400, CV_8UC1, cv::Scalar{0});
    image.col(101).setTo(200);

    // One pixel of the small image stands for 10 columns, one of which is the scratch.
    const QImage shrunk = RequestImage(image, QSize{40, 0});
    EXPECT_EQ(shrunk.pixelColor(9, 0).red(), 0);
    EXPECT_EQ(shrunk.pixelColor(10, 0).red(), 20);
    EXPECT_EQ(shrunk.pixelColor(11, 0).red(), 0);
}

TEST(ImageProviderTest, shouldGiveAnEmptyImageWhenTheFileCannotBeRead)
{
    const CFakeImageReader reader;
    CFakeLogger logger;

    EXPECT_TRUE(RequestImage(reader, logger, FILE_PATH, AS_IT_IS).isNull());
    EXPECT_THAT(logger.GetLines(), IsEmpty());
    EXPECT_FALSE(IsShownInQml(reader, FILE_PATH));
}

TEST(ImageProviderTest, shouldGiveAnEmptyImageAndLogTheCauseWhenReadingThrows)
{
    const std::vector<std::function<void()>> throwers{
        [] { throw std::runtime_error{"out of memory"}; },
        [] { CV_Error(cv::Error::StsNoMem, "out of memory"); },
        [] { throw 7; },
    };
    CFakeImageReader reader;
    reader.SetImage(FILE_PATH, cv::Mat(200, 400, CV_8UC1, cv::Scalar{90}));
    CFakeLogger logger;

    for (const std::function<void()>& throwIt : throwers)
    {
        reader.SetOnRead([&throwIt](const std::filesystem::path&) { throwIt(); });
        EXPECT_TRUE(RequestImage(reader, logger, FILE_PATH, AS_IT_IS).isNull());
    }

    const std::vector<std::string> lines = logger.GetLines();
    EXPECT_THAT(lines, ElementsAre(HasSubstr("out of memory"), HasSubstr("out of memory"), HasSubstr("not a std::exception")));
    EXPECT_THAT(lines, Each(StartsWith("[error] unexpected_error file=/datasets/metal_nut/000.png cause=")));
}

TEST(ImageProviderTest, shouldShowFilesWithAnyCharactersInThePath)
{
    const std::vector<std::filesystem::path> files{
        "/부품 사진/너트 1.png",
        "/lot#3/#1.png",
        "/100%/50%25.png",
        "/really?/a?b=c&d=e.png",
        "/a+b&c/d\\e=\"f\".png",
    };
    CFakeImageReader reader;
    for (const std::filesystem::path& file : files)
    {
        reader.SetImage(file, cv::Mat(20, 40, CV_8UC3, cv::Scalar::all(90)));
    }

    for (const std::filesystem::path& file : files)
    {
        EXPECT_TRUE(IsShownInQml(reader, file)) << file;
    }
    EXPECT_EQ(reader.GetReadFiles(), files);
}
