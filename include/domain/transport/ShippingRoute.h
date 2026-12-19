#pragma once

#include <string>
#include <vector>

namespace logistics {

// Biểu diễn một tuyến vận chuyển đường biển.
// Invariant:
// - shippingRouteId_ không rỗng sau khi trim.
// - shippingRouteName_ không rỗng sau khi trim.
// - distanceKm_ > 0.
// - operatingShippingLineIds_ chứa ít nhất một mã hãng vận chuyển, không rỗng và không trùng lặp.
class ShippingRoute {
public:
    ShippingRoute(std::string shippingRouteId,
                  std::string shippingRouteName,
                  int distanceKm,
                  std::vector<std::string> operatingShippingLineIds);

    const std::string& getShippingRouteId() const noexcept;
    const std::string& getShippingRouteName() const noexcept;
    int getDistanceKm() const noexcept;
    const std::vector<std::string>& getOperatingShippingLineIds() const noexcept;

    bool isOperatedBy(const std::string& shippingLineId) const;
    void addOperatingShippingLine(const std::string& shippingLineId);

private:
    std::string shippingRouteId_;
    std::string shippingRouteName_;
    int distanceKm_;
    std::vector<std::string> operatingShippingLineIds_;
};

} // namespace logistics