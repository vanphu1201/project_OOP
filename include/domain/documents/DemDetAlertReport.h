#pragma once

#include "DateTime.h"
#include "DemDetAlertItem.h"
#include "DemDetStatus.h"
#include "MissingTariffAlertItem.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace logistics {

// Value Object: DemDetAlertReport (Tác giả: Lâm Thanh Trúc)
// Invariants (D3 P1, P3 — YC4 C6, C7, EC1, EC4, EC9):
// - Đóng gói đầy đủ theo giá trị: thời điểm quét (scannedAt), ngưỡng N áp dụng
//   (warningThresholdDays), trạng thái xử lý (thành công / bị từ chối), bộ chỉ số
//   thống kê (totalArrivedShipments, overdueCount, expiringSoonCount), danh sách
//   DemDetAlertItem, danh sách MissingTariffAlertItem và thông báo phản hồi (message).
// - Nhánh thành công (createSuccess):
//   + warningThresholdDays >= 1.
//   + Danh sách alertItems tự động sắp xếp bằng DemDetAlertItem::hasHigherPriorityThan().
//   + overdueCount và expiringSoonCount tự động đếm khớp trực tiếp từ alertItems.
//   + totalArrivedShipments >= alertItems.size() + missingTariffItems.size().
//   + Khi alertItems rỗng, bắt buộc có thông báo phản hồi rõ ràng (YC4 EC1).
// - Nhánh bị từ chối (createRejected):
//   + Bắt buộc có lý do từ chối khác rỗng (YC4 EC9).
//   + Hai danh sách rỗng, các bộ đếm và warningThresholdDays đều bằng 0.
// - Bất biến hoàn toàn sau khởi tạo (constructor ẩn, không setter, getter chỉ đọc const);
//   tuân thủ Rule of Zero thuần.
class DemDetAlertReport {
public:
    static DemDetAlertReport createSuccess(DateTime scannedAt,
                                           int warningThresholdDays,
                                           int totalArrivedShipments,
                                           std::vector<DemDetAlertItem> alertItems,
                                           std::vector<MissingTariffAlertItem> missingTariffItems,
                                           std::string message = "") {
        if (warningThresholdDays < 1) {
            throw std::invalid_argument("DemDetAlertReport warningThresholdDays must be >= 1");
        }
        if (totalArrivedShipments < 0) {
            throw std::invalid_argument("DemDetAlertReport totalArrivedShipments must be >= 0");
        }
        const std::size_t arrivedCount = static_cast<std::size_t>(totalArrivedShipments);
        if (alertItems.size() > arrivedCount ||
            missingTariffItems.size() > arrivedCount - alertItems.size()) {
            throw std::invalid_argument(
                "DemDetAlertReport totalArrivedShipments cannot be smaller than alertItems + missingTariffItems");
        }

        std::string normalizedMessage = trim(message);
        if (alertItems.empty() && normalizedMessage.empty()) {
            throw std::invalid_argument(
                "DemDetAlertReport requires a non-empty message when alertItems is empty");
        }

        std::sort(alertItems.begin(),
                  alertItems.end(),
                  [](const DemDetAlertItem& lhs, const DemDetAlertItem& rhs) {
                      return lhs.hasHigherPriorityThan(rhs);
                  });

        int overdueCount = 0;
        int expiringSoonCount = 0;
        for (const auto& item : alertItems) {
            if (item.getAlertGroup() == DemDetStatus::Overdue) {
                ++overdueCount;
            } else {
                ++expiringSoonCount;
            }
        }

        return DemDetAlertReport(scannedAt,
                                 warningThresholdDays,
                                 true,
                                 totalArrivedShipments,
                                 overdueCount,
                                 expiringSoonCount,
                                 std::move(alertItems),
                                 std::move(missingTariffItems),
                                 std::move(normalizedMessage));
    }

    static DemDetAlertReport createRejected(DateTime scannedAt,
                                            std::string rejectionReason) {
        std::string normalizedReason = trim(rejectionReason);
        if (normalizedReason.empty()) {
            throw std::invalid_argument(
                "DemDetAlertReport rejectionReason must not be blank");
        }
        return DemDetAlertReport(scannedAt,
                                 0,
                                 false,
                                 0,
                                 0,
                                 0,
                                 {},
                                 {},
                                 std::move(normalizedReason));
    }

    const DateTime& scannedAt() const noexcept { return scannedAt_; }
    int warningThresholdDays() const noexcept { return warningThresholdDays_; }
    bool isSuccess() const noexcept { return succeeded_; }
    bool isRejected() const noexcept { return !succeeded_; }
    int totalArrivedShipments() const noexcept { return totalArrivedShipments_; }
    int overdueCount() const noexcept { return overdueCount_; }
    int expiringSoonCount() const noexcept { return expiringSoonCount_; }
    const std::vector<DemDetAlertItem>& alertItems() const noexcept { return alertItems_; }
    const std::vector<MissingTariffAlertItem>& missingTariffItems() const noexcept { return missingTariffItems_; }
    const std::string& message() const noexcept { return message_; }

    bool operator==(const DemDetAlertReport& other) const noexcept {
        return scannedAt_ == other.scannedAt_
            && warningThresholdDays_ == other.warningThresholdDays_
            && succeeded_ == other.succeeded_
            && totalArrivedShipments_ == other.totalArrivedShipments_
            && overdueCount_ == other.overdueCount_
            && expiringSoonCount_ == other.expiringSoonCount_
            && alertItems_ == other.alertItems_
            && missingTariffItems_ == other.missingTariffItems_
            && message_ == other.message_;
    }

    bool operator!=(const DemDetAlertReport& other) const noexcept {
        return !(*this == other);
    }

private:
    DateTime scannedAt_;
    int warningThresholdDays_;
    bool succeeded_;
    int totalArrivedShipments_;
    int overdueCount_;
    int expiringSoonCount_;
    std::vector<DemDetAlertItem> alertItems_;
    std::vector<MissingTariffAlertItem> missingTariffItems_;
    std::string message_;

    explicit DemDetAlertReport(DateTime scannedAt,
                               int warningThresholdDays,
                               bool succeeded,
                               int totalArrivedShipments,
                               int overdueCount,
                               int expiringSoonCount,
                               std::vector<DemDetAlertItem> alertItems,
                               std::vector<MissingTariffAlertItem> missingTariffItems,
                               std::string message)
        : scannedAt_(scannedAt),
          warningThresholdDays_(warningThresholdDays),
          succeeded_(succeeded),
          totalArrivedShipments_(totalArrivedShipments),
          overdueCount_(overdueCount),
          expiringSoonCount_(expiringSoonCount),
          alertItems_(std::move(alertItems)),
          missingTariffItems_(std::move(missingTariffItems)),
          message_(std::move(message)) {}

    static bool isAsciiSpace(char ch) noexcept {
        return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f' || ch == '\v';
    }

    static std::string trim(std::string_view input) {
        std::size_t begin = 0;
        while (begin < input.size() && isAsciiSpace(input[begin])) {
            ++begin;
        }
        std::size_t end = input.size();
        while (end > begin && isAsciiSpace(input[end - 1])) {
            --end;
        }
        return std::string(input.substr(begin, end - begin));
    }
};

} // namespace logistics