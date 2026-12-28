#include "SelectionViewModel.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <QList>
#include <QLocale>
#include <QObject>
#include <QPointF>
#include <QString>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <opencv2/core/types.hpp>

#include "ImageProvider.h"
#include "InspectionItem.h"
#include "InspectionListModel.h"
#include "InspectionResult.h"
#include "LocalTime.h"

using namespace Qt::StringLiterals;

static constexpr size_t LISTED_REGIONS = 5;

namespace
{
/**
 * @brief The verdict of an image in the words of the screen.
 */
struct VerdictContent
{
    QString kind;   ///< What QML chooses the look by
    QString text;   ///< The large letters
    QString detail; ///< The line below them
};

/**
 * @brief The verdict of an image compared with what the part really is, in the words of the screen.
 */
struct TruthContent
{
    QString truth;     ///< What the part really is
    QString match;     ///< Whether the verdict fits
    QString matchKind; ///< What QML chooses the look by
};
} // namespace

/** @brief Write what tells an image from the others: its name, and for a captured one also its camera and its time. */
static QString MakeCaption(const InspectionItem& item)
{
    if (!item.capturedAt)
    {
        return QString::fromStdString(item.sName);
    }

    // The folder of a captured image has the name of the camera.
    const LocalTime& time = *item.capturedAt;
    return QString::fromStdString(std::format("{} · {} · {:02}:{:02}:{:02}", item.file.parent_path().filename().string(), item.sName, time.iHour, time.iMinute, time.iSecond));
}

/** @brief Name why an image was not judged. */
static QString GetReasonText(NotJudgedReason reason)
{
    switch (reason)
    {
    case NotJudgedReason::NoReference:
        return u"검사 기준 없음"_s;
    case NotJudgedReason::SizeDiffers:
        return u"크기가 다름"_s;
    case NotJudgedReason::PartNotFound:
        return u"부품을 찾지 못함"_s;
    }

    return {};
}

/** @brief Put a result, or that there is none yet, into the words of the screen. */
static VerdictContent MakeVerdict(const CInspectionResult* pResult)
{
    if (pResult == nullptr)
    {
        return {.kind = {}, .text = u"—"_s, .detail = u"아직 검사하지 않았습니다"_s};
    }

    switch (pResult->GetVerdict())
    {
    case Verdict::Ok:
        return {.kind = u"ok"_s, .text = u"OK"_s, .detail = u"불량 없음"_s};
    case Verdict::Ng:
        return {.kind = u"ng"_s, .text = u"NG"_s, .detail = u"불량 %1곳"_s.arg(pResult->GetRegions().size())};
    case Verdict::NotJudged:
        return {.kind = u"none"_s, .text = u"판정 안 함"_s, .detail = GetReasonText(pResult->GetReason().value())};
    case Verdict::Unreadable:
        return {.kind = u"unreadable"_s, .text = u"읽지 못함"_s, .detail = u"파일을 읽지 못해 검사하지 않았습니다"_s};
    }

    return {};
}

/** @brief Name what the part of an image really is, with the folder that tells it. */
static QString GetTruthName(const InspectionItem& item)
{
    const QString folder = QString::fromStdString(item.sName.substr(0, item.sName.find('/')));
    return u"정답: %1 (%2 폴더)"_s.arg(item.truth == Truth::Defect ? u"불량"_s : u"정상"_s, folder);
}

/** @brief Compare the verdict of an image with what the part really is, or give empty texts when they cannot be compared. */
static TruthContent MakeTruth(const InspectionItem& item)
{
    if (const std::optional<Mismatch> mismatch = GetMismatch(item))
    {
        return {.truth = GetTruthName(item),
                .match = mismatch == Mismatch::Missed ? u"불량을 놓쳤습니다"_s : u"정상을 불량으로 잘못 봤습니다"_s,
                .matchKind = u"miss"_s};
    }

    // An image that was not judged can miss a defect, but cannot be right about a good part.
    const bool bJudged = item.result && (item.result->GetVerdict() == Verdict::Ok || item.result->GetVerdict() == Verdict::Ng);
    if (!item.truth || !bJudged)
    {
        return {};
    }

    return {.truth = GetTruthName(item), .match = u"판정이 정답과 같습니다"_s, .matchKind = u"match"_s};
}

