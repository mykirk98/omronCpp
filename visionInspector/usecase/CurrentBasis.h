#pragma once

#include "Mode.h"
#include "VerdictBasis.h"

class CReferenceShelf;
class CSettingsKeeper;

/**
 * @brief The reference and the sensitivity that a mode judges images with. Either may change at any time, so one inspection reads them only once.
 */
class CCurrentBasis final
{
public:
    /**
     * @param mode Mode whose reference is used.
     * @param references References of all modes; must outlive this object.
     * @param settings Settings with the sensitivity; must outlive this object.
     */
    CCurrentBasis(Mode mode, const CReferenceShelf& references, const CSettingsKeeper& settings);

    /**
     * @brief Read what an image would be judged with now.
     * @return Basis that later changes do not reach, without a reference when the mode has none.
     */
    [[nodiscard]] VerdictBasis Get() const;

private:
    const Mode m_mode;
    const CReferenceShelf& m_references;
    const CSettingsKeeper& m_settings;
};
