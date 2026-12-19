#pragma once

#include "domain/customer/Customer.h"
#include "domain/customer/CustomerOperationQueryStatus.h"
#include "domain/customer/CustomerOperationView.h"

#include <optional>
#include <string>
#include <vector>

namespace logistics {

// Value Object: CustomerOperationQueryResult
// Invariants (C1-22, C1-24, C1-25, EC1-5, EC1-13..EC1-19):
// - Constructor private; chỉ khởi tạo qua đúng 6 static factory methods tương ứng 6 nhánh:
//   + found: có customerProfile_, operations_ không rỗng, message_ rỗng.
//   + emptyOperations: có customerProfile_, operations_ rỗng, message_ khác rỗng sau trim
//     (phân biệt rõ với customerNotFound).
//   + customerNotFound / invalidFilterStatus / dataInconsistency / unauthorized:
//     customerProfile_ rỗng, operations_ rỗng, message_ (lý do) khác rỗng sau trim.
// - Bất biến hoàn toàn sau khi khởi tạo; không lộ setter hay tham chiếu ghi.
class CustomerOperationQueryResult {
public:
    static CustomerOperationQueryResult found(Customer customerProfile,
                                              std::vector<CustomerOperationView> operations);
    static CustomerOperationQueryResult emptyOperations(Customer customerProfile,
                                                        std::string message);
    static CustomerOperationQueryResult customerNotFound(std::string reason);
    static CustomerOperationQueryResult invalidFilterStatus(std::string reason);
    static CustomerOperationQueryResult dataInconsistency(std::string reason);
    static CustomerOperationQueryResult unauthorized(std::string reason);

    CustomerOperationQueryStatus getStatus() const noexcept;
    const std::optional<Customer>& getCustomerProfile() const noexcept;
    const std::vector<CustomerOperationView>& getOperations() const noexcept;
    const std::optional<std::string>& getMessage() const noexcept;

    // So sánh theo giá trị (so sánh đủ customerId, fullName, phoneNumber của customerProfile_).
    bool operator==(const CustomerOperationQueryResult& other) const noexcept;
    bool operator!=(const CustomerOperationQueryResult& other) const noexcept;

private:
    CustomerOperationQueryResult(CustomerOperationQueryStatus status,
                                 std::optional<Customer> customerProfile,
                                 std::vector<CustomerOperationView> operations,
                                 std::optional<std::string> message);

    CustomerOperationQueryStatus status_;
    std::optional<Customer> customerProfile_;
    std::vector<CustomerOperationView> operations_;
    std::optional<std::string> message_;
};

} // namespace logistics
