#include "domain/fees/TariffQueryService.h"
#include "domain/interfaces/IDataRepository.h"
#include "domain/audit/AuditLog.h"
#include "domain/common/Role.h"
#include <stdexcept>

namespace logistics {
TariffQueryService::TariffQueryService(const IDataRepository& repository, AuditLog& audit)
    : repository_(repository), audit_(audit) {}

std::vector<Tariff> TariffQueryService::listTariffs(const std::string& rawRoleCode) const {
    if (!parseRole(rawRoleCode)) {
        bool logged = false;
        try {
            logged = audit_.recordFailure(rawRoleCode, "ListTariffs", "LIST_TARIFFS",
                                          {AffectedObjectChange("Tariff", "ALL", "", "")},
                                          "Ma vai tro khong hop le");
        } catch (...) {}
        throw std::runtime_error(logged ? "Ma vai tro khong hop le" :
                                 "Ma vai tro khong hop le; khong ghi duoc audit");
    }
    // Tra cứu chỉ đọc không bắt buộc ghi nhật ký theo D2 C-44.
    std::vector<Tariff> result;
    for (const auto* tariff : repository_.getAllTariffs()) {
        if (!tariff) throw std::runtime_error("Repository tra bieu phi null");
        result.push_back(*tariff);
    }
    return result;
}
}
