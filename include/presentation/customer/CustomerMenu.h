#pragma once

#include "domain/customer/CustomerOperationQueryService.h"
#include "domain/customer/CustomerProfileService.h"

#include <cstdint>
#include <iostream>
#include <string>

namespace logistics {

// Presentation: CustomerMenu (YCTC1 — Hồ sơ khách hàng & Tra cứu hoạt động khách hàng)
// Invariants (D3 mục 7 & C1-11):
// - Chỉ chịu trách nhiệm nhập/xuất (I/O) qua std::istream / std::ostream và điều phối hiển thị.
// - Không chứa quy tắc nghiệp vụ, không tự kiểm tra hay chặn quyền: luôn truyền nguyên rawRoleCode
//   xuống Service để Domain Core xử lý phân quyền và bảo toàn Audit Log (C1-25, C1-26).
// - Tuyệt đối không nhận hay gọi IDataRepository hoặc CustomerOperationService (C1-11).
// - Không cung cấp thao tác xóa khách hàng (C1-6) hay sửa customerId (C1-5).
// - Không sở hữu dịch vụ cộng tác; bên khởi tạo (main() hoặc test) phải bảo đảm các Service
//   sống lâu hơn CustomerMenu.
// - Vô hiệu hóa Copy/Move (= delete) để giữ ổn định tham chiếu dịch vụ.
class CustomerMenu {
public:
    CustomerMenu(CustomerProfileService& profileService,
                 CustomerOperationQueryService& operationQueryService) noexcept;

    CustomerMenu(const CustomerMenu&) = delete;
    CustomerMenu& operator=(const CustomerMenu&) = delete;
    CustomerMenu(CustomerMenu&&) = delete;
    CustomerMenu& operator=(CustomerMenu&&) = delete;

    // Vòng lặp menu tương tác cho quản lý hồ sơ và tra cứu hoạt động khách hàng.
    void run(const std::string& rawRoleCode,
             std::istream& input = std::cin,
             std::ostream& output = std::cout);

    // Các hàm hiển thị chỉ đọc để tái sử dụng từ MainMenu và kiểm thử đơn vị.
    void showCustomer(const Customer& customer, std::ostream& output) const;
    void showProfileResult(const CustomerProfileResult& result, std::ostream& output) const;
    void showCustomerListResult(const CustomerListResult& result, std::ostream& output) const;
    void showOperationQueryResult(const CustomerOperationQueryResult& result,
                                  std::ostream& output) const;

private:
    void handleCreateCustomer(const std::string& rawRoleCode,
                              std::istream& input,
                              std::ostream& output);
    void handleUpdateCustomer(const std::string& rawRoleCode,
                              std::istream& input,
                              std::ostream& output);
    void handleFindCustomer(const std::string& rawRoleCode,
                            std::istream& input,
                            std::ostream& output) const;
    void handleListCustomers(const std::string& rawRoleCode,
                             std::istream& input,
                             std::ostream& output) const;
    void handleQueryOperations(const std::string& rawRoleCode,
                               std::istream& input,
                               std::ostream& output) const;

    std::string nextDefaultCorrelationId(const char* prefix) const;

    CustomerProfileService& profileService_;
    CustomerOperationQueryService& operationQueryService_;
    mutable std::uint64_t correlationSequence_ = 0;
};

} // namespace logistics
