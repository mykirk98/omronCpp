#include "CameraRoster.h"

#include <algorithm>
#include <chrono>
#include <deque>
#include <expected>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

#include "CameraDescriptor.h"
#include "CameraRow.h"
#include "CameraStatus.h"
#include "CheckedCamera.h"
#include "ILiveCamera.h"
#include "IRosterObserver.h"
#include "NameOrder.h"
#include "NetworkSurvey.h"
#include "SyncSet.h"

/** @brief Tell whether a camera is only known from searches, which then decide whether it stays in the list. */
static bool IsOnlyFound(CameraStatus status) noexcept
{
    return status == CameraStatus::Found || status == CameraStatus::InUse;
}

/** @brief Tell why a checked camera cannot capture a set, or nothing when it can. */
static std::optional<MissingReason> GetMissingReason(CameraStatus status) noexcept
{
    if (status == CameraStatus::Connected)
    {
        return std::nullopt;
    }

    return status == CameraStatus::Inspecting ? MissingReason::Inspecting : MissingReason::NotConnected;
}

/** @brief Tell whether a name comes before another one, or a key when the names are equal. */
static bool IsBefore(const std::string& sName, const std::string& sKey, const std::string& sOtherName, const std::string& sOtherKey) noexcept
{
    return sName == sOtherName ? sKey < sOtherKey : names::Less(sName, sOtherName);
}

/** @brief Put the ports of a search and those that were known before into the order of their names. */
static std::vector<PortInfo> SortPorts(const std::vector<PortInfo>& found, const std::vector<NumberedPort>& known)
{
    std::vector<PortInfo> ports = found;
    for (const NumberedPort& before : known)
    {
        if (!std::ranges::contains(found, before.port.sId, &PortInfo::sId))
        {
            ports.push_back(before.port);
        }
    }

    std::ranges::sort(ports, [](const PortInfo& left, const PortInfo& right) { return IsBefore(left.sName, left.sId, right.sName, right.sId); });
    return ports;
}

/** @brief Keep each camera of a search once, on the first of the ports that found it. */
static std::map<std::string, FoundCamera> KeepOnce(std::vector<FoundCamera> cameras, const std::vector<PortInfo>& portsInOrder)
{
    std::ranges::stable_sort(cameras, {}, [&portsInOrder](const FoundCamera& found) { return std::ranges::find(portsInOrder, found.sPortId, &PortInfo::sId) - portsInOrder.begin(); });

    std::map<std::string, FoundCamera> once;
    for (const FoundCamera& found : cameras)
    {
        once.try_emplace(found.camera.sSerialNumber, found);
    }

    return once;
}

/** @brief Get the serial number of a camera. */
static const std::string& GetSerialNumber(const CCheckedCamera* pCamera) noexcept
{
    return pCamera->GetCamera().sSerialNumber;
}

/**
 * @brief Lets other threads use cameras again when it goes away, which is also when the use failed.
 */
class CCameraRoster::CUseEnd final
{
public:
    /**
     * @param roster Roster of the cameras; must outlive this object.
     * @param serialNumbers Serial numbers of the cameras that this thread uses alone.
     */
    CUseEnd(CCameraRoster& roster, std::vector<std::string> serialNumbers)
        : m_roster{roster},
          m_serialNumbers{std::move(serialNumbers)}
    {
    }

    ~CUseEnd()
    {
        {
            const std::scoped_lock lock{m_roster.m_mutex};
            for (const std::string& sSerialNumber : m_serialNumbers)
            {
                m_roster.m_used.erase(sSerialNumber);
            }
        }
        m_roster.m_changed.notify_all();
    }

    CUseEnd(const CUseEnd&) = delete;
    CUseEnd& operator=(const CUseEnd&) = delete;
    CUseEnd(CUseEnd&&) = delete;
    CUseEnd& operator=(CUseEnd&&) = delete;

private:
    CCameraRoster& m_roster;
    const std::vector<std::string> m_serialNumbers;
};

CCameraRoster::CCameraRoster(IRosterObserver& observer)
    : m_observer{observer}
{
}

