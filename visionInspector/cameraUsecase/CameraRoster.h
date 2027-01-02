#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <stop_token>
#include <string>
#include <variant>
#include <vector>

#include "CameraDescriptor.h"
#include "CameraRow.h"
#include "CheckedCamera.h"
#include "ILiveCamera.h"
#include "NetworkSurvey.h"
#include "SyncSet.h"

class IRosterObserver;

/**
 * @brief Task to give a camera back what the program changed and to disconnect it, because its check was removed.
 */
struct CloseTask
{
    std::unique_ptr<CCheckedCamera> pCamera; ///< The camera, never null, which may have been lost before
};

/**
 * @brief Task to destroy a connection that brings no images any more.
 */
struct DropTask
{
    CameraDescriptor camera;            ///< The camera, which stays checked
    std::unique_ptr<ILiveCamera> pDead; ///< The connection, never null, which can take seconds to destroy
};

/**
 * @brief Task to connect to a camera that was just checked, which ends with `CCameraRoster::Admit` or `CCameraRoster::Refuse`.
 */
struct ConnectTask
{
    CameraDescriptor camera;   ///< The camera
    std::stop_token unchecked; ///< Gets a stop when the check is removed
};

/**
 * @brief Task to try once to connect to a lost camera again, which ends with `CCameraRoster::Readmit` when that works.
 */
struct ReconnectTask
{
    CameraDescriptor camera;   ///< The camera
    std::stop_token unchecked; ///< Gets a stop when the check is removed
};

/**
 * @brief Something that takes long and that one thread does after the other.
 */
using LinkTask = std::variant<CloseTask, DropTask, ConnectTask, ReconnectTask>;

/**
 * @brief A checked camera at the time that a set was requested.
 */
struct SetMember
{
    CameraDescriptor camera;              ///< The camera
    std::optional<MissingReason> missing; ///< `NotConnected` or `Inspecting` when it cannot capture with the others, or nothing when it does
};

/**
 * @brief The cameras of a set, which do not change any more after it was requested.
 */
struct SetParty
{
    std::vector<SetMember> members;   ///< Every checked camera, in the order of the list
    std::vector<std::string> portIds; ///< `PortInfo::sId` of each port with a camera that captures, in the order of their numbers
    uint64_t checkRevision = 0;       ///< How often a camera was checked or lost its check so far, also by the program, so that an equal number means the same checked cameras
};

/**
 * @brief A port on which a camera of the list was found.
 */
struct NumberedPort
{
    int iNumber = 0; ///< Number that a person sees, from 1
    PortInfo port;   ///< The port
};

/**
 * @brief Why the inspection workspace does not get a camera from the list.
 */
enum class LendRefusal
{
    NotChecked, ///< The program has no connection to it, so the inspection may connect on its own
    Lost,       ///< No images come from it
    TimedOut,   ///< It was still being connected, disconnected or used, such as for a set, at the deadline
    Stopped     ///< A stop was requested while it was still being connected, disconnected or used, such as for a set
};

/**
 * @brief The cameras that were found and those that a person checked, with their connections. Several threads may use one object at once, and it gives each camera to one of them at a time.
 */
class CCameraRoster final
{
public:
    static constexpr std::chrono::seconds RETRY_INTERVAL{10}; ///< Time from the loss of a camera, and from each try, to the next try to connect to it

    /**
     * @param observer Gets the list each time it changes, in the order of the changes; must outlive this object and not call it.
     */
    explicit CCameraRoster(IRosterObserver& observer);

    /**
     * @brief Put the cameras of a search into the list, in the order of their names, and drop the lines of all others that are `Found` or `InUse`.
     * @param survey What the search found, empty after one that failed.
     */
    void ReplaceFound(const NetworkSurvey& survey);

    /** @brief Tell whether the list has no line. */
    [[nodiscard]] bool IsEmpty() const;

    /**
     * @brief Get the ports of the cameras in the list.
     * @return Ports in the order of their numbers, which is that of their names.
     */
    [[nodiscard]] std::vector<NumberedPort> GetPorts() const;

