#pragma once

#include "domain/interfaces/IDataRepository.h"

#include <string>
#include <vector>

namespace logistics {

class AuditLog;

class ContainerService {
public:
    explicit ContainerService(IDataRepository& repository,
                              AuditLog* auditLog = nullptr);

    void registerShippingLine(const std::string& shippingLineId,
                              const std::string& shippingLineName,
                              const std::vector<std::string>& operatingRouteIds,
                              const std::string& rawRoleCode = "NVDH");

    void registerShippingRoute(const std::string& shippingRouteId,
                               const std::string& shippingRouteName,
                               int distanceKm,
                               const std::vector<std::string>& operatingLineIds,
                               const std::string& rawRoleCode = "NVDH");

    void linkRouteToLine(const std::string& shippingRouteId,
                         const std::string& shippingLineId,
                         const std::string& rawRoleCode = "NVDH");

    void registerContainer(const std::string& containerId,
                           bool outOfService = false,
                           const std::string& rawRoleCode = "NVDH");

    // API phục vụ luồng phân bổ và tích hợp AllocateContainerCommand (YCTC5)
    void allocateContainer(const std::string& containerId,
                           const std::string& shippingRouteId,
                           const std::string& shipmentId,
                           const std::string& rawRoleCode = "NVDH");

    void releaseContainer(const std::string& containerId,
                          const std::string& expectedShipmentId = {},
                          const std::string& rawRoleCode = "NVDH");

    std::vector<std::string> listAvailableContainerIds() const;

private:
    IDataRepository& repository_;
    AuditLog* auditLog_;
};

} // namespace logistics