void CCameraRoster::ReplaceFound(const NetworkSurvey& survey)
{
    Change([this, &survey] {
        const std::vector<PortInfo> ports = SortPorts(survey.ports, m_ports);
        const std::map<std::string, FoundCamera> cameras = KeepOnce(survey.cameras, ports);
        std::erase_if(m_entries, [&cameras](const Entry& entry) { return IsOnlyFound(entry.row.status) && !cameras.contains(entry.row.camera.sSerialNumber); });
        for (const auto& [sSerialNumber, found] : cameras)
        {
            Entry* pEntry = Find(sSerialNumber);
            if (pEntry == nullptr)
            {
                pEntry = &m_entries.emplace_back();
            }

            pEntry->row.camera = found.camera;
            pEntry->sPortId = found.sPortId;
            if (m_inspected.contains(sSerialNumber))
            {
                pEntry->row.status = CameraStatus::Inspecting;
            }
            else if (IsOnlyFound(pEntry->row.status))
            {
                pEntry->row.status = found.bInUse ? CameraStatus::InUse : CameraStatus::Found;
            }
        }

        std::ranges::sort(m_entries, [](const Entry& left, const Entry& right) {
            return IsBefore(GetCameraName(left.row.camera), left.row.camera.sSerialNumber, GetCameraName(right.row.camera), right.row.camera.sSerialNumber);
        });
        NumberPorts(ports);
        if (m_selected && Find(*m_selected) == nullptr)
        {
            SelectFirstChecked();
        }
    });
}

bool CCameraRoster::IsEmpty() const
{
    const std::scoped_lock lock{m_mutex};
    return m_entries.empty();
}

std::vector<NumberedPort> CCameraRoster::GetPorts() const
{
    const std::scoped_lock lock{m_mutex};
    return m_ports;
}

bool CCameraRoster::Check(const std::string& sSerialNumber)
{
    bool bChecked = false;
    Change([&] {
        Entry* const pEntry = Find(sSerialNumber);
        if (pEntry == nullptr || pEntry->row.status != CameraStatus::Found)
        {
            return;
        }

        pEntry->row.status = CameraStatus::Connecting;
        pEntry->row.bChecked = true;
        pEntry->unchecked = std::stop_source{};
        m_connectQueue.push_back(sSerialNumber);
        ++m_checkRevision;
        bChecked = true;
    });
    return bChecked;
}

bool CCameraRoster::Uncheck(const std::string& sSerialNumber)
{
    std::optional<std::stop_source> unchecked;
    Change([&] {
        Entry* const pEntry = Find(sSerialNumber);
        if (pEntry != nullptr && pEntry->row.bChecked && pEntry->row.status != CameraStatus::Inspecting)
        {
            unchecked = pEntry->unchecked;
            RemoveCheck(*pEntry);
        }
    });

    if (!unchecked)
    {
        return false;
    }

    // Not while the list is locked, because this runs code of whoever waits for the stop.
    unchecked->request_stop();
    return true;
}

void CCameraRoster::Select(const std::string& sSerialNumber)
{
    Change([&] {
        if (Find(sSerialNumber) != nullptr)
        {
            m_selected = sSerialNumber;
        }
    });
}

std::optional<std::string> CCameraRoster::GetSelected() const
{
    const std::scoped_lock lock{m_mutex};
    return m_selected;
}

std::optional<LinkTask> CCameraRoster::TakeLinkTask(std::chrono::steady_clock::time_point now)
{
    std::optional<LinkTask> task;
    {
        const std::scoped_lock lock{m_mutex};
        m_taskSerialNumber.reset();
        if (!m_setCameras)
        {
            task = TakeCloseTask()
                       .or_else([this] { return TakeDropTask(); })
                       .or_else([this] { return TakeConnectTask(); })
                       .or_else([this, now] { return TakeReconnectTask(now); });
        }
    }
    // For who waits until the last task has ended its connection.
    m_changed.notify_all();
    return task;
}

std::unique_ptr<CCheckedCamera> CCameraRoster::Admit(std::unique_ptr<CCheckedCamera> pCamera, std::chrono::steady_clock::time_point now)
{
    Change([&] {
        const std::string sSerialNumber = pCamera->GetCamera().sSerialNumber;
        Entry* const pEntry = FindTried(sSerialNumber);
        if (pEntry == nullptr)
        {
            return;
        }

        if (!pEntry->row.bChecked)
        {
            pEntry->row.status = CameraStatus::Found;
            return;
        }

        pEntry->row.status = CameraStatus::Connected;
        pEntry->row.format = pCamera->GetFormat();
        pEntry->pCamera = std::move(pCamera);
        pEntry->bAttached = true;
        pEntry->connectedAt = now;
        m_selected = sSerialNumber;
    });
    return pCamera;
}

