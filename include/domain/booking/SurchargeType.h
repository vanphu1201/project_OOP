#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

namespace logistics {

// Danh mục ĐÓNG các loại phụ phí phát sinh cố định do NVDH ghi nhận trên Shipment (C-24, YC5).
// Ánh xạ 1-1 với Tariff::surchargeRates.
// KHÔNG chứa chi phí DEM/DET (do DemDetFeeCalculator tính), phí hủy Booking hay mục tự do Other.
enum class SurchargeType {
    THC,
    SealFee,
    BillOfLadingFee
};

struct SurchargeTypeEntry {
    SurchargeType type;
    std::string_view code;
};

// Nguồn chân lý duy nhất (SSOT) cho danh mục SurchargeType.
inline constexpr std::array<SurchargeTypeEntry, 3> kSurchargeTypes{{
    {SurchargeType::THC, "THC"},
    {SurchargeType::SealFee, "SealFee"},
    {SurchargeType::BillOfLadingFee, "BillOfLadingFee"}
}};

// Kiểm tra giá trị enum thuộc danh mục đóng hợp lệ.
// Không dùng nhánh default để trình biên dịch cảnh báo nếu thiếu enumerator.
constexpr bool isValidSurchargeType(SurchargeType type) noexcept {
    switch (type) {
        case SurchargeType::THC:
        case SurchargeType::SealFee:
        case SurchargeType::BillOfLadingFee:
            return true;
    }
    return false;
}

// Chuyển loại phụ phí sang chuỗi chuẩn hóa (trả về chuỗi rỗng nếu giá trị ngoài dải).
// Không dùng nhánh default để trình biên dịch cảnh báo nếu thiếu enumerator.
constexpr std::string_view toString(SurchargeType type) noexcept {
    switch (type) {
        case SurchargeType::THC:
            return "THC";
        case SurchargeType::SealFee:
            return "SealFee";
        case SurchargeType::BillOfLadingFee:
            return "BillOfLadingFee";
    }
    return "";
}

// Phân tích chuỗi chuẩn hóa sang SurchargeType dựa trên kSurchargeTypes.
// Khớp chính xác chuỗi (không tự trim, phân biệt hoa thường); trả về std::nullopt nếu sai/rỗng/có khoảng trắng.
constexpr std::optional<SurchargeType> parseSurchargeType(std::string_view value) noexcept {
    for (const SurchargeTypeEntry& entry : kSurchargeTypes) {
        if (entry.code == value) {
            return entry.type;
        }
    }
    return std::nullopt;
}

namespace detail {

constexpr bool validateSurchargeTypeCatalog() noexcept {
    for (std::size_t i = 0; i < kSurchargeTypes.size(); ++i) {
        const SurchargeTypeEntry& current = kSurchargeTypes[i];
        if (!isValidSurchargeType(current.type)) {
            return false;
        }
        if (current.code.empty() || toString(current.type) != current.code) {
            return false;
        }
        const auto parsed = parseSurchargeType(current.code);
        if (!parsed.has_value() || *parsed != current.type) {
            return false;
        }
        for (std::size_t j = i + 1; j < kSurchargeTypes.size(); ++j) {
            if (current.type == kSurchargeTypes[j].type ||
                current.code == kSurchargeTypes[j].code) {
                return false;
            }
        }
    }
    return true;
}

} // namespace detail

static_assert(detail::validateSurchargeTypeCatalog(),
              "kSurchargeTypes must match isValidSurchargeType/toString with no duplicate enum or code");

} // namespace logistics
