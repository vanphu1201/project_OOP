#include "domain/transport/ShippingLine.h"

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

ShippingLine::ShippingLine(std::string shippingLineId,
                           std::string shippingLineName,
                           std::vector<std::string> operatingShippingRouteIds)
    : shippingLineId_(requireNonEmpty(shippingLineId, "shippingLineId")),
      shippingLineName_(requireNonEmpty(shippingLineName, "shippingLineName")) {
    for (const auto& routeId : operatingShippingRouteIds) {
        std::string cleanedRouteId = requireNonEmpty(routeId, "shippingRouteId");
        if (std::find(operatingShippingRouteIds_.begin(),
                      operatingShippingRouteIds_.end(),
                      cleanedRouteId) != operatingShippingRouteIds_.end()) {
            throw std::invalid_argument("operatingShippingRouteIds chua ma tuyen trung lap: " + cleanedRouteId);
        }
        operatingShippingRouteIds_.push_back(std::move(cleanedRouteId));
    }
}

const std::string& ShippingLine::getShippingLineId() const noexcept {
    return shippingLineId_;
}

const std::string& ShippingLine::getShippingLineName() const noexcept {
    return shippingLineName_;
}

const std::vector<std::string>& ShippingLine::getOperatingShippingRouteIds() const noexcept {
    return operatingShippingRouteIds_;
}

bool ShippingLine::operatesShippingRoute(const std::string& shippingRouteId) const {
    const std::string cleanedRouteId = trim(shippingRouteId);
    return std::find(operatingShippingRouteIds_.begin(),
                     operatingShippingRouteIds_.end(),
                     cleanedRouteId) != operatingShippingRouteIds_.end();
}

void ShippingLine::addOperatingShippingRoute(const std::string& shippingRouteId) {
    std::string cleanedRouteId = requireNonEmpty(shippingRouteId, "shippingRouteId");
    if (std::find(operatingShippingRouteIds_.begin(),
                  operatingShippingRouteIds_.end(),
                  cleanedRouteId) != operatingShippingRouteIds_.end()) {
        throw std::invalid_argument("Tuyen da ton tai trong danh sach khai thac cua hang: " + cleanedRouteId);
    }
    operatingShippingRouteIds_.push_back(std::move(cleanedRouteId));
}

} // namespace logistics