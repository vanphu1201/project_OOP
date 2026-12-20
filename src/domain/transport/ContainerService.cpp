#include "domain/transport/ContainerService.h"

#include "domain/audit/AuditLog.h"
#include "domain/booking/Shipment.h"
#include "domain/common/Role.h"
#include "domain/transport/Container.h"
#include "domain/transport/ShippingLine.h"
#include "domain/transport/ShippingRoute.h"

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace logistics {

namespace {

std::string trimCopy(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

std::string safeAuditId(const std::string& id) {
    return id.empty() ? "(trong)" : id;
}

std::string joinStrings(const std::vector<std::string>& items) {
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) {
            out += ',';
        }
        out += items[i];
    }
    return out;
}

const char* containerStatusToString(ContainerStatus status) noexcept {
    switch (status) {
        case ContainerStatus::Available:
            return "Available";
        case ContainerStatus::InUse:
            return "InUse";
        case ContainerStatus::OutOfService:
            return "OutOfService";
    }
    return "Khong xac dinh";
}

const char* shipmentStatusToString(ShipmentStatus status) noexcept {
    switch (status) {
        case ShipmentStatus::BookingIssued:
            return "BookingIssued";
        case ShipmentStatus::InTransit:
            return "InTransit";
        case ShipmentStatus::ArrivedAtPort:
            return "ArrivedAtPort";
        case ShipmentStatus::Completed:
            return "Completed";
        case ShipmentStatus::Cancelled:
            return "Cancelled";
    }
    return "Khong xac dinh";
}

std::string shippingLineSnapshot(const ShippingLine& line) {
    return "id=" + line.getShippingLineId() +
           ";name=" + line.getShippingLineName() +
           ";routes=" + joinStrings(line.getOperatingShippingRouteIds());
}

std::string shippingRouteSnapshot(const ShippingRoute& route) {
    return "id=" + route.getShippingRouteId() +
           ";name=" + route.getShippingRouteName() +
           ";distanceKm=" + std::to_string(route.getDistanceKm()) +
           ";lines=" + joinStrings(route.getOperatingShippingLineIds());
}

std::string containerSnapshot(const Container& container) {
    return "id=" + container.getContainerId() +
           ";status=" + containerStatusToString(container.getStatus()) +
           ";route=" + container.getShippingRouteId() +
           ";shipment=" + container.getShipmentId();
}

std::string shipmentSnapshot(const Shipment& shipment) {
    return "id=" + shipment.getShipmentId() +
           ";status=" + shipmentStatusToString(shipment.getStatus()) +
           ";route=" + shipment.getRouteId() +
           ";container=" + shipment.getContainerId().value_or("");
}

void recordFailureSafe(AuditLog* auditLog,
                       const std::string& rawRoleCode,
                       const std::string& operationType,
                       const std::string& correlationId,
                       std::vector<AffectedObjectChange> changes,
                       const std::string& reason) noexcept {
    if (auditLog == nullptr) {
        return;
    }
    try {
        const std::string safeOp = trimCopy(operationType).empty()
                                       ? "ThaoTacVanTai"
                                       : operationType;
        const std::string safeCorr = trimCopy(correlationId).empty()
                                         ? "(trong)"
                                         : correlationId;
        const std::string safeReason = trimCopy(reason).empty()
                                           ? "Thao tac bi tu choi"
                                           : reason;
        (void)auditLog->recordFailure(rawRoleCode, safeOp, safeCorr,
                                      std::move(changes), safeReason);
    } catch (...) {
        // Giữ nguyên ngoại lệ nghiệp vụ gốc nếu việc ghi log lỗi gặp sự cố.
    }
}

void recordSuccessOrThrow(AuditLog* auditLog,
                          Role role,
                          const std::string& operationType,
                          const std::string& correlationId,
                          AuditActionKind actionKind,
                          std::vector<AffectedObjectChange> changes) {
    if (auditLog == nullptr) {
        return;
    }
    if (!auditLog->recordSuccess(role, operationType, correlationId,
                                 actionKind, std::move(changes))) {
        throw std::runtime_error("Khong ghi duoc nhat ky kiem toan (audit log) cho thao tac: " +
                                 operationType);
    }
}

Role requireNvdhOrReject(AuditLog* auditLog,
                         const std::string& rawRoleCode,
                         const std::string& operationType,
                         const std::string& correlationId,
                         const std::string& objectType,
                         const std::string& objectId,
                         const std::string& currentSnapshot) {
    const std::optional<Role> parsed = parseRole(rawRoleCode);
    if (!parsed.has_value()) {
        const std::string reason = "Ma vai tro khong hop le cho thao tac: " + operationType;
        recordFailureSafe(auditLog, rawRoleCode, operationType, correlationId,
                          {AffectedObjectChange(objectType, objectId,
                                                currentSnapshot, currentSnapshot)},
                          reason);
        throw std::logic_error(reason + " (" + rawRoleCode + ")");
    }
    if (*parsed != Role::NVDH) {
        const std::string reason = "Tu choi truy cap: chi NVDH moi duoc thuc hien thao tac " +
                                   operationType;
        recordFailureSafe(auditLog, rawRoleCode, operationType, correlationId,
                          {AffectedObjectChange(objectType, objectId,
                                                currentSnapshot, currentSnapshot)},
                          reason);
        throw std::logic_error(reason);
    }
    return *parsed;
}

} // namespace