    /**
     * @brief Check a camera that is `Found`, so that it gets connected.
     * @param sSerialNumber Serial number of the camera.
     * @return `false` when it is not in the list or not `Found`, which changes nothing.
     */
    [[nodiscard]] bool Check(const std::string& sSerialNumber);

    /**
     * @brief Remove the check of a camera, which is `Found` from then on, or once a try to connect to it has ended, but stays in a set that is being captured.
     * @param sSerialNumber Serial number of the camera.
     * @return `false` when it is not checked or `Inspecting`, which changes nothing.
     */
    [[nodiscard]] bool Uncheck(const std::string& sSerialNumber);

    /**
     * @brief Select a camera of the list until another one is selected or connected.
     * @param sSerialNumber Serial number of the camera; one that is not in the list changes nothing.
     */
    void Select(const std::string& sSerialNumber);

    /**
     * @brief Tell which camera is selected.
     * @return Serial number of the camera, which is the first checked one of the list after the selected one lost its check or its line, or nothing when none is selected.
     */
    [[nodiscard]] std::optional<std::string> GetSelected() const;

    /**
     * @brief Take over the next task of the one thread that connects and disconnects: first what ends connections, then the cameras in the order in which they were checked, then the lost ones that are due.
     * @param now Time of this call.
     * @return The task, or nothing when there is none now, another thread uses its camera or a set is being captured, after which all that came up meanwhile follows. The caller must end every connection that it got from this object before it calls this again, because `Lend` stops waiting for that end then.
     */
    [[nodiscard]] std::optional<LinkTask> TakeLinkTask(std::chrono::steady_clock::time_point now);

    /**
     * @brief End a `ConnectTask` that worked: the camera is `Connected` and selected.
     * @param pCamera The camera, never null, which shoots `Continuous`.
     * @param now Time from which its images are expected, which is that of this call and not that of the task.
     * @return Null, or the camera when its check was removed meanwhile, so that the caller disconnects it before the next `TakeLinkTask`. It is `Found` then, and needs no `Refuse`.
     */
    [[nodiscard]] std::unique_ptr<CCheckedCamera> Admit(std::unique_ptr<CCheckedCamera> pCamera, std::chrono::steady_clock::time_point now);

    /**
     * @brief End a `ConnectTask` that did not work: the camera is `Found` and not checked.
     * @param sSerialNumber Serial number of the camera, which is no longer connected.
     */
    void Refuse(const std::string& sSerialNumber);

    /**
     * @brief End a `ReconnectTask` that worked: the camera gets what it had before the loss again and is `Connected`.
     * @param sSerialNumber Serial number of the camera.
     * @param pCamera New connection to the camera, never null.
     * @param now Time from which its images are expected, which is that of this call and not that of the task.
     * @return What the camera did not get again, or nothing when its check was removed meanwhile, in which case the new connection has ended or ends with a `CloseTask`.
     */
    [[nodiscard]] std::optional<NotResent> Readmit(const std::string& sSerialNumber, std::unique_ptr<ILiveCamera> pCamera, std::chrono::steady_clock::time_point now);

    /**
     * @brief Give all cameras to the thread that does the tasks before the program ends, after removing every check and waiting until nobody uses a camera, not even a lent one, but not for a set that `UseSet` has not begun to use.
     * @return Cameras to disconnect, also those that a `CloseTask` or a `DropTask` would have given.
     */
    [[nodiscard]] std::vector<std::unique_ptr<CCheckedCamera>> TakeAll();

    /**
     * @brief Use a connected camera alone, after waiting for the thread that uses it now.
     * @param sSerialNumber Serial number of the camera.
     * @param use Gets the camera, which it may use until it returns, whatever happens to the list meanwhile. It may call this object, except for `Use`, `UseEachConnected`, `UseSet`, `Lend` and `TakeAll`, which could wait for it forever.
     * @return `false` when the camera is not `Connected` or a set is being captured, in which case this waits no longer and does not call `use`.
     */
    bool Use(const std::string& sSerialNumber, const std::function<void(CCheckedCamera& camera)>& use);

