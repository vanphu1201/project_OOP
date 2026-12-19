#pragma once

#include <string_view>

namespace logistics {

// Tập đóng 6 trạng thái kết quả tra cứu hoạt động khách hàng (C1-22, C1-24, C1-25).
enum class CustomerOperationQueryStatus {
    Found,
    EmptyOperations,
    CustomerNotFound,
    InvalidFilterStatus,
    DataInconsistency,
    Unauthorized
};

// Kiểm tra giá trị enum thuộc tập đóng 6 trạng thái hợp lệ.
constexpr bool isValidCustomerOperationQueryStatus(CustomerOperationQueryStatus status) noexcept {
    switch (status) {
        case CustomerOperationQueryStatus::Found:
        case CustomerOperationQueryStatus::EmptyOperations:
        case CustomerOperationQueryStatus::CustomerNotFound:
        case CustomerOperationQueryStatus::InvalidFilterStatus:
        case CustomerOperationQueryStatus::DataInconsistency:
        case CustomerOperationQueryStatus::Unauthorized:
            return true;
    }
    return false;
}

// Chuyển trạng thái kết quả tra cứu sang chuỗi chuẩn hóa (rỗng nếu ngoài dải).
constexpr std::string_view toString(CustomerOperationQueryStatus status) noexcept {
    switch (status) {
        case CustomerOperationQueryStatus::Found:
            return "Found";
        case CustomerOperationQueryStatus::EmptyOperations:
            return "EmptyOperations";
        case CustomerOperationQueryStatus::CustomerNotFound:
            return "CustomerNotFound";
        case CustomerOperationQueryStatus::InvalidFilterStatus:
            return "InvalidFilterStatus";
        case CustomerOperationQueryStatus::DataInconsistency:
            return "DataInconsistency";
        case CustomerOperationQueryStatus::Unauthorized:
            return "Unauthorized";
    }
    return "";
}

} // namespace logistics
