#pragma once
#include "domain/fees/Tariff.h"
#include <string>
#include <vector>

namespace logistics {
class IDataRepository;
class AuditLog;

class TariffQueryService {
public:
    TariffQueryService(const IDataRepository& repository, AuditLog& audit);
    std::vector<Tariff> listTariffs(const std::string& rawRoleCode) const;
private:
    const IDataRepository& repository_;
    AuditLog& audit_;
};
}