ContainerService::ContainerService(IDataRepository& repository, AuditLog* auditLog)
    : repository_(repository), auditLog_(auditLog) {}

void ContainerService::registerShippingLine(
    const std::string& shippingLineId,
    const std::string& shippingLineName,
    const std::vector<std::string>& operatingRouteIds,
    const std::string& rawRoleCode) {
    const std::string id = trimCopy(shippingLineId);
    const std::string safeId = safeAuditId(id);
    const ShippingLine* existing = id.empty() ? nullptr : repository_.findShippingLineById(id);
    const std::string existingSnap = existing ? shippingLineSnapshot(*existing) : "";

    const Role role = requireNvdhOrReject(
        auditLog_, rawRoleCode, "RegisterShippingLine", safeId,
        "ShippingLine", safeId, existingSnap);

    if (id.empty()) {
        const std::string reason = "Ma hang van chuyen khong duoc de trong";
        recordFailureSafe(auditLog_, rawRoleCode, "RegisterShippingLine", safeId,
                          {AffectedObjectChange("ShippingLine", safeId, "", "")}, reason);
        throw std::invalid_argument(reason);
    }
    if (existing != nullptr) {
        const std::string reason = "Hang van chuyen da ton tai: " + id;
        recordFailureSafe(auditLog_, rawRoleCode, "RegisterShippingLine", id,
                          {AffectedObjectChange("ShippingLine", id, existingSnap, existingSnap)},
                          reason);
        throw std::logic_error(reason);
    }

    std::optional<ShippingLine> line;
    try {
        line.emplace(id, shippingLineName, operatingRouteIds);
    } catch (const std::exception& ex) {
        recordFailureSafe(auditLog_, rawRoleCode, "RegisterShippingLine", id,
                          {AffectedObjectChange("ShippingLine", id, "", "")}, ex.what());
        throw;
    }

    const bool ownsTx = !repository_.isInTransaction();
    std::optional<TransactionScope> tx;
    if (ownsTx) {
        tx.emplace(repository_);
    }

    repository_.saveShippingLine(*line);

    if (tx.has_value()) {
        tx->commit();
    }

    recordSuccessOrThrow(auditLog_, role, "RegisterShippingLine", id,
                         AuditActionKind::Create,
                         {AffectedObjectChange("ShippingLine", id, "",
                                               shippingLineSnapshot(*line))});
}

