#include "domain/transport/ContainerService.h"

#include "domain/booking/Shipment.h"
#include "domain/transport/Container.h"
#include "domain/transport/ShippingLine.h"
#include "domain/transport/ShippingRoute.h"

#include <stdexcept>
#include <utility>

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
} // namespace

ContainerService::ContainerService(IDataRepository& repository)
    : repository_(repository) {}

void ContainerService::registerShippingLine(
    const std::string& shippingLineId,
    const std::string& shippingLineName,
    const std::vector<std::string>& operatingRouteIds) {
    const std::string id = trimCopy(shippingLineId);
    if (id.empty()) {
        throw std::invalid_argument("shippingLineId must not be empty");
    }
    if (repository_.existsShippingLine(id)) {
        throw std::logic_error("ShippingLine already exists: " + id);
    }

    TransactionScope tx(repository_);
    ShippingLine line(id, shippingLineName, operatingRouteIds);
    repository_.saveShippingLine(line);
    tx.commit();
}

void ContainerService::registerShippingRoute(
    const std::string& shippingRouteId,
    const std::string& shippingRouteName,
    int distanceKm,
    const std::vector<std::string>& operatingLineIds) {
    const std::string id = trimCopy(shippingRouteId);
    if (id.empty()) {
        throw std::invalid_argument("shippingRouteId must not be empty");
    }
    if (repository_.existsShippingRoute(id)) {
        throw std::logic_error("ShippingRoute already exists: " + id);
    }

    TransactionScope tx(repository_);
    ShippingRoute route(id, shippingRouteName, distanceKm, operatingLineIds);
    repository_.saveShippingRoute(route);
    tx.commit();
}

void ContainerService::linkRouteToLine(const std::string& shippingRouteId,
                                     const std::string& shippingLineId) {
    const std::string routeId = trimCopy(shippingRouteId);
    const std::string lineId = trimCopy(shippingLineId);

    ShippingRoute* route = repository_.findShippingRouteById(routeId);
    if (route == nullptr) {
        throw std::runtime_error("ShippingRoute not found: " + routeId);
    }
    ShippingLine* line = repository_.findShippingLineById(lineId);
    if (line == nullptr) {
        throw std::runtime_error("ShippingLine not found: " + lineId);
    }

    TransactionScope tx(repository_);
    route->addOperatingShippingLine(lineId);
    line->addOperatingShippingRoute(routeId);
    repository_.saveShippingRoute(*route);
    repository_.saveShippingLine(*line);
    tx.commit();
}

void ContainerService::registerContainer(const std::string& containerId,
                                         bool outOfService) {
    const std::string id = trimCopy(containerId);
    if (id.empty()) {
        throw std::invalid_argument("containerId must not be empty");
    }
    if (repository_.existsContainer(id)) {
        throw std::logic_error("Container already exists: " + id);
    }

    TransactionScope tx(repository_);
    Container container(id,
                        outOfService ? ContainerStatus::OutOfService
                                     : ContainerStatus::Available);
    repository_.saveContainer(container);
    tx.commit();
}

void ContainerService::allocateContainer(const std::string& containerId,
                                         const std::string& shippingRouteId,
                                         const std::string& shipmentId) {
    const std::string cId = trimCopy(containerId);
    const std::string rId = trimCopy(shippingRouteId);
    const std::string sId = trimCopy(shipmentId);

    if (cId.empty() || rId.empty() || sId.empty()) {
        throw std::invalid_argument("containerId, shippingRouteId, and shipmentId are required");
    }

    const ShippingRoute* route = repository_.findShippingRouteById(rId);
    if (route == nullptr) {
        throw std::runtime_error("ShippingRoute not found: " + rId);
    }

    Container* container = repository_.findContainerById(cId);
    if (container == nullptr) {
        throw std::runtime_error("Container not found: " + cId);
    }

    if (container->isOutOfService()) {
        throw std::logic_error("Container is out of service and cannot be allocated: " + cId);
    }

    if (container->isInUse()) {
        if (container->getShipmentId() == sId) {
            throw std::logic_error("Container already allocated to shipment: " + sId);
        }
        throw std::logic_error("Container is already in use by another shipment: " +
                               container->getShipmentId());
    }

    const Shipment* shipment = repository_.findShipmentById(sId);
    if (shipment != nullptr) {
        if (shipment->getStatus() != ShipmentStatus::BookingIssued) {
            throw std::logic_error("Container can only be allocated when Shipment is BookingIssued");
        }
        if (shipment->getRouteId() != rId) {
            throw std::logic_error("ShippingRoute does not match Shipment routeId");
        }
        if (!shipment->getShippingLineId().empty() &&
            !route->isOperatedBy(shipment->getShippingLineId())) {
            throw std::logic_error("ShippingRoute is not operated by Shipment shippingLineId");
        }
        if (shipment->getContainerId().has_value() &&
            *shipment->getContainerId() != cId) {
            throw std::logic_error("Shipment already references another container");
        }
    }

    TransactionScope tx(repository_);
    container->allocate(rId, sId);
    repository_.saveContainer(*container);
    tx.commit();
}

void ContainerService::releaseContainer(const std::string& containerId,
                                        const std::string& expectedShipmentId) {
    const std::string cId = trimCopy(containerId);
    const std::string expectedShip = trimCopy(expectedShipmentId);

    if (cId.empty()) {
        throw std::invalid_argument("containerId must not be empty");
    }

    Container* container = repository_.findContainerById(cId);
    if (container == nullptr) {
        throw std::runtime_error("Container not found: " + cId);
    }

    if (!container->isInUse()) {
        throw std::logic_error("Container is not currently in use: " + cId);
    }

    if (!expectedShip.empty() && container->getShipmentId() != expectedShip) {
        throw std::logic_error("Container-Shipment mismatch on release for container: " + cId);
    }

    TransactionScope tx(repository_);
    container->release();
    repository_.saveContainer(*container);
    tx.commit();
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