#pragma once
#include "domain/fees/Tariff.h"
#include <iosfwd>
#include <string>

namespace logistics {
class TariffQueryService;
class TariffMenu {
public:
    // Chỉ xem biểu phí do hãng cung cấp, không cho nhân viên chỉnh giá.
    void run(const std::string& rawRoleCode, const TariffQueryService& service, std::ostream& output) const;
    void show(const Tariff& tariff, std::ostream& output) const;
};
}