/** @brief Tell whether two lines show the same image with the same result. */
static bool IsSameLine(const InspectionItem& left, const InspectionItem& right)
{
    return left.file == right.file && left.sName == right.sName && left.truth == right.truth &&
           left.capturedAt == right.capturedAt && left.result == right.result;
}

CSelectionViewModel::CSelectionViewModel(const CInspectionListModel& list)
{
    Watch(list);
}

void CSelectionViewModel::SetList(CInspectionListModel* pList)
{
    if (pList == nullptr)
    {
        throw std::invalid_argument{"The selection needs a list to select from"};
    }

    if (pList == m_pList)
    {
        return;
    }

    disconnect(m_pList, nullptr, this, nullptr);
    Watch(*pList);
}

void CSelectionViewModel::FollowLatest()
{
    m_bFollowing = true;
}

void CSelectionViewModel::SelectFirstUnreadable()
{
    const std::vector<InspectionItem>& items = m_pList->GetItems();
    const auto unreadable = std::ranges::find_if(items, IsUnreadable);
    if (unreadable != items.end())
    {
        Select(static_cast<int>(std::ranges::distance(items.begin(), unreadable)));
    }
}

void CSelectionViewModel::Select(int iIndex)
{
    if (iIndex < 0 || iIndex >= m_pList->rowCount())
    {
        return;
    }

    m_bFollowing = false;
    ShowImage(iIndex);
}

int CSelectionViewModel::GetIndex() const noexcept
{
    return m_shown ? m_shown->iIndex : -1;
}

QUrl CSelectionViewModel::GetSource() const
{
    return m_shown ? MakeImageUrl(m_shown->item.file) : QUrl{};
}

QString CSelectionViewModel::GetCaption() const
{
    return m_shown ? MakeCaption(m_shown->item) : QString{};
}

int CSelectionViewModel::GetImageWidth() const noexcept
{
    const CInspectionResult* const pResult = FindResult();
    return pResult != nullptr ? pResult->GetImageSize().width : 0;
}

int CSelectionViewModel::GetImageHeight() const noexcept
{
    const CInspectionResult* const pResult = FindResult();
    return pResult != nullptr ? pResult->GetImageSize().height : 0;
}

QString CSelectionViewModel::GetVerdictKind() const
{
    return MakeVerdict(FindResult()).kind;
}

QString CSelectionViewModel::GetVerdictText() const
{
    return MakeVerdict(FindResult()).text;
}

QString CSelectionViewModel::GetDetailText() const
{
    return MakeVerdict(FindResult()).detail;
}

bool CSelectionViewModel::HasNoReference() const noexcept
{
    const CInspectionResult* const pResult = FindResult();
    return pResult != nullptr && pResult->GetReason() == NotJudgedReason::NoReference;
}

QVariantList CSelectionViewModel::GetRegions() const
{
    const CInspectionResult* const pResult = FindResult();
    if (pResult == nullptr)
    {
        return {};
    }

    QVariantList regions;
    for (const DefectRegion& region : pResult->GetRegions())
    {
        QList<QPointF> points;
        for (const cv::Point2f& corner : region.outline)
        {
            points.append(QPointF{corner.x, corner.y});
        }

        regions.append(QVariantMap{{u"number"_s, static_cast<int>(regions.size()) + 1}, {u"points"_s, QVariant::fromValue(points)}});
    }

    return regions;
}

