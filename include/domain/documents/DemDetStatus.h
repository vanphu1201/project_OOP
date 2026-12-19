#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace logistics {

// Value Object: DemDetStatus (Tác giả: Lâm Thanh Trúc)
// Invariants (D3 P1 — YC4 C4, C6, EC7):
// - Tập giá trị đóng gồm đúng 3 mức độ cảnh báo độc lập cho DEM và DET:
//   Safe (An toàn), ExpiringSoon (Sắp hết hạn), Overdue (Đã quá hạn).
// - Thứ tự mức độ ưu tiên cố định: Overdue > ExpiringSoon > Safe.
// - Kiểu liệt kê đóng (enum class), trivially copyable; mọi hàm ánh xạ ưu tiên và
//   chuỗi đều xử lý tường minh đúng 3 hằng số hợp lệ và từ chối an toàn giá trị ngoài phạm vi.
enum class DemDetStatus {
    Safe,
    ExpiringSoon,
    Overdue
};

// Kiểm tra giá trị DemDetStatus có nằm trong tập đóng 3 giá trị hợp lệ hay không.
inline bool isValidDemDetStatus(DemDetStatus status) noexcept {
    switch (status) {
        case DemDetStatus::Safe:
        case DemDetStatus::ExpiringSoon:
        case DemDetStatus::Overdue:
            return true;
    }
    return false;
}

// Ánh xạ sang trọng số ưu tiên cố định (Overdue = 2 > ExpiringSoon = 1 > Safe = 0).
// Ném std::invalid_argument nếu nhận giá trị ép kiểu ngoài tập đóng.
inline int demDetStatusPriority(DemDetStatus status) {
    switch (status) {
        case DemDetStatus::Safe:
            return 0;
        case DemDetStatus::ExpiringSoon:
            return 1;
        case DemDetStatus::Overdue:
            return 2;
    }
    throw std::invalid_argument("Invalid DemDetStatus enum value");
}

// So sánh mức độ nghiêm trọng giữa hai trạng thái (true nếu lhs nghiêm trọng hơn rhs).
inline bool hasHigherSeverity(DemDetStatus lhs, DemDetStatus rhs) {
    return demDetStatusPriority(lhs) > demDetStatusPriority(rhs);
}

// Chuyển sang mã chuỗi chuẩn ASCII phục vụ nhật ký, lưu trữ và kiểm thử.
inline std::string demDetStatusToString(DemDetStatus status) {
    switch (status) {
        case DemDetStatus::Safe:
            return "SAFE";
        case DemDetStatus::ExpiringSoon:
            return "EXPIRING_SOON";
        case DemDetStatus::Overdue:
            return "OVERDUE";
    }
    throw std::invalid_argument("Invalid DemDetStatus enum value");
}

// Chuyển sang nhãn hiển thị tiếng Việt chuẩn theo đặc tả D2 YC4.
inline std::string demDetStatusToDisplayLabel(DemDetStatus status) {
    switch (status) {
        case DemDetStatus::Safe:
            return "An toàn";
        case DemDetStatus::ExpiringSoon:
            return "Sắp hết hạn";
        case DemDetStatus::Overdue:
            return "Đã quá hạn";
    }
    throw std::invalid_argument("Invalid DemDetStatus enum value");
}

// Chuyển chuỗi mã chuẩn sang DemDetStatus; trả về std::nullopt nếu sai mã.
inline std::optional<DemDetStatus> parseDemDetStatus(std::string_view code) {
    if (code == "SAFE") {
        return DemDetStatus::Safe;
    }
    if (code == "EXPIRING_SOON") {
        return DemDetStatus::ExpiringSoon;
    }
    if (code == "OVERDUE") {
        return DemDetStatus::Overdue;
    }
    return std::nullopt;
}

} // namespace logistics