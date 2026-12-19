#pragma once

#include "DateTime.h"
#include "DemDetStatus.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <string_view>

namespace logistics {

// Value Object: DemDetAlertItem (Tác giả: Lâm Thanh Trúc)
// Invariants (D3 P1, P2, P3 — YC4 C4–C7, EC5–EC7):
// - 6 trường định danh (shipmentId, bookingId, customerId, containerId,
//   shippingLineId, routeId) sau khi loại khoảng trắng đầu/cuối đều khác rỗng.
// - Mốc arrivedAt hợp lệ; demFreeDeadline >= arrivedAt và detFreeDeadline >= arrivedAt.
// - Thông số DEM và DET lưu tách biệt và nhất quán theo từng loại:
//   + Nếu Overdue: overdueDays >= 1 và remainingDays == 0.
//   + Nếu ExpiringSoon hoặc Safe: overdueDays == 0 và remainingDays >= 0.
// - Chỉ đại diện cho Lô hàng thuộc diện cảnh báo: ít nhất một trong hai loại DEM hoặc DET
//   phải ở mức Overdue hoặc ExpiringSoon (không được phép cả hai đều Safe).
// - getAlertGroup() trả về Overdue nếu ít nhất một loại Overdue, ngược lại ExpiringSoon.
// - hasHigherPriorityThan() bảo đảm thứ tự yếu nghiêm ngặt (strict weak ordering):
//   nhóm Overdue trước (maxOverdueDays giảm dần), nhóm ExpiringSoon sau
//   (minRemainingDays của loại đang cảnh báo tăng dần), khóa phụ ổn định theo shipmentId tăng dần.
// - Bất biến theo giá trị (không setter), tuân thủ Rule of Zero thuần và không gắn const
//   trên thành viên private để std::sort() hoạt động an toàn.
class DemDetAlertItem {
public:
    explicit DemDetAlertItem(std::string shipmentId,
                             std::string bookingId,
                             std::string customerId,
                             std::string containerId,
                             std::string shippingLineId,
                             std::string routeId,
                             DateTime arrivedAt,
                             DateTime demFreeDeadline,
                             DemDetStatus demStatus,
                             int demRemainingDays,
                             int demOverdueDays,
                             DateTime detFreeDeadline,
                             DemDetStatus detStatus,
                             int detRemainingDays,
                             int detOverdueDays)
        : shipmentId_(trimAndRequireNonBlank(shipmentId, "shipmentId")),
          bookingId_(trimAndRequireNonBlank(bookingId, "bookingId")),
          customerId_(trimAndRequireNonBlank(customerId, "customerId")),
          containerId_(trimAndRequireNonBlank(containerId, "containerId")),
          shippingLineId_(trimAndRequireNonBlank(shippingLineId, "shippingLineId")),
          routeId_(trimAndRequireNonBlank(routeId, "routeId")),
          arrivedAt_(arrivedAt),
          demFreeDeadline_(demFreeDeadline),
          demStatus_(demStatus),
          demRemainingDays_(demRemainingDays),
          demOverdueDays_(demOverdueDays),
          detFreeDeadline_(detFreeDeadline),
          detStatus_(detStatus),
          detRemainingDays_(detRemainingDays),
          detOverdueDays_(detOverdueDays) {
        if (demFreeDeadline_ < arrivedAt_) {
            throw std::invalid_argument("DemDetAlertItem demFreeDeadline cannot precede arrivedAt");
        }
        if (detFreeDeadline_ < arrivedAt_) {
            throw std::invalid_argument("DemDetAlertItem detFreeDeadline cannot precede arrivedAt");
        }
        validateFeeTypeState("DEM", demStatus_, demRemainingDays_, demOverdueDays_);
        validateFeeTypeState("DET", detStatus_, detRemainingDays_, detOverdueDays_);

        if (demStatus_ == DemDetStatus::Safe && detStatus_ == DemDetStatus::Safe) {
            throw std::invalid_argument("DemDetAlertItem requires at least DEM or DET to be in alert state");
        }
    }

    const std::string& shipmentId() const noexcept { return shipmentId_; }
    const std::string& bookingId() const noexcept { return bookingId_; }
    const std::string& customerId() const noexcept { return customerId_; }
    const std::string& containerId() const noexcept { return containerId_; }
    const std::string& shippingLineId() const noexcept { return shippingLineId_; }
    const std::string& routeId() const noexcept { return routeId_; }
    const DateTime& arrivedAt() const noexcept { return arrivedAt_; }

    const DateTime& demFreeDeadline() const noexcept { return demFreeDeadline_; }
    DemDetStatus demStatus() const noexcept { return demStatus_; }
    int demRemainingDays() const noexcept { return demRemainingDays_; }
    int demOverdueDays() const noexcept { return demOverdueDays_; }

    const DateTime& detFreeDeadline() const noexcept { return detFreeDeadline_; }
    DemDetStatus detStatus() const noexcept { return detStatus_; }
    int detRemainingDays() const noexcept { return detRemainingDays_; }
    int detOverdueDays() const noexcept { return detOverdueDays_; }