QVariantList CSelectionViewModel::GetListedRegions() const
{
    const CInspectionResult* const pResult = FindResult();
    if (pResult == nullptr)
    {
        return {};
    }

    const QLocale korean{QLocale::Korean, QLocale::SouthKorea};
    const std::vector<DefectRegion>& regions = pResult->GetRegions();
    QVariantList listed;
    for (size_t index = 0; index < std::min(regions.size(), LISTED_REGIONS); ++index)
    {
        listed.append(QVariantMap{{u"number"_s, static_cast<int>(index) + 1}, {u"areaText"_s, u"%1픽셀"_s.arg(korean.toString(regions[index].iArea))}});
    }

    return listed;
}

QString CSelectionViewModel::GetMoreRegionsText() const
{
    const CInspectionResult* const pResult = FindResult();
    const size_t regionCount = pResult != nullptr ? pResult->GetRegions().size() : 0;
    return regionCount > LISTED_REGIONS ? u"외 %1곳"_s.arg(regionCount - LISTED_REGIONS) : QString{};
}

QString CSelectionViewModel::GetTruthText() const
{
    return m_shown ? MakeTruth(m_shown->item).truth : QString{};
}

QString CSelectionViewModel::GetMatchText() const
{
    return m_shown ? MakeTruth(m_shown->item).match : QString{};
}

QString CSelectionViewModel::GetMatchKind() const
{
    return m_shown ? MakeTruth(m_shown->item).matchKind : QString{};
}

void CSelectionViewModel::Watch(const CInspectionListModel& list)
{
    m_pList = &list;
    connect(m_pList, &CInspectionListModel::ListReplaced, this, &CSelectionViewModel::OnListReplaced);
    connect(m_pList, &CInspectionListModel::ItemsAppended, this, &CSelectionViewModel::OnLinesChanged);
    connect(m_pList, &CInspectionListModel::ItemsJudged, this, &CSelectionViewModel::OnLinesChanged);

    ShowLatest();
}

void CSelectionViewModel::ShowLatest()
{
    m_bFollowing = true;

    const std::vector<InspectionItem>& items = m_pList->GetItems();
    const auto latest = std::find_if(items.rbegin(), items.rend(), [](const InspectionItem& item) { return item.result.has_value(); });
    if (latest != items.rend())
    {
        ShowImage(static_cast<int>(std::distance(latest, items.rend())) - 1);
    }
    else if (m_shown)
    {
        m_shown.reset();
        emit Changed();
    }
}

void CSelectionViewModel::ShowImage(int iIndex)
{
    const InspectionItem& item = m_pList->GetItems().at(static_cast<size_t>(iIndex));
    if (m_shown && m_shown->iIndex == iIndex && IsSameLine(m_shown->item, item))
    {
        return;
    }

    m_shown = ShownImage{.iIndex = iIndex, .item = item};
    emit Changed();
}

void CSelectionViewModel::OnListReplaced()
{
    const std::vector<InspectionItem>& items = m_pList->GetItems();
    const size_t index = m_shown ? static_cast<size_t>(m_shown->iIndex) : items.size();
    // Another folder and a new capture take the image away. A new inspection only takes away its result, and leaves nothing that was inspected last.
    const bool bGone = index >= items.size() || items[index].file != m_shown->item.file;
    if (bGone || (m_bFollowing && m_shown->item.result && !items[index].result))
    {
        ShowLatest();
        return;
    }

    ShowImage(m_shown->iIndex);
}

void CSelectionViewModel::OnLinesChanged(int iFirst, int iLast)
{
    if (!m_bFollowing)
    {
        if (iFirst <= GetIndex() && GetIndex() <= iLast)
        {
            ShowImage(GetIndex());
        }

        return;
    }

    // A captured image can come into the list before its result.
    const std::vector<InspectionItem>& items = m_pList->GetItems();
    int iIndex = iLast;
    while (iIndex >= iFirst && !items.at(static_cast<size_t>(iIndex)).result)
    {
        --iIndex;
    }

    if (iIndex >= iFirst)
    {
        ShowImage(iIndex);
    }
}

const CInspectionResult* CSelectionViewModel::FindResult() const noexcept
{
    return m_shown && m_shown->item.result ? &*m_shown->item.result : nullptr;
}
