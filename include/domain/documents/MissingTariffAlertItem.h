#pragma once

#include "DateTime.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace logistics {

// Value Object: MissingTariffAlertItem (Tác giả: Lâm Thanh Trúc)
// Invariants (D3 P1, P3 — C-21A, YC4 EC4):
// - Toàn bộ 6 mã định danh (shipmentId, bookingId, customerId, containerId,
//   shippingLineId, routeId) sau khi loại khoảng trắng đầu/cuối đều khác rỗng.
// - Mốc thời gian Đã cập cảng (arrivedAt) là DateTime hợp lệ.
// - Thông tin mô tả phần dữ liệu biểu phí DEM/DET bị thiếu (missingTariffDetail)
//   khác rỗng và rõ nghĩa (thiếu DEM, thiếu DET hoặc thiếu cả hai).
// - Tách biệt hoàn toàn khỏi DemDetAlertItem (không gán giả ngày hết hạn hay số ngày quá hạn).
// - Bất biến theo giá trị sau khi khởi tạo (không setter, không giữ tham chiếu sống tới Entity).
// - Tuân thủ Rule of Zero thuần; so sánh bằng (==, !=) theo toàn bộ nội dung giá trị.
class MissingTariffAlertItem {
public:
    explicit MissingTariffAlertItem(std::string shipmentId,
                                    std::string bookingId,
                                    std::string customerId,
                                    std::string containerId,
                                    std::string shippingLineId,
                                    std::string routeId,
                                    DateTime arrivedAt,
                                    std::string missingTariffDetail)
        : shipmentId_(trimAndRequireNonBlank(shipmentId, "shipmentId")),
          bookingId_(trimAndRequireNonBlank(bookingId, "bookingId")),
          customerId_(trimAndRequireNonBlank(customerId, "customerId")),
          containerId_(trimAndRequireNonBlank(containerId, "containerId")),
          shippingLineId_(trimAndRequireNonBlank(shippingLineId, "shippingLineId")),
          routeId_(trimAndRequireNonBlank(routeId, "routeId")),
          arrivedAt_(arrivedAt),
          missingTariffDetail_(trimAndRequireNonBlank(missingTariffDetail, "missingTariffDetail")) {}

    const std::string& shipmentId() const noexcept { return shipmentId_; }
    const std::string& bookingId() const noexcept { return bookingId_; }
    const std::string& customerId() const noexcept { return customerId_; }
    const std::string& containerId() const noexcept { return containerId_; }
    const std::string& shippingLineId() const noexcept { return shippingLineId_; }
    const std::string& routeId() const noexcept { return routeId_; }
    const DateTime& arrivedAt() const noexcept { return arrivedAt_; }
    const std::string& missingTariffDetail() const noexcept { return missingTariffDetail_; }

    bool operator==(const MissingTariffAlertItem& other) const noexcept {
        return shipmentId_ == other.shipmentId_
            && bookingId_ == other.bookingId_
            && customerId_ == other.customerId_
            && containerId_ == other.containerId_
            && shippingLineId_ == other.shippingLineId_
            && routeId_ == other.routeId_
            && arrivedAt_ == other.arrivedAt_
            && missingTariffDetail_ == other.missingTariffDetail_;
    }

    bool operator!=(const MissingTariffAlertItem& other) const noexcept {
        return !(*this == other);
    }

private:
    std::string shipmentId_;
    std::string bookingId_;
    std::string customerId_;
    std::string containerId_;
    std::string shippingLineId_;
    std::string routeId_;
    DateTime arrivedAt_;
    std::string missingTariffDetail_;

    static bool isAsciiSpace(char ch) noexcept {
        return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f' || ch == '\v';
    }

    static std::string trimAndRequireNonBlank(std::string_view input, const char* fieldName) {
        std::size_t begin = 0;
        while (begin < input.size() && isAsciiSpace(input[begin])) {
            ++begin;
        }
        std::size_t end = input.size();
        while (end > begin && isAsciiSpace(input[end - 1])) {
            --end;
        }
        if (begin == end) {
            throw std::invalid_argument(std::string("MissingTariffAlertItem ") + fieldName + " must not be blank");
        }
        return std::string(input.substr(begin, end - begin));
    }
};

} // namespace logistics