void CCameraRoster::Refuse(const std::string& sSerialNumber)
{
    Change([&] {
        m_taskSerialNumber.reset();
        if (Entry* const pEntry = FindTried(sSerialNumber))
        {
            pEntry->row.status = CameraStatus::Found;
            RemoveCheck(*pEntry);
        }
    });
}

std::optional<NotResent> CCameraRoster::Readmit(const std::string& sSerialNumber, std::unique_ptr<ILiveCamera> pCamera, std::chrono::steady_clock::time_point now)
{
    CCheckedCamera* pLost = nullptr;
    {
        const std::scoped_lock lock{m_mutex};
        Entry* const pEntry = Find(sSerialNumber);
        if (pEntry == nullptr || pEntry->row.status != CameraStatus::Lost)
        {
            return std::nullopt;
        }

        pLost = pEntry->pCamera.get();
        pEntry->bAttached = true;
        m_used.insert(sSerialNumber);
    }

    const CUseEnd useEnd{*this, {sSerialNumber}};
    NotResent notResent = pLost->Reattach(std::move(pCamera));
    bool bConnected = false;
    Change([&] {
        Entry* const pEntry = Find(sSerialNumber);
        if (pEntry != nullptr && pEntry->row.status == CameraStatus::Lost)
        {
            pEntry->row.status = CameraStatus::Connected;
            pEntry->row.format = pLost->GetFormat();
            pEntry->connectedAt = now;
            bConnected = true;
        }
    });
    return bConnected ? std::optional{std::move(notResent)} : std::nullopt;
}

std::vector<std::unique_ptr<CCheckedCamera>> CCameraRoster::TakeAll()
{
    Change([this] {
        for (Entry& entry : m_entries)
        {
            RemoveCheck(entry);
        }
    });

    std::vector<std::unique_ptr<CCheckedCamera>> cameras;
    {
        std::unique_lock lock{m_mutex};
        m_changed.wait(lock, [this] { return m_used.empty(); });
        for (UncheckedCamera& unchecked : m_unchecked)
        {
            cameras.push_back(std::move(unchecked.pCamera));
        }
        m_unchecked.clear();
        m_setCameras.reset();
        m_taskSerialNumber.reset();
    }
    // Nobody has to wait for the end of these connections, because the program ends too.
    m_changed.notify_all();
    return cameras;
}

bool CCameraRoster::Use(const std::string& sSerialNumber, const std::function<void(CCheckedCamera& camera)>& use)
{
    const std::expected<UsableCamera, UseRefusal> usable = BeginUse(sSerialNumber);
    if (!usable)
    {
        return false;
    }

    const CUseEnd useEnd{*this, {sSerialNumber}};
    use(usable->camera);
    return true;
}

bool CCameraRoster::UseEachConnected(const std::function<void(CCheckedCamera& camera, int iPortNumber, std::chrono::steady_clock::time_point connectedAt)>& use)
{
    std::vector<std::string> serialNumbers;
    {
        const std::scoped_lock lock{m_mutex};
        if (m_setCameras)
        {
            return false;
        }

        for (const Entry& entry : m_entries)
        {
            serialNumbers.push_back(entry.row.camera.sSerialNumber);
        }
    }

    for (const std::string& sSerialNumber : serialNumbers)
    {
        const std::expected<UsableCamera, UseRefusal> usable = BeginUse(sSerialNumber);
        if (usable)
        {
            const CUseEnd useEnd{*this, {sSerialNumber}};
            use(usable->camera, usable->iPortNumber, usable->connectedAt);
        }
        else if (usable.error() == UseRefusal::CapturingSet)
        {
            return false;
        }
    }

    return true;
}

void CCameraRoster::MarkLost(const std::string& sSerialNumber, std::chrono::steady_clock::time_point now)
{
    Change([&] {
        Entry* const pEntry = Find(sSerialNumber);
        if (pEntry != nullptr && pEntry->row.status == CameraStatus::Connected)
        {
            pEntry->row.status = CameraStatus::Lost;
            pEntry->retryAt = now + RETRY_INTERVAL;
        }
    });
}

