#include "ScreenTestSetup.h"

#include <chrono>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <format>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QList>
#include <QObject>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTextDocument>
#include <QTextDocumentFragment>
#include <QVariant>
#include <Qt>
#include <QtEnvironmentVariables>
#include <QtQuickTest>
#include <opencv2/core.hpp>
#include <opencv2/core/types.hpp>

#include "ImageProvider.h"
#include "InspectionItem.h"
#include "InspectionListModel.h"
#include "InspectionResult.h"
#include "NutImage.h"
#include "SelectionViewModel.h"
#include "Summary.h"

static const cv::Size NUT_IMAGE_SIZE = NutImage{}.size;
static const CInspectionResult OK = CInspectionResult::Ok(NUT_IMAGE_SIZE);

static InspectionItem MakeItem(const std::string& sName, std::optional<Truth> truth, std::optional<CInspectionResult> result)
{
    return InspectionItem{.file = "/images/" + sName, .sName = sName, .truth = truth, .capturedAt = std::nullopt, .result = std::move(result)};
}

/** @brief Make the defect region that an inspection finds around a spot on a nut. */
static DefectRegion MakeRegion(const NutImage& nut, const NutSpot& spot)
{
    constexpr int CORNERS = 36;

    DefectRegion region{.outline = {}, .iArea = static_cast<int>(std::numbers::pi * spot.radius * spot.radius)};
    for (int iCorner = 0; iCorner < CORNERS; ++iCorner)
    {
        const double angle = 2.0 * std::numbers::pi * iCorner / CORNERS;
        const cv::Point2d corner = FindInImage(nut, spot.center + spot.radius * cv::Point2d{std::cos(angle), std::sin(angle)});
        region.outline.emplace_back(static_cast<float>(corner.x), static_cast<float>(corner.y));
    }

    return region;
}

/** @brief Describe a turned nut that has spots. */
static NutImage MakeSpottedNut(double angle, std::vector<NutSpot> stains)
{
    NutImage nut;
    nut.angle = angle;
    nut.stains = std::move(stains);
    return nut;
}

/** @brief Make the result of a nut whose spots are its defects. */
static CInspectionResult MakeNg(const NutImage& nut)
{
    std::vector<DefectRegion> regions;
    for (const NutSpot& spot : nut.stains)
    {
        regions.push_back(MakeRegion(nut, spot));
    }

    return CInspectionResult::Ng(nut.size, std::move(regions));
}

/** @brief Collect the visible items with a name in an item, from the back to the front. */
static void CollectItems(const QQuickItem& item, const QString& name, QList<QObject*>& items)
{
    for (QQuickItem* const pChild : item.childItems())
    {
        if (!pChild->isVisible())
        {
            continue;
        }

        if (pChild->objectName() == name)
        {
            items.append(pChild);
        }

        CollectItems(*pChild, name, items);
    }
}

/** @brief Read the text of an item as it is drawn, which leaves out markup unless the item shows plain text. */
static QString ReadText(const QQuickItem& item)
{
    const QString text = item.property("text").toString();
    const bool bPlain = item.property("textFormat").toInt() == Qt::PlainText || !Qt::mightBeRichText(text);
    return bPlain ? text : QTextDocumentFragment::fromHtml(text).toPlainText();
}

/** @brief Collect the visible texts in an item, from the back to the front. */
static void CollectTexts(const QQuickItem& item, QStringList& texts)
{
    for (const QQuickItem* const pChild : item.childItems())
    {
        if (!pChild->isVisible())
        {
            continue;
        }

        const QString text = ReadText(*pChild);
        if (!text.isEmpty())
        {
            texts.append(text);
        }

        CollectTexts(*pChild, texts);
    }
}

CScreenTestSetup::CScreenTestSetup()
{
    // Qt reads this when it makes the application, right after this object. Set here and not in CMake, so that no window opens when this program is started by hand either.
    qputenv("QT_QPA_PLATFORM", "offscreen");

    m_reader.SetOnRead([this](const std::filesystem::path&) { std::this_thread::sleep_for(std::chrono::milliseconds{m_readDelay}); });
}

CInspectionListModel* CScreenTestSetup::GetList() noexcept
{
    return &m_list;
}

CSelectionViewModel* CScreenTestSetup::GetSelection() noexcept
{
    return &m_selection;
}

QString CScreenTestSetup::GetScreenshotFolder() const
{
    return SCREENSHOT_FOLDER;
}

