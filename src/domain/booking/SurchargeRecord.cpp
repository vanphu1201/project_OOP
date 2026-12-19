#include "domain/booking/SurchargeRecord.h"

#include "domain/common/StringUtils.h"

#include <stdexcept>

namespace logistics {

namespace {

SurchargeType validateSurchargeType(SurchargeType surchargeType) {
    if (!isValidSurchargeType(surchargeType)) {
        throw std::invalid_argument("SurchargeRecord surchargeType is not in the closed catalog.");
    }
    return surchargeType;
}

Money validatePositiveAmount(Money amount) {
    if (!(amount > Money(0))) {
        throw std::invalid_argument("SurchargeRecord amount must be greater than zero.");
    }
    return amount;
}

std::optional<std::string> normalizeDescription(const std::optional<std::string>& description) {
    if (!description.has_value()) {
        return std::nullopt;
    }
    return text::trimToOptional(*description);
}

} // namespace

SurchargeRecord::SurchargeRecord(SurchargeType surchargeType,
                                 Money amount,
                                 DateTime recordedAt,
                                 std::optional<std::string> description)
    : surchargeType_(validateSurchargeType(surchargeType)),
      amount_(validatePositiveAmount(amount)),
      recordedAt_(recordedAt),
      description_(normalizeDescription(description)) {}

SurchargeType SurchargeRecord::getSurchargeType() const noexcept {
    return surchargeType_;
}

const Money& SurchargeRecord::getAmount() const noexcept {
    return amount_;
}

const DateTime& SurchargeRecord::getRecordedAt() const noexcept {
    return recordedAt_;
}

const std::optional<std::string>& SurchargeRecord::getDescription() const noexcept {
    return description_;
}

bool SurchargeRecord::operator==(const SurchargeRecord& other) const noexcept {
    return surchargeType_ == other.surchargeType_ &&
           amount_ == other.amount_ &&
           recordedAt_ == other.recordedAt_ &&
           description_ == other.description_;
}

bool SurchargeRecord::operator!=(const SurchargeRecord& other) const noexcept {
    return !(*this == other);
}

} // namespace logistics
