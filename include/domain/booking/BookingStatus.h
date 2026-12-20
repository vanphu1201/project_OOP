#pragma once

#include <optional>
#include <string_view>

namespace logistics {

// Tập trạng thái của Booking (C-08, EC-4): chỉ chuyển một chiều Issued -> Cancelled.
enum class BookingStatus {
    Issued,
    Cancelled
};

constexpr bool isValidBookingStatus(BookingStatus status) noexcept {
    switch (status) {
        case BookingStatus::Issued:
        case BookingStatus::Cancelled:
            return true;
    }
    return false;
}

constexpr std::string_view toString(BookingStatus status) noexcept {
    switch (status) {
        case BookingStatus::Issued:
            return "Issued";
        case BookingStatus::Cancelled:
            return "Cancelled";
    }
    return "";
}

// Phân tích chuỗi chuẩn hóa sang BookingStatus (khớp chính xác, không tự trim, phân biệt hoa thường).
constexpr std::optional<BookingStatus> parseBookingStatus(std::string_view value) noexcept {
    if (value == "Issued") {
        return BookingStatus::Issued;
    }
    if (value == "Cancelled") {
        return BookingStatus::Cancelled;
    }
    return std::nullopt;
}

} // namespace logistics
