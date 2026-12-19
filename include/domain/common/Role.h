#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace logistics {

// Invariant (P1 — D2 C-41, C-44, EC3 YCTC5):
// - Hệ thống chỉ có đúng 2 mã vai trò nghiệp vụ cố định: NVDH và NVCT.
// - Mã vai trò đại diện cho nhóm người dùng, không phải định danh cá nhân.
// - parseRole() chỉ chấp nhận chính xác "NVDH" hoặc "NVCT" (phân biệt hoa/thường,
//   không chấp nhận khoảng trắng thừa). Mọi chuỗi sai trả về std::nullopt để
//   tầng Service từ chối an toàn và bảo toàn chuỗi thô khi ghi AuditLogEntry.
enum class Role {
    NVDH,
    NVCT
};

// Chuyển đổi Role hợp lệ sang chuỗi mã cố định theo D2 (C-41).
inline std::string roleToString(Role role) {
    switch (role) {
        case Role::NVDH:
            return "NVDH";
        case Role::NVCT:
            return "NVCT";
    }
    throw std::invalid_argument("Invalid Role enum value");
}

// Chuyển chuỗi mã vai trò sang Role; trả về std::nullopt nếu chuỗi không hợp lệ.
inline std::optional<Role> parseRole(std::string_view code) {
    if (code == "NVDH") {
        return Role::NVDH;
    }
    if (code == "NVCT") {
        return Role::NVCT;
    }
    return std::nullopt;
}

// Kiểm tra nhanh mã vai trò có hợp lệ hay không.
inline bool isValidRoleCode(std::string_view code) {
    return parseRole(code).has_value();
}

} // namespace logistics
