#pragma once

#include "domain/audit/AuditLog.h"
#include "domain/customer/Customer.h"
#include "domain/interfaces/IDataRepository.h"

#include <optional>
#include <string>
#include <vector>

namespace logistics {

// Tập trạng thái kết quả của các thao tác hồ sơ khách hàng (C1-1..C1-6, C1-25, C1-26, EC1-1..EC1-4, EC1-19, EC-17).
enum class CustomerProfileStatus {
    Succeeded,
    Unauthorized,
    InvalidInput,
    DuplicateCustomerId,
    CustomerNotFound,
    PersistenceFailed,
    AuditLogFailed
};

// Value Object: CustomerProfileResult
// Invariants:
// - Constructor private; chỉ khởi tạo qua static factory methods.
// - succeeded() chỉ trả về true khi status_ == CustomerProfileStatus::Succeeded.
// - Không bao giờ báo thành công nếu ghi AuditLog thất bại (EC-17 -> AuditLogFailed).
// - Bất biến hoàn toàn sau khi khởi tạo; không lộ setter.
class CustomerProfileResult {
public:
    static CustomerProfileResult success(Customer customer,
                                         bool auditLogged,
                                         std::string message);

    static CustomerProfileResult failure(CustomerProfileStatus status,
                                         bool auditLogged,
                                         std::optional<Customer> customer,
                                         std::string message);

    bool succeeded() const noexcept;
    CustomerProfileStatus status() const noexcept;
    bool auditLogged() const noexcept;
    const std::optional<Customer>& customer() const noexcept;
    const std::string& message() const noexcept;

private:
    CustomerProfileResult(CustomerProfileStatus status,
                          bool auditLogged,
                          std::optional<Customer> customer,
                          std::string message);

    CustomerProfileStatus status_;
    bool auditLogged_;
    std::optional<Customer> customer_;
    std::string message_;
};

// Value Object: CustomerListResult
// Đóng gói kết quả tra cứu danh sách hồ sơ khách hàng theo giá trị (không lộ con trỏ nội bộ).
class CustomerListResult {
public:
    static CustomerListResult success(std::vector<Customer> customers,
                                      std::string message);

    static CustomerListResult failure(CustomerProfileStatus status,
                                      std::string message);

    bool succeeded() const noexcept;
    CustomerProfileStatus status() const noexcept;
    const std::vector<Customer>& customers() const noexcept;
    const std::string& message() const noexcept;

private:
    CustomerListResult(CustomerProfileStatus status,
                       std::vector<Customer> customers,
                       std::string message);

    CustomerProfileStatus status_;
    std::vector<Customer> customers_;
    std::string message_;
};

// Service: CustomerProfileService (Domain Core — D2/D3 mục 10)
// Invariants:
// - Phụ thuộc quan sát (không sở hữu): IDataRepository& và AuditLog&.
// - Cấm Copy/Move (= delete) để duy trì tham chiếu dịch vụ ổn định.
// - Phân quyền: chỉ NVDH được createCustomer và updateCustomer; NVDH và NVCT được findCustomer / listCustomers (C1-25, EC1-19).
// - Bảo đảm customerId duy nhất (EC1-1), không cho phép đổi customerId (EC1-4), không cung cấp thao tác xóa (C1-6).
// - Mọi thao tác ghi bọc trong một giao dịch nguyên tử (TransactionScope); lỗi thì rollback().
// - Ghi AuditLog cho mọi thao tác thành công và bị từ chối; không báo thành công nếu ghi AuditLog thất bại (C1-26, EC-17).
class CustomerProfileService {
public:
    CustomerProfileService(IDataRepository& repository, AuditLog& auditLog) noexcept;

    CustomerProfileService(const CustomerProfileService&) = delete;
    CustomerProfileService& operator=(const CustomerProfileService&) = delete;
    CustomerProfileService(CustomerProfileService&&) = delete;
    CustomerProfileService& operator=(CustomerProfileService&&) = delete;

    // Tạo mới hồ sơ khách hàng (chỉ NVDH, đảm bảo customerId duy nhất, tái sử dụng validation của Customer).
    CustomerProfileResult createCustomer(
        const std::string& rawRoleCode,
        const std::string& customerId,
        const std::string& fullName,
        const std::string& phoneNumber,
        const std::string& correlationId = "CREATE_CUSTOMER");

    // Cập nhật hồ sơ khách hàng theo customerId cố định (chỉ NVDH, nguyên tử: 1 trường sai từ chối cả thao tác).
    // Nếu requestedNewCustomerId được truyền và khác customerId hiện tại -> từ chối chủ động,
    // giữ nguyên dữ liệu cũ và ghi AuditLog với before == after (EC1-4, C-46).
    CustomerProfileResult updateCustomer(
        const std::string& rawRoleCode,
        const std::string& customerId,
        const std::optional<std::string>& newFullName,
        const std::optional<std::string>& newPhoneNumber,
        const std::string& correlationId = "UPDATE_CUSTOMER",
        const std::optional<std::string>& requestedNewCustomerId = std::nullopt);

    // Tra cứu hồ sơ khách hàng theo mã (NVDH và NVCT; trả bản sao giá trị).
    CustomerProfileResult findCustomer(
        const std::string& rawRoleCode,
        const std::string& customerId,
        const std::string& correlationId = "FIND_CUSTOMER") const;

    // Liệt kê toàn bộ hồ sơ khách hàng đã sắp xếp theo customerId (NVDH và NVCT).
    CustomerListResult listCustomers(
        const std::string& rawRoleCode,
        const std::string& correlationId = "LIST_CUSTOMERS") const;

private:
    IDataRepository& repository_;
    AuditLog& auditLog_;
};

} // namespace logistics