void ContainerService::registerShippingRoute(
    const std::string& shippingRouteId,
    const std::string& shippingRouteName,
    int distanceKm,
    const std::vector<std::string>& operatingLineIds,
    const std::string& rawRoleCode) {
    const std::string id = trimCopy(shippingRouteId);
    const std::string safeId = safeAuditId(id);
    const ShippingRoute* existing = id.empty() ? nullptr : repository_.findShippingRouteById(id);
    const std::string existingSnap = existing ? shippingRouteSnapshot(*existing) : "";

    const Role role = requireNvdhOrReject(
        auditLog_, rawRoleCode, "RegisterShippingRoute", safeId,
        "ShippingRoute", safeId, existingSnap);

    if (id.empty()) {
        const std::string reason = "Ma tuyen van chuyen khong duoc de trong";
        recordFailureSafe(auditLog_, rawRoleCode, "RegisterShippingRoute", safeId,
                          {AffectedObjectChange("ShippingRoute", safeId, "", "")}, reason);
        throw std::invalid_argument(reason);
    }
    if (existing != nullptr) {
        const std::string reason = "Tuyen van chuyen da ton tai: " + id;
        recordFailureSafe(auditLog_, rawRoleCode, "RegisterShippingRoute", id,
                          {AffectedObjectChange("ShippingRoute", id, existingSnap, existingSnap)},
                          reason);
        throw std::logic_error(reason);
    }

    std::optional<ShippingRoute> route;
    try {
        route.emplace(id, shippingRouteName, distanceKm, operatingLineIds);
    } catch (const std::exception& ex) {
        recordFailureSafe(auditLog_, rawRoleCode, "RegisterShippingRoute", id,
                          {AffectedObjectChange("ShippingRoute", id, "", "")}, ex.what());
        throw;
    }

    const bool ownsTx = !repository_.isInTransaction();
    std::optional<TransactionScope> tx;
    if (ownsTx) {
        tx.emplace(repository_);
    }

    repository_.saveShippingRoute(*route);

    if (tx.has_value()) {
        tx->commit();
    }

    recordSuccessOrThrow(auditLog_, role, "RegisterShippingRoute", id,
                         AuditActionKind::Create,
                         {AffectedObjectChange("ShippingRoute", id, "",
                                               shippingRouteSnapshot(*route))});
}

