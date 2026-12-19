#pragma once
#include "domain/fees/Tariff.h"
#include <iosfwd>

namespace logistics {
class TariffMenu {
public:
    // Chỉ xem biểu phí do hãng cung cấp, không cho nhân viên chỉnh giá.
    void show(const Tariff& tariff, std::ostream& output) const;
};
}