std::optional<SetParty> CCameraRoster::BeginSet()
{
    std::optional<SetParty> party;
    Change([&] {
        std::vector<CCheckedCamera*> cameras;
        for (const Entry& entry : m_entries)
        {
            if (entry.row.bChecked && entry.row.status == CameraStatus::Connecting)
            {
                return;
            }

            if (entry.row.status == CameraStatus::Connected)
            {
                cameras.push_back(entry.pCamera.get());
            }
        }
        if (m_setCameras || cameras.empty())
        {
            return;
        }

        party = MakeParty();
        m_setCameras = std::move(cameras);
    });
    return party;
}

bool CCameraRoster::UseSet(const std::function<void(std::span<CCheckedCamera* const> cameras)>& use)
{
    std::vector<CCheckedCamera*> cameras;
    std::vector<std::string> serialNumbers;
    {
        std::unique_lock lock{m_mutex};
        // None of them is taken before all are free, so that no other thread can wait for this one meanwhile.
        const auto isUsed = [this](const CCheckedCamera* pCamera) { return m_used.contains(GetSerialNumber(pCamera)); };
        m_changed.wait(lock, [&] { return !m_setCameras || std::ranges::none_of(*m_setCameras, isUsed); });
        if (!m_setCameras)
        {
            return false;
        }

        cameras = *m_setCameras;
        std::ranges::transform(cameras, std::back_inserter(serialNumbers), GetSerialNumber);
        m_used.insert(serialNumbers.begin(), serialNumbers.end());
    }

    const CUseEnd useEnd{*this, std::move(serialNumbers)};
    use(cameras);
    return true;
}

void CCameraRoster::EndSet(std::chrono::steady_clock::time_point now)
{
    Change([this, now] {
        for (Entry& entry : m_entries)
        {
            if (IsInSet(entry))
            {
                entry.connectedAt = now;
            }
        }
        m_setCameras.reset();
    });
}

std::expected<CCheckedCamera*, LendRefusal> CCameraRoster::Lend(const std::string& sSerialNumber, std::chrono::steady_clock::time_point deadline, std::stop_token stopToken)
{
    std::unique_lock lock{m_mutex};
    const bool bDecided = m_changed.wait_until(lock, stopToken, deadline, [&] {
        const Entry* const pEntry = Find(sSerialNumber);
        if (pEntry != nullptr && pEntry->row.status == CameraStatus::Lost)
        {
            return true;
        }

        if (pEntry != nullptr && (pEntry->row.status == CameraStatus::Connecting || IsInSet(*pEntry)))
        {
            return false;
        }

        const bool bChecked = pEntry != nullptr && pEntry->row.bChecked;
        return !m_used.contains(sSerialNumber) && (bChecked || !IsConnectionEnding(sSerialNumber));
    });
    if (!bDecided)
    {
        return std::unexpected{stopToken.stop_requested() ? LendRefusal::Stopped : LendRefusal::TimedOut};
    }

    Entry* const pEntry = Find(sSerialNumber);
    if (pEntry == nullptr || !pEntry->row.bChecked)
    {
        return std::unexpected{LendRefusal::NotChecked};
    }

    if (pEntry->row.status == CameraStatus::Lost)
    {
        return std::unexpected{LendRefusal::Lost};
    }

    pEntry->row.status = CameraStatus::Inspecting;
    m_used.insert(sSerialNumber);
    NotifyObserver();
    return pEntry->pCamera.get();
}

void CCameraRoster::Return(const std::string& sSerialNumber, std::chrono::steady_clock::time_point now)
{
    Change([&] {
        m_used.erase(sSerialNumber);
        // The list has given it away when the program ends.
        Entry* const pEntry = Find(sSerialNumber);
        if (pEntry != nullptr && pEntry->row.status == CameraStatus::Inspecting)
        {
            pEntry->row.status = CameraStatus::Connected;
            pEntry->connectedAt = now;
        }
    });
}

