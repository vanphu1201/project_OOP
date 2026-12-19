#pragma once

#include <optional>
#include <string_view>

namespace logistics {

// Tập đóng đúng 4 trạng thái hoạt động khách hàng (C1-12, C1-13),
// tách biệt hoàn toàn với trạng thái vận hành của Shipment.
// Invariants:
// - Chỉ gồm đúng 4 hằng hợp lệ.
// - Đúng 2 trạng thái kết thúc là Completed và Cancelled.
enum class CustomerOperationStatus {
    InProgress,
    Completed,
    CancelledPendingDebitNote,
    Cancelled
};

// Kiểm tra giá trị enum thuộc tập đóng 4 trạng thái hợp lệ.
constexpr bool isValidCustomerOperationStatus(CustomerOperationStatus status) noexcept {
    switch (status) {
        case CustomerOperationStatus::InProgress:
        case CustomerOperationStatus::Completed:
        case CustomerOperationStatus::CancelledPendingDebitNote:
        case CustomerOperationStatus::Cancelled:
            return true;
    }
    return false;
}

// Kiểm tra trạng thái kết thúc (đúng 2 trạng thái: Completed, Cancelled).
constexpr bool isTerminalCustomerOperationStatus(CustomerOperationStatus status) noexcept {
    return status == CustomerOperationStatus::Completed ||
           status == CustomerOperationStatus::Cancelled;
}

// Chuyển trạng thái sang tên chuẩn hóa (rỗng nếu giá trị không hợp lệ).
constexpr std::string_view toString(CustomerOperationStatus status) noexcept {
    switch (status) {
        case CustomerOperationStatus::InProgress:
            return "InProgress";
        case CustomerOperationStatus::Completed:
            return "Completed";
        case CustomerOperationStatus::CancelledPendingDebitNote:
            return "CancelledPendingDebitNote";
        case CustomerOperationStatus::Cancelled:
            return "Cancelled";
    }
    return "";
}

// Phân tích và xác thực chuỗi bộ lọc trạng thái (EC1-13).
// Từ chối mọi giá trị ngoài đúng 4 hằng hợp lệ bằng cách trả về std::nullopt.
constexpr std::optional<CustomerOperationStatus> parseCustomerOperationStatus(
    std::string_view value) noexcept {
    if (value == "InProgress") {
        return CustomerOperationStatus::InProgress;
    }
    if (value == "Completed") {
        return CustomerOperationStatus::Completed;
    }
    if (value == "CancelledPendingDebitNote") {
        return CustomerOperationStatus::CancelledPendingDebitNote;
    }
    if (value == "Cancelled") {
        return CustomerOperationStatus::Cancelled;
    }
    return std::nullopt;
}

} // namespace logistics
