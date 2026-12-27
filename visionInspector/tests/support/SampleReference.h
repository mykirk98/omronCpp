#pragma once

#include <string>

#include "Reference.h"

/**
 * @brief Make valid values of a reference without calculating them from images. The same name always gives the same values.
 * @param sName Name of the reference, not empty.
 * @return Values with one other shape; the maps belong to the caller, who may change them.
 */
[[nodiscard]] ReferenceData MakeSampleReferenceData(const std::string& sName);

/**
 * @brief Make a valid reference for tests that do not depend on what it judges.
 * @param sName Name of the reference, not empty.
 * @return Reference with the values of `MakeSampleReferenceData`.
 * @throws std::bad_expected_access<std::string> The name is empty.
 */
[[nodiscard]] CReference MakeSampleReference(const std::string& sName);
