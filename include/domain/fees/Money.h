#pragma once
#include <cstdint>

namespace logistics {
// Giá trị nguyên không âm; phép toán không thay đổi toán hạng.
class Money {
public:
    explicit Money(std::int64_t value = 0);
    std::int64_t getValue() const noexcept;
    Money operator+(Money other) const;
    Money operator-(Money other) const;
    Money operator*(std::int64_t factor) const;
    bool operator==(Money other) const noexcept;
    bool operator!=(Money other) const noexcept;
    bool operator<(Money other) const noexcept;
    bool operator<=(Money other) const noexcept;
    bool operator>(Money other) const noexcept;
    bool operator>=(Money other) const noexcept;
private:
    std::int64_t value_;
};
}
