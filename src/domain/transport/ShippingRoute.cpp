#include "domain/transport/ShippingRoute.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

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

ShippingRoute::ShippingRoute(std::string shippingRouteId,
                             std::string shippingRouteName,
                             int distanceKm,
                             std::vector<std::string> operatingShippingLineIds)
    : shippingRouteId_(requireNonEmpty(shippingRouteId, "shippingRouteId")),
      shippingRouteName_(requireNonEmpty(shippingRouteName, "shippingRouteName")),
      distanceKm_(distanceKm) {
    if (distanceKm_ <= 0) {
        throw std::invalid_argument("distanceKm phai lon hon 0.");
    }
    if (operatingShippingLineIds.empty()) {
        throw std::invalid_argument("operatingShippingLineIds phai co it nhat mot hang van chuyen.");
    }

    for (const auto& lineId : operatingShippingLineIds) {
        std::string cleanedLineId = requireNonEmpty(lineId, "shippingLineId");
        if (std::find(operatingShippingLineIds_.begin(),
                      operatingShippingLineIds_.end(),
                      cleanedLineId) != operatingShippingLineIds_.end()) {
            throw std::invalid_argument("operatingShippingLineIds chua ma hang trung lap: " + cleanedLineId);
        }
        operatingShippingLineIds_.push_back(std::move(cleanedLineId));
    }
}

const std::string& ShippingRoute::getShippingRouteId() const noexcept {
    return shippingRouteId_;
}

const std::string& ShippingRoute::getShippingRouteName() const noexcept {
    return shippingRouteName_;
}

int ShippingRoute::getDistanceKm() const noexcept {
    return distanceKm_;
}

const std::vector<std::string>& ShippingRoute::getOperatingShippingLineIds() const noexcept {
    return operatingShippingLineIds_;
}

bool ShippingRoute::isOperatedBy(const std::string& shippingLineId) const {
    const std::string cleanedLineId = trim(shippingLineId);
    return std::find(operatingShippingLineIds_.begin(),
                     operatingShippingLineIds_.end(),
                     cleanedLineId) != operatingShippingLineIds_.end();
}

void ShippingRoute::addOperatingShippingLine(const std::string& shippingLineId) {
    std::string cleanedLineId = requireNonEmpty(shippingLineId, "shippingLineId");
    if (std::find(operatingShippingLineIds_.begin(),
                  operatingShippingLineIds_.end(),
                  cleanedLineId) != operatingShippingLineIds_.end()) {
        throw std::invalid_argument("Hang van chuyen da co tren tuyen: " + cleanedLineId);
    }
    operatingShippingLineIds_.push_back(std::move(cleanedLineId));
}

} // namespace logistics