void CCameraRoster::BeginInspection(const std::string& sSerialNumber)
{
    std::stop_source unchecked{std::nostopstate};
    Change([&] {
        m_inspected.insert(sSerialNumber);
        if (Entry* const pEntry = Find(sSerialNumber))
        {
            unchecked = pEntry->unchecked;
            RemoveCheck(*pEntry);
            pEntry->row.status = CameraStatus::Inspecting;
        }
    });
    unchecked.request_stop();
}

void CCameraRoster::EndInspection(const std::string& sSerialNumber)
{
    Change([&] {
        m_inspected.erase(sSerialNumber);
        if (Entry* const pEntry = Find(sSerialNumber))
        {
            pEntry->row.status = CameraStatus::Found;
        }
    });
}

void CCameraRoster::Change(const std::function<void()>& change)
{
    {
        const std::scoped_lock lock{m_mutex};
        change();
        NotifyObserver();
    }
    m_changed.notify_all();
}

std::expected<CCameraRoster::UsableCamera, CCameraRoster::UseRefusal> CCameraRoster::BeginUse(const std::string& sSerialNumber)
{
    std::unique_lock lock{m_mutex};
    const auto findConnected = [&] {
        Entry* const pEntry = Find(sSerialNumber);
        return pEntry != nullptr && pEntry->row.status == CameraStatus::Connected ? pEntry : nullptr;
    };
    m_changed.wait(lock, [&] { return m_setCameras || findConnected() == nullptr || !m_used.contains(sSerialNumber); });
    if (m_setCameras)
    {
        return std::unexpected{UseRefusal::CapturingSet};
    }

    const Entry* const pEntry = findConnected();
    if (pEntry == nullptr)
    {
        return std::unexpected{UseRefusal::NotConnected};
    }

    m_used.insert(sSerialNumber);
    return UsableCamera{.camera = *pEntry->pCamera, .iPortNumber = pEntry->row.iPortNumber, .connectedAt = pEntry->connectedAt};
}

SetParty CCameraRoster::MakeParty() const
{
    SetParty party{.checkRevision = m_checkRevision};
    std::set<std::string> portIds;
    for (const Entry& entry : m_entries)
    {
        if (!entry.row.bChecked)
        {
            continue;
        }

        const std::optional<MissingReason> missing = GetMissingReason(entry.row.status);
        party.members.push_back({.camera = entry.row.camera, .missing = missing});
        if (!missing)
        {
            portIds.insert(entry.sPortId);
        }
    }

    for (const NumberedPort& port : m_ports)
    {
        if (portIds.contains(port.port.sId))
        {
            party.portIds.push_back(port.port.sId);
        }
    }

    return party;
}

CCameraRoster::Entry* CCameraRoster::Find(const std::string& sSerialNumber)
{
    const auto entry = std::ranges::find(m_entries, sSerialNumber, [](const Entry& candidate) -> const std::string& { return candidate.row.camera.sSerialNumber; });
    return entry == m_entries.end() ? nullptr : &*entry;
}

CCameraRoster::Entry* CCameraRoster::FindTried(const std::string& sSerialNumber)
{
    Entry* const pEntry = Find(sSerialNumber);
    return pEntry != nullptr && pEntry->row.status == CameraStatus::Connecting && !std::ranges::contains(m_connectQueue, sSerialNumber) ? pEntry : nullptr;
}

bool CCameraRoster::IsInSet(const Entry& entry) const
{
    return m_setCameras && std::ranges::contains(*m_setCameras, entry.pCamera.get());
}

bool CCameraRoster::IsConnectionEnding(const std::string& sSerialNumber) const
{
    const auto isIt = [&sSerialNumber](const UncheckedCamera& unchecked) { return unchecked.bAttached && unchecked.pCamera->GetCamera().sSerialNumber == sSerialNumber; };
    return m_taskSerialNumber == sSerialNumber || std::ranges::any_of(m_unchecked, isIt);
}

void CCameraRoster::RemoveCheck(Entry& entry)
{
    if (!entry.row.bChecked)
    {
        return;
    }

    const std::string& sSerialNumber = entry.row.camera.sSerialNumber;
    // A try that has begun ends first.
    if (FindTried(sSerialNumber) == nullptr)
    {
        entry.row.status = CameraStatus::Found;
    }

    entry.row.bChecked = false;
    ++m_checkRevision;
    std::erase(m_connectQueue, sSerialNumber);
    if (entry.pCamera)
    {
        m_unchecked.push_back({.pCamera = std::move(entry.pCamera), .bAttached = entry.bAttached});
    }
    if (m_selected == sSerialNumber)
    {
        SelectFirstChecked();
    }
}

