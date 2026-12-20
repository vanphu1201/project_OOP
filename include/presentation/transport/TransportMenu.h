#pragma once

#include "domain/transport/ContainerService.h"
#include "domain/transport/ShipmentScheduleMonitor.h"

#include <iostream>
#include <string>

namespace logistics {
class IDataRepository;
class AuditLog;
class UndoService;
} // namespace logistics

namespace logistics::presentation::transport {

void runTransportMenu(ContainerService& containerService,
                      const ShipmentScheduleMonitor& monitor,
                      const std::string& rawRoleCode,
                      std::istream& in = std::cin,
                      std::ostream& out = std::cout,
                      IDataRepository* repository = nullptr,
                      UndoService* undoService = nullptr,
                      AuditLog* auditLog = nullptr);

} // namespace logistics::presentation::transport