void ContainerService::linkRouteToLine(const std::string& shippingRouteId,
                                       const std::string& shippingLineId,
                                       const std::string& rawRoleCode) {
    const std::string routeId = trimCopy(shippingRouteId);
    const std::string lineId = trimCopy(shippingLineId);
    const std::string safeRouteId = safeAuditId(routeId);
    const std::string safeLineId = safeAuditId(lineId);
    const std::string corrId = safeRouteId + ":" + safeLineId;

    ShippingRoute* route = routeId.empty() ? nullptr : repository_.findShippingRouteById(routeId);
    const std::string routeBefore = route ? shippingRouteSnapshot(*route) : "";

    const Role role = requireNvdhOrReject(
        auditLog_, rawRoleCode, "LinkRouteToLine", corrId,
        "ShippingRoute", safeRouteId, routeBefore);

    if (routeId.empty() || lineId.empty()) {
        const std::string reason = "Ma tuyen va ma hang van chuyen khong duoc de trong";
        recordFailureSafe(auditLog_, rawRoleCode, "LinkRouteToLine", corrId,
                          {AffectedObjectChange("ShippingRoute", safeRouteId,
                                                routeBefore, routeBefore)},
                          reason);
        throw std::invalid_argument(reason);
    }
    if (route == nullptr) {
        const std::string reason = "Khong tim thay tuyen van chuyen: " + routeId;
        recordFailureSafe(auditLog_, rawRoleCode, "LinkRouteToLine", corrId,
                          {AffectedObjectChange("ShippingRoute", routeId, "", "")}, reason);
        throw std::runtime_error(reason);
    }

    ShippingLine* line = repository_.findShippingLineById(lineId);
    if (line == nullptr) {
        const std::string reason = "Khong tim thay hang van chuyen: " + lineId;
        recordFailureSafe(auditLog_, rawRoleCode, "LinkRouteToLine", corrId,
                          {AffectedObjectChange("ShippingRoute", routeId, routeBefore, routeBefore),
                           AffectedObjectChange("ShippingLine", lineId, "", "")},
                          reason);
        throw std::runtime_error(reason);
    }

    const std::string lineBefore = shippingLineSnapshot(*line);
    const bool routeHasLine = route->isOperatedBy(lineId);
    const bool lineHasRoute = line->operatesShippingRoute(routeId);
    if (routeHasLine && lineHasRoute) {
        return; // Đã đồng bộ sẵn 2 chiều
    }

    ShippingRoute updatedRoute = *route;
    ShippingLine updatedLine = *line;
    std::vector<AffectedObjectChange> changes;

    try {
        if (!routeHasLine) {
            updatedRoute.addOperatingShippingLine(lineId);
            changes.emplace_back("ShippingRoute", routeId, routeBefore,
                                 shippingRouteSnapshot(updatedRoute));
        }
        if (!lineHasRoute) {
            updatedLine.addOperatingShippingRoute(routeId);
            changes.emplace_back("ShippingLine", lineId, lineBefore,
                                 shippingLineSnapshot(updatedLine));
        }
    } catch (const std::exception& ex) {
        recordFailureSafe(auditLog_, rawRoleCode, "LinkRouteToLine", corrId,
                          {AffectedObjectChange("ShippingRoute", routeId, routeBefore, routeBefore),
                           AffectedObjectChange("ShippingLine", lineId, lineBefore, lineBefore)},
                          ex.what());
        throw;
    }

    const bool ownsTx = !repository_.isInTransaction();
    std::optional<TransactionScope> tx;
    if (ownsTx) {
        tx.emplace(repository_);
    }

    if (!routeHasLine) {
        repository_.saveShippingRoute(updatedRoute);
    }
    if (!lineHasRoute) {
        repository_.saveShippingLine(updatedLine);
    }

    if (tx.has_value()) {
        tx->commit();
    }

    recordSuccessOrThrow(auditLog_, role, "LinkRouteToLine", corrId,
                         AuditActionKind::Update, std::move(changes));
}

void ContainerService::registerContainer(const std::string& containerId,
                                         bool outOfService,
                                         const std::string& rawRoleCode) {
    const std::string id = trimCopy(containerId);
    const std::string safeId = safeAuditId(id);
    const Container* existing = id.empty() ? nullptr : repository_.findContainerById(id);
    const std::string existingSnap = existing ? containerSnapshot(*existing) : "";

    const Role role = requireNvdhOrReject(
        auditLog_, rawRoleCode, "RegisterContainer", safeId,
        "Container", safeId, existingSnap);

    if (id.empty()) {
        const std::string reason = "Ma container khong duoc de trong";
        recordFailureSafe(auditLog_, rawRoleCode, "RegisterContainer", safeId,
                          {AffectedObjectChange("Container", safeId, "", "")}, reason);
        throw std::invalid_argument(reason);
    }
    if (existing != nullptr) {
        const std::string reason = "Container da ton tai: " + id;
        recordFailureSafe(auditLog_, rawRoleCode, "RegisterContainer", id,
                          {AffectedObjectChange("Container", id, existingSnap, existingSnap)},
                          reason);
        throw std::logic_error(reason);
    }

    std::optional<Container> container;
    try {
        container.emplace(id, outOfService ? ContainerStatus::OutOfService
                                           : ContainerStatus::Available);
    } catch (const std::exception& ex) {
        recordFailureSafe(auditLog_, rawRoleCode, "RegisterContainer", id,
                          {AffectedObjectChange("Container", id, "", "")}, ex.what());
        throw;
    }

    const bool ownsTx = !repository_.isInTransaction();
    std::optional<TransactionScope> tx;
    if (ownsTx) {
        tx.emplace(repository_);
    }

    repository_.saveContainer(*container);

    if (tx.has_value()) {
        tx->commit();
    }

    recordSuccessOrThrow(auditLog_, role, "RegisterContainer", id,
                         AuditActionKind::Create,
                         {AffectedObjectChange("Container", id, "",
                                               containerSnapshot(*container))});
}