void CCameraRoster::SelectFirstChecked()
{
    const auto first = std::ranges::find_if(m_entries, [](const Entry& entry) { return entry.row.bChecked; });
    m_selected = first == m_entries.end() ? std::nullopt : std::optional{first->row.camera.sSerialNumber};
}

void CCameraRoster::NumberPorts(const std::vector<PortInfo>& portsInOrder)
{
    m_ports.clear();
    for (const PortInfo& port : portsInOrder)
    {
        const int iNumber = static_cast<int>(m_ports.size()) + 1;
        bool bHasCamera = false;
        for (Entry& entry : m_entries)
        {
            if (entry.sPortId == port.sId)
            {
                entry.row.iPortNumber = iNumber;
                bHasCamera = true;
            }
        }

        if (bHasCamera)
        {
            m_ports.push_back({.iNumber = iNumber, .port = port});
        }
    }
}

void CCameraRoster::NotifyObserver()
{
    std::vector<CameraRow> rows;
    for (const Entry& entry : m_entries)
    {
        rows.push_back(entry.row);
    }
    if (rows == m_toldRows && m_selected == m_toldSelected)
    {
        return;
    }

    m_toldRows = std::move(rows);
    m_toldSelected = m_selected;
    m_observer.OnRosterChanged(m_toldRows, m_toldSelected);
}

std::optional<LinkTask> CCameraRoster::TakeCloseTask()
{
    const auto closing = std::ranges::find_if(m_unchecked, [this](const UncheckedCamera& unchecked) { return !m_used.contains(unchecked.pCamera->GetCamera().sSerialNumber); });
    if (closing == m_unchecked.end())
    {
        return std::nullopt;
    }

    if (closing->bAttached)
    {
        m_taskSerialNumber = closing->pCamera->GetCamera().sSerialNumber;
    }
    CloseTask task{.pCamera = std::move(closing->pCamera)};
    m_unchecked.erase(closing);
    return task;
}

std::optional<LinkTask> CCameraRoster::TakeDropTask()
{
    const auto lost = std::ranges::find_if(m_entries, [this](const Entry& entry) { return entry.row.status == CameraStatus::Lost && entry.bAttached && !m_used.contains(entry.row.camera.sSerialNumber); });
    if (lost == m_entries.end())
    {
        return std::nullopt;
    }

    lost->bAttached = false;
    m_taskSerialNumber = lost->row.camera.sSerialNumber;
    // This tells the camera nothing and only the observer of the settings something. The connection ends with the task.
    return DropTask{.camera = lost->row.camera, .pDead = lost->pCamera->Detach()};
}

std::optional<LinkTask> CCameraRoster::TakeConnectTask()
{
    // The connection before the last check has to end first.
    const auto next = std::ranges::find_if(m_connectQueue, [this](const std::string& sSerialNumber) { return !m_used.contains(sSerialNumber); });
    if (next == m_connectQueue.end())
    {
        return std::nullopt;
    }

    const Entry& entry = *Find(*next);
    m_taskSerialNumber = *next;
    m_connectQueue.erase(next);
    return ConnectTask{.camera = entry.row.camera, .unchecked = entry.unchecked.get_token()};
}

std::optional<LinkTask> CCameraRoster::TakeReconnectTask(std::chrono::steady_clock::time_point now)
{
    // The one that waits longest, because a try can take so long that others are due again before the last one had its turn.
    Entry* pNext = nullptr;
    for (Entry& entry : m_entries)
    {
        const bool bDue = entry.row.status == CameraStatus::Lost && !entry.bAttached && entry.retryAt <= now;
        if (bDue && (pNext == nullptr || entry.retryAt < pNext->retryAt))
        {
            pNext = &entry;
        }
    }
    if (pNext == nullptr)
    {
        return std::nullopt;
    }

    pNext->retryAt = now + RETRY_INTERVAL;
    m_taskSerialNumber = pNext->row.camera.sSerialNumber;
    return ReconnectTask{.camera = pNext->row.camera, .unchecked = pNext->unchecked.get_token()};
}