    /**
     * @brief Use every connected camera alone, one after the other in the order of the list.
     * @param use Gets the same as in `Use`, with the number of the port of the camera and the time from which its images are expected.
     * @return `false` when a set is being captured, in which case this does not call `use`, or not any more when the set began meanwhile.
     */
    [[nodiscard]] bool UseEachConnected(const std::function<void(CCheckedCamera& camera, int iPortNumber, std::chrono::steady_clock::time_point connectedAt)>& use);

    /**
     * @brief Tell that no images come from a `Connected` camera any more, which is `Lost` then.
     * @param sSerialNumber Serial number of the camera; one that is not `Connected` any more stays as it is, which cannot happen when `use` calls this.
     * @param now Time from which `RETRY_INTERVAL` counts.
     */
    void MarkLost(const std::string& sSerialNumber, std::chrono::steady_clock::time_point now);

    /**
     * @brief Begin a set with the cameras that are `Connected` now, which only `UseSet` gives to anybody until `EndSet`, without waiting for whoever uses one of them.
     * @return The cameras, in which case `EndSet` has to follow whatever happens, or nothing when none is `Connected`, a checked one is `Connecting` or the last set has not ended.
     */
    [[nodiscard]] std::optional<SetParty> BeginSet();

    /**
     * @brief Use the cameras of the set from `BeginSet` alone and all at once, after waiting for every thread that uses one of them now.
     * @param use Gets those that were `Connected` then, in the order of the list, also when their check was removed meanwhile. It may call the same as in `Use`.
     * @return `false` when no set has begun or `TakeAll` has given its cameras away, in which case `use` is not called.
     */
    [[nodiscard]] bool UseSet(const std::function<void(std::span<CCheckedCamera* const> cameras)>& use);

    /**
     * @brief End the set from `BeginSet`, if there still is one, so that its cameras can be used as before and the tasks go on.
     * @param now Time from which the images of its cameras are expected again.
     */
    void EndSet(std::chrono::steady_clock::time_point now);

    /**
     * @brief Give a connected camera to the inspection workspace, which is `Inspecting` then, after waiting while it is being connected or disconnected, belongs to a set that is being captured or another thread uses it.
     * @param sSerialNumber Serial number of the camera.
     * @param deadline Time at which the waiting ends.
     * @param stopToken A stop ends the waiting at once.
     * @return The camera, never null, which only the caller may use until it calls `Return`, or why it gets none.
     */
    [[nodiscard]] std::expected<CCheckedCamera*, LendRefusal> Lend(const std::string& sSerialNumber, std::chrono::steady_clock::time_point deadline, std::stop_token stopToken);

    /**
     * @brief Take back a camera from `Lend`, which is `Connected` again.
     * @param sSerialNumber Serial number of the camera, which shoots `Continuous` again if it answers.
     * @param now Time from which its images are expected.
     */
    void Return(const std::string& sSerialNumber, std::chrono::steady_clock::time_point now);

    /**
     * @brief Tell that the inspection workspace connected on its own to a camera, which is `Inspecting` until `EndInspection`.
     * @param sSerialNumber Serial number of the camera, which may be missing in the list until the next search; a check that it got meanwhile is removed, because nobody else can connect to it.
     */
    void BeginInspection(const std::string& sSerialNumber);

    /**
     * @brief Tell that the inspection workspace disconnected the camera from `BeginInspection`, which is `Found` again.
     * @param sSerialNumber Serial number of the camera.
     */
    void EndInspection(const std::string& sSerialNumber);

private:
    /** @brief A line of the list and what this object needs to know besides. */
    struct Entry
    {
        CameraRow row;                                     ///< What the observer gets
        std::string sPortId;                               ///< `PortInfo::sId` of its port
        std::stop_source unchecked;                        ///< Gets a stop when the check of now is removed; a new check has a new one
        std::unique_ptr<CCheckedCamera> pCamera;           ///< Null unless the camera is `Connected`, `Lost` or lent
        bool bAttached = false;                            ///< `pCamera` has a connection, which a `DropTask` still has to end when the camera is `Lost`
        std::chrono::steady_clock::time_point connectedAt; ///< Time from which its images are expected
        std::chrono::steady_clock::time_point retryAt;     ///< Time of the next `ReconnectTask` of a `Lost` camera
    };