void ContainerService::allocateContainer(const std::string& containerId,
                                         const std::string& shippingRouteId,
                                         const std::string& shipmentId,
                                         const std::string& rawRoleCode) {
    const std::string cId = trimCopy(containerId);
    const std::string rId = trimCopy(shippingRouteId);
    const std::string sId = trimCopy(shipmentId);
    const std::string safeCId = safeAuditId(cId);
    const std::string safeSId = safeAuditId(sId);
    const std::string corrId = safeCId + ":" + safeSId;

    Container* container = cId.empty() ? nullptr : repository_.findContainerById(cId);
    const std::string containerBefore = container ? containerSnapshot(*container) : "";

    const Role role = requireNvdhOrReject(
        auditLog_, rawRoleCode, "AllocateContainer", corrId,
        "Container", safeCId, containerBefore);

    if (cId.empty() || rId.empty() || sId.empty()) {
        const std::string reason =
            "Bat buoc nhap day du ma container, ma tuyen va ma lo hang (shipment)";
        recordFailureSafe(auditLog_, rawRoleCode, "AllocateContainer", corrId,
                          {AffectedObjectChange("Container", safeCId,
                                                containerBefore, containerBefore)},
                          reason);
        throw std::invalid_argument(reason);
    }

    const ShippingRoute* route = repository_.findShippingRouteById(rId);
    if (route == nullptr) {
        const std::string reason = "Khong tim thay tuyen van chuyen: " + rId;
        recordFailureSafe(auditLog_, rawRoleCode, "AllocateContainer", corrId,
                          {AffectedObjectChange("Container", cId, containerBefore, containerBefore),
                           AffectedObjectChange("ShippingRoute", rId, "", "")},
                          reason);
        throw std::runtime_error(reason);
    }

    if (container == nullptr) {
        const std::string reason = "Khong tim thay container: " + cId;
        recordFailureSafe(auditLog_, rawRoleCode, "AllocateContainer", corrId,
                          {AffectedObjectChange("Container", cId, "", "")}, reason);
        throw std::runtime_error(reason);
    }

    if (container->isOutOfService()) {
        const std::string reason = "Container dang ngung khai thac, khong the phan bo: " + cId;
        recordFailureSafe(auditLog_, rawRoleCode, "AllocateContainer", corrId,
                          {AffectedObjectChange("Container", cId, containerBefore, containerBefore)},
                          reason);
        throw std::logic_error(reason);
    }

    if (container->isInUse()) {
        const std::string reason =
            (container->getShipmentId() == sId)
                ? ("Container da duoc phan bo cho lo hang: " + sId)
                : ("Container dang duoc su dung cho lo hang khac: " +
                   container->getShipmentId());
        recordFailureSafe(auditLog_, rawRoleCode, "AllocateContainer", corrId,
                          {AffectedObjectChange("Container", cId, containerBefore, containerBefore)},
                          reason);
        throw std::logic_error(reason);
    }

    Shipment* shipment = repository_.findShipmentById(sId);
    if (shipment == nullptr) {
        const std::string reason = "Khong tim thay lo hang (shipment): " + sId;
        recordFailureSafe(auditLog_, rawRoleCode, "AllocateContainer", corrId,
                          {AffectedObjectChange("Container", cId, containerBefore, containerBefore),
                           AffectedObjectChange("Shipment", sId, "", "")},
                          reason);
        throw std::runtime_error(reason);
    }

    const std::string shipmentBefore = shipmentSnapshot(*shipment);
    auto rejectWithBoth = [&](const std::string& reason) {
        recordFailureSafe(auditLog_, rawRoleCode, "AllocateContainer", corrId,
                          {AffectedObjectChange("Container", cId, containerBefore, containerBefore),
                           AffectedObjectChange("Shipment", sId, shipmentBefore, shipmentBefore)},
                          reason);
    };

    if (shipment->getStatus() != ShipmentStatus::BookingIssued) {
        const std::string reason =
            "Chi duoc phan bo container khi lo hang o trang thai BookingIssued";
        rejectWithBoth(reason);
        throw std::logic_error(reason);
    }
    if (shipment->getRouteId() != rId) {
        const std::string reason = "Tuyen van chuyen khong khop voi tuyen cua lo hang";
        rejectWithBoth(reason);
        throw std::logic_error(reason);
    }
    if (!shipment->getShippingLineId().empty() &&
        !route->isOperatedBy(shipment->getShippingLineId())) {
        const std::string reason =
            "Tuyen van chuyen khong do hang van chuyen cua lo hang khai thac";
        rejectWithBoth(reason);
        throw std::logic_error(reason);
    }
    if (shipment->getContainerId().has_value() &&
        *shipment->getContainerId() != cId) {
        const std::string reason = "Lo hang da duoc gan voi mot container khac";
        rejectWithBoth(reason);
        throw std::logic_error(reason);
    }

    Container updatedContainer = *container;
    Shipment updatedShipment = *shipment;
    const bool needAssignShipment = !updatedShipment.getContainerId().has_value();

    try {
        updatedContainer.allocate(rId, sId);
        if (needAssignShipment) {
            updatedShipment.assignContainer(cId);
        }
    } catch (const std::exception& ex) {
        rejectWithBoth(ex.what());
        throw;
    }

    const bool ownsTx = !repository_.isInTransaction();
    std::optional<TransactionScope> tx;
    if (ownsTx) {
        tx.emplace(repository_);
    }

    repository_.saveContainer(updatedContainer);
    std::vector<AffectedObjectChange> changes;
    changes.emplace_back("Container", cId, containerBefore,
                         containerSnapshot(updatedContainer));
    if (needAssignShipment) {
        repository_.saveShipment(updatedShipment);
        changes.emplace_back("Shipment", sId, shipmentBefore,
                             shipmentSnapshot(updatedShipment));
    }

    if (tx.has_value()) {
        tx->commit();
    }

    recordSuccessOrThrow(auditLog_, role, "AllocateContainer", corrId,
                         AuditActionKind::Update, std::move(changes));
}

