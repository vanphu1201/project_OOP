#pragma once

#include "domain/interfaces/IDataRepository.h"

#include <string>
#include <vector>

namespace logistics {

class ContainerService {
public:
    explicit ContainerService(IDataRepository& repository);

    void registerShippingLine(const std::string& shippingLineId,
                              const std::string& shippingLineName,
                              const std::vector<std::string>& operatingRouteIds);

    void registerShippingRoute(const std::string& shippingRouteId,
                               const std::string& shippingRouteName,
                               int distanceKm,
                               const std::vector<std::string>& operatingLineIds);

    void linkRouteToLine(const std::string& shippingRouteId,
                         const std::string& shippingLineId);

    void registerContainer(const std::string& containerId, bool outOfService = false);

    // API phục vụ luồng phân bổ và tích hợp AllocateContainerCommand (YCTC5)
    void allocateContainer(const std::string& containerId,
                           const std::string& shippingRouteId,
                           const std::string& shipmentId);

    void releaseContainer(const std::string& containerId,
                          const std::string& expectedShipmentId = {});

    std::vector<std::string> listAvailableContainerIds() const;

private:
    IDataRepository& repository_;
};

} // namespace logistics