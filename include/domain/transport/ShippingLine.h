#pragma once

#include <string>
#include <vector>

namespace logistics {

// Biểu diễn một hãng vận chuyển đường biển và danh sách tuyến hãng khai thác.
// Invariant:
// - shippingLineId_ không rỗng sau khi trim.
// - shippingLineName_ không rỗng sau khi trim.
// - operatingShippingRouteIds_ không chứa mã tuyến rỗng hoặc trùng lặp.
class ShippingLine {
public:
    ShippingLine(std::string shippingLineId,
                 std::string shippingLineName,
                 std::vector<std::string> operatingShippingRouteIds);

    const std::string& getShippingLineId() const noexcept;
    const std::string& getShippingLineName() const noexcept;
    const std::vector<std::string>& getOperatingShippingRouteIds() const noexcept;

    bool operatesShippingRoute(const std::string& shippingRouteId) const;
    void addOperatingShippingRoute(const std::string& shippingRouteId);

private:
    std::string shippingLineId_;
    std::string shippingLineName_;
    std::vector<std::string> operatingShippingRouteIds_;
};

} // namespace logistics