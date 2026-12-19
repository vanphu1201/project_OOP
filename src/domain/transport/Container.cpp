#include "domain/transport/Container.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <string>
#include <utility>

namespace logistics {

namespace {

std::string trim(const std::string& value) {
    const auto begin = std::find_if_not(
        value.begin(), value.end(),
        [](unsigned char ch) { return std::isspace(ch) != 0; });
    const auto end = std::find_if_not(
        value.rbegin(), value.rend(),
        [](unsigned char ch) { return std::isspace(ch) != 0; }).base();
    if (begin >= end) {
        return "";
    }
    return std::string(begin, end);
}

std::string requireNonEmpty(const std::string& value, const std::string& fieldName) {
    std::string cleaned = trim(value);
    if (cleaned.empty()) {
        throw std::invalid_argument(fieldName + " khong duoc rong.");
    }
    return cleaned;
}

} // namespace

Container::Container(std::string containerId, ContainerStatus status)
    : containerId_(requireNonEmpty(containerId, "containerId")),
      status_(status),
      shippingRouteId_(),
      shipmentId_() {
    if (status_ == ContainerStatus::InUse) {
        throw std::invalid_argument(
            "Container o trang thai InUse phai co shippingRouteId va shipmentId.");
    }
}

Container::Container(std::string containerId,
                     ContainerStatus status,
                     std::string shippingRouteId,
                     std::string shipmentId)
    : containerId_(requireNonEmpty(containerId, "containerId")),
      status_(status),
      shippingRouteId_(trim(shippingRouteId)),
      shipmentId_(trim(shipmentId)) {
    if (status_ == ContainerStatus::InUse) {
        if (shippingRouteId_.empty() || shipmentId_.empty()) {
            throw std::invalid_argument(
                "Khi Container o trang thai InUse, shippingRouteId va shipmentId phai khac rong.");
        }
    } else {
        if (!shippingRouteId_.empty() || !shipmentId_.empty()) {
            throw std::invalid_argument(
                "Khi Container o trang thai Available hoac OutOfService, shippingRouteId va shipmentId phai rong.");
        }
    }
}

const std::string& Container::getContainerId() const noexcept {
    return containerId_;
}

ContainerStatus Container::getStatus() const noexcept {
    return status_;
}

const std::string& Container::getShippingRouteId() const noexcept {
    return shippingRouteId_;
}

const std::string& Container::getShipmentId() const noexcept {
    return shipmentId_;
}

bool Container::isAvailable() const noexcept {
    return status_ == ContainerStatus::Available;
}

bool Container::isInUse() const noexcept {
    return status_ == ContainerStatus::InUse;
}

bool Container::isOutOfService() const noexcept {
    return status_ == ContainerStatus::OutOfService;
}

void Container::allocate(const std::string& shippingRouteId, const std::string& shipmentId) {
    if (status_ != ContainerStatus::Available) {
        throw std::logic_error("Chi co the phan bo container dang o trang thai Available.");
    }
    std::string cleanedRouteId = requireNonEmpty(shippingRouteId, "shippingRouteId");
    std::string cleanedShipmentId = requireNonEmpty(shipmentId, "shipmentId");

    shippingRouteId_ = std::move(cleanedRouteId);
    shipmentId_ = std::move(cleanedShipmentId);
    status_ = ContainerStatus::InUse;
}

void Container::release() {
    if (status_ != ContainerStatus::InUse) {
        throw std::logic_error("Chi co the thu hoi container dang o trang thai InUse.");
    }
    shippingRouteId_.clear();
    shipmentId_.clear();
    status_ = ContainerStatus::Available;
}

} // namespace logistics