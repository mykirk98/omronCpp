#pragma once

#include <memory>

#include "Sensitivity.h"

class CReference;

/**
 * @brief What the verdicts of a list were made with. Two references are the same only when they are one object.
 */
struct VerdictBasis
{
    std::shared_ptr<const CReference> pReference; ///< Reference, or nothing when the images were inspected without one
    CSensitivity sensitivity;                     ///< How strictly the images were judged

    bool operator==(const VerdictBasis&) const = default;
};
