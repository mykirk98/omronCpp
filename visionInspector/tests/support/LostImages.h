#pragma once

#include <chrono>
#include <cstdint>

class CCameraRoster;
class CFakeLiveCamera;

/**
 * @brief Expect that the lost images of a connected camera were counted from zero again at a time that a test knows only roughly. Two more get lost for that, with times that may be in the future.
 * @param roster Roster that has the camera.
 * @param camera The camera, which shoots `Continuous`.
 * @param lostCount Number of images that the camera has lost since it was connected.
 * @param earliest Earliest time at which the count can have begun again.
 * @param latest Latest time at which it can have.
 */
void ExpectCountedAnew(CCameraRoster& roster, CFakeLiveCamera& camera, uint64_t lostCount, std::chrono::steady_clock::time_point earliest, std::chrono::steady_clock::time_point latest);
