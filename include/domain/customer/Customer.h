#pragma once

#include <optional>
#include <string>

namespace logistics {

// Entity: Customer
// Invariants:
// - customerId_ khác rỗng sau trim, không chứa khoảng trắng bên trong và bất biến sau khi tạo (C1-1, C1-2, C1-5).
// - fullName_ khác rỗng sau trim khoảng trắng ASCII đầu/cuối (C1-3).
// - phoneNumber_ gồm đúng 10 chữ số ASCII '0'-'9', KHÔNG tự trim (từ chối mọi khoảng trắng đầu/cuối/bên trong) (C1-4).
// - Không cung cấp setCustomerId() và không hỗ trợ thao tác xóa (C1-5, C1-6).
class Customer {
public:
    Customer(std::string customerId, std::string fullName, std::string phoneNumber);

    const std::string& getCustomerId() const noexcept;
    const std::string& getFullName() const noexcept;
    const std::string& getPhoneNumber() const noexcept;

    // Cập nhật thông tin hồ sơ khách hàng theo nguyên tắc nguyên tử (EC1-2, EC1-3, EC1-19):
    // - Phải có ít nhất một trường được cung cấp.
    // - Xác thực toàn bộ trường đầu vào trước khi ghi; nếu bất kỳ trường nào không hợp lệ,
    //   ném std::invalid_argument và giữ nguyên toàn bộ dữ liệu cũ.
    void updateProfile(const std::optional<std::string>& newFullName,
                       const std::optional<std::string>& newPhoneNumber);

    // So sánh định danh theo customerId_.
    bool operator==(const Customer& other) const noexcept;
    bool operator!=(const Customer& other) const noexcept;

private:
    std::string customerId_;
    std::string fullName_;
    std::string phoneNumber_;
};

} // namespace logistics