    // Nhóm cảnh báo cấp Lô hàng theo YC4 C6:
    // - Nếu có ít nhất một loại Overdue -> Overdue.
    // - Ngược lại (chưa loại nào Overdue và ít nhất một loại ExpiringSoon) -> ExpiringSoon.
    DemDetStatus getAlertGroup() const noexcept {
        if (demStatus_ == DemDetStatus::Overdue || detStatus_ == DemDetStatus::Overdue) {
            return DemDetStatus::Overdue;
        }
        return DemDetStatus::ExpiringSoon;
    }

    // Số ngày quá hạn lớn nhất giữa DEM và DET (dùng xếp hạng nhóm Overdue).
    int maxOverdueDays() const noexcept {
        return std::max(demOverdueDays_, detOverdueDays_);
    }

    // Số ngày miễn phí còn lại nhỏ nhất trong các loại thuộc diện Sắp hết hạn
    // (nếu đang ở nhóm Overdue trả về 0).
    int minRemainingDays() const noexcept {
        if (getAlertGroup() == DemDetStatus::Overdue) {
            return 0;
        }
        if (demStatus_ == DemDetStatus::ExpiringSoon && detStatus_ == DemDetStatus::ExpiringSoon) {
            return std::min(demRemainingDays_, detRemainingDays_);
        }
        if (demStatus_ == DemDetStatus::ExpiringSoon) {
            return demRemainingDays_;
        }
        return detRemainingDays_;
    }

    // Quy tắc so sánh ưu tiên hiển thị theo YC4 C7 và D3 P1:
    // 1. Nhóm Overdue đứng trước nhóm ExpiringSoon.
    // 2. Trong nhóm Overdue: maxOverdueDays giảm dần.
    // 3. Trong nhóm ExpiringSoon: minRemainingDays tăng dần.
    // 4. Khi bằng nhau: khóa phụ ổn định theo shipmentId tăng dần (đảm bảo strict weak ordering).
    bool hasHigherPriorityThan(const DemDetAlertItem& other) const noexcept {
        const DemDetStatus myGroup = getAlertGroup();
        const DemDetStatus otherGroup = other.getAlertGroup();
        if (myGroup != otherGroup) {
            return myGroup == DemDetStatus::Overdue;
        }
        if (myGroup == DemDetStatus::Overdue) {
            const int myMaxOverdue = maxOverdueDays();
            const int otherMaxOverdue = other.maxOverdueDays();
            if (myMaxOverdue != otherMaxOverdue) {
                return myMaxOverdue > otherMaxOverdue;
            }
        } else {
            const int myMinRemaining = minRemainingDays();
            const int otherMinRemaining = other.minRemainingDays();
            if (myMinRemaining != otherMinRemaining) {
                return myMinRemaining < otherMinRemaining;
            }
        }
        return shipmentId_ < other.shipmentId_;
    }

    bool operator==(const DemDetAlertItem& other) const noexcept {
        return shipmentId_ == other.shipmentId_
            && bookingId_ == other.bookingId_
            && customerId_ == other.customerId_
            && containerId_ == other.containerId_
            && shippingLineId_ == other.shippingLineId_
            && routeId_ == other.routeId_
            && arrivedAt_ == other.arrivedAt_
            && demFreeDeadline_ == other.demFreeDeadline_
            && demStatus_ == other.demStatus_
            && demRemainingDays_ == other.demRemainingDays_
            && demOverdueDays_ == other.demOverdueDays_
            && detFreeDeadline_ == other.detFreeDeadline_
            && detStatus_ == other.detStatus_
            && detRemainingDays_ == other.detRemainingDays_
            && detOverdueDays_ == other.detOverdueDays_;
    }

    bool operator!=(const DemDetAlertItem& other) const noexcept {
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

    DateTime demFreeDeadline_;
    DemDetStatus demStatus_;
    int demRemainingDays_;
    int demOverdueDays_;

    DateTime detFreeDeadline_;
    DemDetStatus detStatus_;
    int detRemainingDays_;
    int detOverdueDays_;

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
            throw std::invalid_argument(std::string("DemDetAlertItem ") + fieldName + " must not be blank");
        }
        return std::string(input.substr(begin, end - begin));
    }

    static void validateFeeTypeState(const char* feeLabel,
                                     DemDetStatus status,
                                     int remainingDays,
                                     int overdueDays) {
        if (!isValidDemDetStatus(status)) {
            throw std::invalid_argument(std::string("DemDetAlertItem invalid ") + feeLabel + " status");
        }
        if (status == DemDetStatus::Overdue) {
            if (overdueDays < 1 || remainingDays != 0) {
                throw std::invalid_argument(
                    std::string("DemDetAlertItem Overdue ") + feeLabel +
                    " requires overdueDays >= 1 and remainingDays == 0");
            }
        } else {
            if (overdueDays != 0 || remainingDays < 0) {
                throw std::invalid_argument(
                    std::string("DemDetAlertItem non-Overdue ") + feeLabel +
                    " requires overdueDays == 0 and remainingDays >= 0");
            }
        }
    }
};

} // namespace logistics