void CScreenTestSetup::ShowExamples()
{
    const NutImage nut;
    const NutImage manySpots = MakeSpottedNut(12.0, {{{160.0, 0.0}, 42.0}, {{-100.0, 125.0}, 34.0}, {{0.0, -160.0}, 26.0}, {{-165.0, -20.0}, 20.0}, {{90.0, 135.0}, 15.0}, {{-110.0, -110.0}, 11.0}, {{120.0, -115.0}, 8.0}});
    const NutImage oneSpot = MakeSpottedNut(70.0, {{{0.0, 160.0}, 24.0}});

    const std::vector<InspectionItem> items{
        MakeItem("color/000.png", Truth::Defect, MakeNg(manySpots)),
        MakeItem("good/000.png", Truth::Good, OK),
        MakeItem("good/001.png", Truth::Good, CInspectionResult::NotJudged(NotJudgedReason::NoReference, nut.size)),
        MakeItem("scratch/000.png", Truth::Defect, CInspectionResult::Unreadable()),
        MakeItem("scratch/001.png", Truth::Defect, std::nullopt),
        MakeItem("scratch/002.png", Truth::Defect, OK),
        MakeItem("good/002.png", Truth::Good, MakeNg(oneSpot)),
        MakeItem("flip/000.png", Truth::Defect, CInspectionResult::NotJudged(NotJudgedReason::PartNotFound, nut.size)),
        MakeItem("scratch/003.png", Truth::Defect, std::nullopt),
    };
    const cv::Mat image = DrawNutImage(nut);
    for (const InspectionItem& item : items)
    {
        m_reader.SetImage(item.file, image);
    }
    m_reader.SetImage(items.at(0).file, DrawNutImage(manySpots));
    m_reader.SetImage(items.at(6).file, DrawNutImage(oneSpot));
    m_reader.RemoveImage(items.at(3).file);
    m_reader.RemoveImage(items.at(8).file);

    Show(items);
}

void CScreenTestSetup::ShowUninspected(int iCount)
{
    const cv::Mat image = DrawNutImage({});
    std::vector<InspectionItem> items;
    for (int iLine = 0; iLine < iCount; ++iLine)
    {
        items.push_back(MakeItem(std::format("good/{:06}.png", iLine), Truth::Good, std::nullopt));
        m_reader.SetImage(items.back().file, image);
    }

    Show(items);
}

void CScreenTestSetup::ShowSquare(const QSize& imageSize, const QRect& square)
{
    const cv::Rect white{square.x(), square.y(), square.width(), square.height()};
    cv::Mat image{imageSize.height(), imageSize.width(), CV_8UC3, cv::Scalar::all(0.0)};
    image(white).setTo(cv::Scalar::all(255.0));

    // The corners are the outermost pixels of the upper half.
    const float left = static_cast<float>(white.x);
    const float top = static_cast<float>(white.y);
    const float right = static_cast<float>(white.x + white.width - 1);
    const float bottom = static_cast<float>(white.y + white.height / 2 - 1);
    const DefectRegion region{.outline = {{left, top}, {right, top}, {right, bottom}, {left, bottom}}, .iArea = white.area() / 2};

    const InspectionItem item = MakeItem(std::format("square-{}-{}.png", imageSize.width(), white.x), std::nullopt, CInspectionResult::Ng(image.size(), {region}));
    m_reader.SetImage(item.file, image);
    Show({item});
}

void CScreenTestSetup::ShowNamed(const QString& name)
{
    const InspectionItem item = MakeItem(name.toStdString(), Truth::Defect, OK);
    m_reader.SetImage(item.file, DrawNutImage({}));
    Show({item});
}

void CScreenTestSetup::RemoveImage(int iIndex)
{
    m_reader.RemoveImage(m_list.GetItems().at(static_cast<size_t>(iIndex)).file);
}

void CScreenTestSetup::Judge(int iIndex)
{
    std::vector<InspectionItem> items = m_list.GetItems();
    const size_t index = static_cast<size_t>(iIndex);
    items.at(index).result = OK;
    m_list.OnItemJudged(index, OK, Summarize(items));
    QCoreApplication::sendPostedEvents(&m_list, QEvent::MetaCall);
}

void CScreenTestSetup::Reinspect()
{
    std::vector<InspectionItem> items = m_list.GetItems();
    for (InspectionItem& item : items)
    {
        if (item.result)
        {
            item.result = OK;
        }
    }

    m_list.OnListReplaced(items, Summarize(items));
    QCoreApplication::sendPostedEvents(&m_list, QEvent::MetaCall);
}

void CScreenTestSetup::SetReadDelay(int iMilliseconds) noexcept
{
    m_readDelay = iMilliseconds;
}

int CScreenTestSetup::CountReads() const
{
    return static_cast<int>(m_reader.GetReadFiles().size());
}

QStringList CScreenTestSetup::GetTexts(QQuickItem* pItem) const
{
    QStringList texts;
    CollectTexts(*pItem, texts);
    return texts;
}

QList<QObject*> CScreenTestSetup::FindItems(QQuickItem* pItem, const QString& name) const
{
    QList<QObject*> items;
    CollectItems(*pItem, name, items);
    return items;
}

void CScreenTestSetup::qmlEngineAvailable(QQmlEngine* pEngine)
{
    QDir{}.mkpath(GetScreenshotFolder());
    pEngine->addImageProvider("inspection", std::make_unique<CImageProvider>(m_reader, m_logger).release()); // The engine deletes it.
    pEngine->rootContext()->setContextProperty("setup", this);
}

void CScreenTestSetup::Show(const std::vector<InspectionItem>& items)
{
    // The empty list in between takes away what the last test selected.
    m_list.OnListReplaced({}, {});
    m_list.OnListReplaced(items, Summarize(items));
    QCoreApplication::sendPostedEvents(&m_list, QEvent::MetaCall);
}

QUICK_TEST_MAIN_WITH_SETUP(vision_qml_tests, CScreenTestSetup)
