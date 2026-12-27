#pragma once

#include <string>

#include "LocalTime.h"

/**
 * @brief What the screen shows about a reference.
 */
struct ReferenceInfo
{
    std::string sName;   ///< Name that a person gave the reference
    int iImageCount = 0; ///< Normal images it was made from
    LocalTime createdAt; ///< When the reference was made
};