void ContainerService::releaseContainer(const std::string& containerId,
                                        const std::string& expectedShipmentId,
                                        const std::string& rawRoleCode) {
    const std::string cId = trimCopy(containerId);
    const std::string expectedShip = trimCopy(expectedShipmentId);
    const std::string safeCId = safeAuditId(cId);

    Container* container = cId.empty() ? nullptr : repository_.findContainerById(cId);
    const std::string containerBefore = container ? containerSnapshot(*container) : "";

    const Role role = requireNvdhOrReject(
        auditLog_, rawRoleCode, "ReleaseContainer", safeCId,
        "Container", safeCId, containerBefore);

    if (cId.empty()) {
        const std::string reason = "Ma container khong duoc de trong";
        recordFailureSafe(auditLog_, rawRoleCode, "ReleaseContainer", safeCId,
                          {AffectedObjectChange("Container", safeCId, "", "")}, reason);
        throw std::invalid_argument(reason);
    }
    if (container == nullptr) {
        const std::string reason = "Khong tim thay container: " + cId;
        recordFailureSafe(auditLog_, rawRoleCode, "ReleaseContainer", cId,
                          {AffectedObjectChange("Container", cId, "", "")}, reason);
        throw std::runtime_error(reason);
    }
    if (!container->isInUse()) {
        const std::string reason = "Container hien khong o trang thai dang su dung: " + cId;
        recordFailureSafe(auditLog_, rawRoleCode, "ReleaseContainer", cId,
                          {AffectedObjectChange("Container", cId, containerBefore, containerBefore)},
                          reason);
        throw std::logic_error(reason);
    }

    const std::string linkedShipmentId = container->getShipmentId();
    const std::string corrId = cId + ":" + safeAuditId(linkedShipmentId);

    if (!expectedShip.empty() && linkedShipmentId != expectedShip) {
        const std::string reason = "Ma lo hang khong khop voi container khi thu hoi: " + cId;
        recordFailureSafe(auditLog_, rawRoleCode, "ReleaseContainer", corrId,
                          {AffectedObjectChange("Container", cId, containerBefore, containerBefore)},
                          reason);
        throw std::logic_error(reason);
    }

    Shipment* shipment = linkedShipmentId.empty()
                             ? nullptr
                             : repository_.findShipmentById(linkedShipmentId);
    const std::string shipmentBefore = shipment ? shipmentSnapshot(*shipment) : "";

    bool needDetachShipment = false;
    if (shipment != nullptr && shipment->getContainerId().has_value()) {
        if (*shipment->getContainerId() != cId) {
            const std::string reason = "Lo hang dang lien ket voi mot container khac: " +
                                       *shipment->getContainerId();
            recordFailureSafe(auditLog_, rawRoleCode, "ReleaseContainer", corrId,
                              {AffectedObjectChange("Container", cId, containerBefore, containerBefore),
                               AffectedObjectChange("Shipment", linkedShipmentId,
                                                    shipmentBefore, shipmentBefore)},
                              reason);
            throw std::logic_error(reason);
        }
        needDetachShipment = true;
    }

    Container updatedContainer = *container;
    std::optional<Shipment> updatedShipment;

    try {
        updatedContainer.release();
        if (needDetachShipment) {
            updatedShipment.emplace(*shipment);
            updatedShipment->detachContainer();
        }
    } catch (const std::exception& ex) {
        std::vector<AffectedObjectChange> failChanges;
        failChanges.emplace_back("Container", cId, containerBefore, containerBefore);
        if (shipment != nullptr) {
            failChanges.emplace_back("Shipment", linkedShipmentId,
                                     shipmentBefore, shipmentBefore);
        }
        recordFailureSafe(auditLog_, rawRoleCode, "ReleaseContainer", corrId,
                          std::move(failChanges), ex.what());
        throw;
    }

    const bool ownsTx = !repository_.isInTransaction();
    std::optional<TransactionScope> tx;
    if (ownsTx) {
        tx.emplace(repository_);
    }

    repository_.saveContainer(updatedContainer);
    std::vector<AffectedObjectChange> changes;
    changes.emplace_back("Container", cId, containerBefore,
                         containerSnapshot(updatedContainer));
    if (updatedShipment.has_value()) {
        repository_.saveShipment(*updatedShipment);
        changes.emplace_back("Shipment", linkedShipmentId, shipmentBefore,
                             shipmentSnapshot(*updatedShipment));
    }

    if (tx.has_value()) {
        tx->commit();
    }

    recordSuccessOrThrow(auditLog_, role, "ReleaseContainer", corrId,
                         AuditActionKind::Update, std::move(changes));
}

std::vector<std::string> ContainerService::listAvailableContainerIds() const {
    std::vector<std::string> result;
    for (const Container* c : repository_.getAllContainers()) {
        if (c != nullptr && c->isAvailable()) {
            result.push_back(c->getContainerId());
        }
    }
    return result;
}

} // namespace logistics
