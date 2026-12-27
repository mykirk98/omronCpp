#include "CurrentBasis.h"

#include "Mode.h"
#include "ReferenceShelf.h"
#include "Settings.h"
#include "SettingsKeeper.h"
#include "VerdictBasis.h"

CCurrentBasis::CCurrentBasis(Mode mode, const CReferenceShelf& references, const CSettingsKeeper& settings)
    : m_mode{mode},
      m_references{references},
      m_settings{settings}
{
}

VerdictBasis CCurrentBasis::Get() const
{
    return VerdictBasis{.pReference = m_references.Get(m_mode), .sensitivity = m_settings.Get().sensitivity};
}
