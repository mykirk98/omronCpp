#include "ReferenceShelf.h"

#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "ILogger.h"
#include "IReferenceRepository.h"
#include "Mode.h"
#include "Notice.h"
#include "Reference.h"
#include "ReferenceInfo.h"

CReferenceShelf::CReferenceShelf(IReferenceRepository& repository, ILogger& logger)
    : m_repository{repository},
      m_logger{logger}
{
}

bool CReferenceShelf::Load(Mode mode)
{
    m_references.erase(mode);
    std::expected<std::optional<CReference>, std::string> loaded = m_repository.Load(mode);
    if (!loaded)
    {
        LogNotice(m_logger, ReferenceUnreadable{.mode = mode}, loaded.error());
        return false;
    }

    std::optional<CReference>& reference = *loaded;
    if (reference)
    {
        m_references[mode] = std::make_shared<const CReference>(std::move(*reference));
    }

    return true;
}

std::shared_ptr<const CReference> CReferenceShelf::Get(Mode mode) const noexcept
{
    const auto found = m_references.find(mode);
    return found == m_references.end() ? nullptr : found->second;
}

std::optional<ReferenceInfo> CReferenceShelf::GetInfo(Mode mode) const
{
    const std::shared_ptr<const CReference> pReference = Get(mode);
    if (!pReference)
    {
        return std::nullopt;
    }

    const ReferenceData& data = pReference->GetData();
    return ReferenceInfo{.sName = data.sName, .iImageCount = data.iImageCount, .createdAt = data.createdAt};
}

std::expected<void, std::string> CReferenceShelf::Replace(Mode mode, CReference reference)
{
    std::expected<void, std::string> saved = m_repository.Save(mode, reference);
    if (saved)
    {
        m_references[mode] = std::make_shared<const CReference>(std::move(reference));
    }

    return saved;
}
