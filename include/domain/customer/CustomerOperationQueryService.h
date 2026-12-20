#pragma once

#include "domain/audit/AuditLog.h"
#include "domain/customer/CustomerOperationQueryResult.h"
#include "domain/customer/CustomerOperationStatus.h"
#include "domain/interfaces/IDataRepository.h"

#include <optional>
#include <string>
#include <string_view>

namespace logistics {

// Service: CustomerOperationQueryService (Domain Core — D2/D3 mục 12)
// Invariants:
// - Chỉ đọc 100% đối với kho dữ liệu thông qua const IDataRepository& (cưỡng chế ở mức biên dịch);
//   không sở hữu Entity, không phụ thuộc I/O, đồng hồ hệ điều hành hay tầng Infrastructure.
// - Cấm Copy/Move (= delete) để duy trì tham chiếu dịch vụ ổn định.
// - Kiểm tra vai trò (NVDH / NVCT) và bộ lọc CustomerOperationStatus ngay đầu hàm;
//   khi vi phạm thì ghi AuditLog::recordFailure và trả Unauthorized / InvalidFilterStatus (C1-25, C1-26, EC1-13).
// - Phân biệt rõ CustomerNotFound và EmptyOperations (EC1-5, EC1-14).
// - Luôn đọc trực tiếp trạng thái Shipment mới nhất (kể cả sau khi Container đã thu hồi — EC1-12, EC1-17).
// - Đối chiếu nhất quán toàn bộ chuỗi Customer - Booking - Shipment - CustomerOperation - DebitNote;
//   nếu bản ghi đã lưu issuedDebitNoteId nhưng không tìm thấy DebitNote thì trả DataInconsistency (EC1-15, EC1-16)
//   và tuyệt đối không sửa/xóa dữ liệu gốc.
class CustomerOperationQueryService {
public:
    CustomerOperationQueryService(const IDataRepository& repository, AuditLog& auditLog) noexcept;

    CustomerOperationQueryService(const CustomerOperationQueryService&) = delete;
    CustomerOperationQueryService& operator=(const CustomerOperationQueryService&) = delete;
    CustomerOperationQueryService(CustomerOperationQueryService&&) = delete;
    CustomerOperationQueryService& operator=(CustomerOperationQueryService&&) = delete;

    // Tra cứu hoạt động khách hàng theo mã khách hàng với bộ lọc enum tùy chọn.
    CustomerOperationQueryResult queryByCustomerId(
        const std::string& rawRoleCode,
        const std::string& customerId,
        std::optional<CustomerOperationStatus> statusFilter = std::nullopt,
        const std::string& correlationId = "QUERY_CUSTOMER_OPERATIONS") const;

    // Tra cứu hoạt động khách hàng với chuỗi mã trạng thái bộ lọc thô (kiểm tra chặt theo EC1-13).
    CustomerOperationQueryResult queryByCustomerId(
        const std::string& rawRoleCode,
        const std::string& customerId,
        std::string_view rawStatusFilter,
        const std::string& correlationId = "QUERY_CUSTOMER_OPERATIONS") const;

private:
    CustomerOperationQueryResult executeVerifiedQuery(
        Role role,
        const std::string& customerId,
        std::optional<CustomerOperationStatus> statusFilter,
        const std::string& correlationId) const;

    const IDataRepository& repository_;
    AuditLog& auditLog_;
};

} // namespace logistics