    /** @brief A camera whose check was removed and that waits for its `CloseTask`. */
    struct UncheckedCamera
    {
        std::unique_ptr<CCheckedCamera> pCamera; ///< The camera, never null
        bool bAttached = false;                  ///< `pCamera` has a connection
    };

    /** @brief A connected camera that this thread may use now. */
    struct UsableCamera
    {
        CCheckedCamera& camera;                            ///< The camera
        int iPortNumber = 0;                               ///< Number of its port
        std::chrono::steady_clock::time_point connectedAt; ///< Time from which its images are expected
    };

    /** @brief Why a thread may not use a camera now. */
    enum class UseRefusal
    {
        NotConnected, ///< The camera is not `Connected`
        CapturingSet  ///< A set is being captured, also when the camera is not part of it
    };

    class CUseEnd;

    /** @brief Change the list, then tell the observer what changed and wake every thread that waits. */
    void Change(const std::function<void()>& change);

    /** @brief Wait until this thread may use a camera, which others may not from then on, or tell why it may not. */
    [[nodiscard]] std::expected<UsableCamera, UseRefusal> BeginUse(const std::string& sSerialNumber);

    // The functions below are called with m_mutex locked.

    /** @brief Put the cameras of a set that begins now together, when no checked one is being connected. */
    [[nodiscard]] SetParty MakeParty() const;

    [[nodiscard]] Entry* Find(const std::string& sSerialNumber);

    /** @brief Find a camera to which the thread of the tasks is trying to connect for the first time. */
    [[nodiscard]] Entry* FindTried(const std::string& sSerialNumber);

    /** @brief Tell whether the camera of a line belongs to the set that has not ended, which a line does not tell any more once its check was removed. */
    [[nodiscard]] bool IsInSet(const Entry& entry) const;

    /** @brief Tell whether the program may still be connected to a camera that is not checked any more, so that nobody can connect to it. */
    [[nodiscard]] bool IsConnectionEnding(const std::string& sSerialNumber) const;

    /** @brief Remove the check of a camera, if it has one, and all that comes with it. */
    void RemoveCheck(Entry& entry);
    void SelectFirstChecked();

    /** @brief Give the ports of the lines their numbers, and forget the others. */
    void NumberPorts(const std::vector<PortInfo>& portsInOrder);
    void NotifyObserver();

    [[nodiscard]] std::optional<LinkTask> TakeCloseTask();
    [[nodiscard]] std::optional<LinkTask> TakeDropTask();
    [[nodiscard]] std::optional<LinkTask> TakeConnectTask();
    [[nodiscard]] std::optional<LinkTask> TakeReconnectTask(std::chrono::steady_clock::time_point now);

    IRosterObserver& m_observer;

    // Never locked while a camera is used, connected or disconnected, but while the observers are told, so that they get the changes in their order.
    mutable std::mutex m_mutex;
    std::condition_variable_any m_changed;         // Also after a camera is no longer used.
    std::vector<Entry> m_entries;                  // In the order of the names.
    std::vector<NumberedPort> m_ports;             // In the order of the numbers.
    std::optional<std::string> m_selected;         // Serial number of a line.
    std::deque<std::string> m_connectQueue;        // Serial numbers of the cameras whose ConnectTask nobody took yet.
    std::deque<UncheckedCamera> m_unchecked;       // Their lines may be gone or connecting again.
    std::optional<std::string> m_taskSerialNumber; // Of the camera to which the last task may still have a connection.
    std::set<std::string> m_used;                  // Serial numbers of the cameras that belong to one thread now.
    std::set<std::string> m_inspected;             // Serial numbers of the cameras to which the inspection connected on its own. Their lines may be gone.
    std::vector<CameraRow> m_toldRows;             // What the observer got last.
    std::optional<std::string> m_toldSelected;
    uint64_t m_checkRevision = 0; // How often a camera was checked or lost its check.
    // Those of the set that has not ended, in the order of the list, or nothing while there is none. One that loses its check
    // moves to m_unchecked and stays, because nobody takes a task before the end of the set.
    std::optional<std::vector<CCheckedCamera*>> m_setCameras;
};
