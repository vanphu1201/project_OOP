#include "domain/documents/AdjustmentNote.h"

#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace logistics {

namespace {

bool isAsciiSpace(char ch) noexcept {
    return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f' || ch == '\v';
}

std::string trimAndRequireNonBlank(std::string_view input, const char* fieldName) {
    std::size_t begin = 0;
    while (begin < input.size() && isAsciiSpace(input[begin])) {
        ++begin;
    }
    std::size_t end = input.size();
    while (end > begin && isAsciiSpace(input[end - 1])) {
        --end;
    }
    if (begin == end) {
        throw std::invalid_argument(std::string("AdjustmentNote ") + fieldName + " must not be blank");
    }
    return std::string(input.substr(begin, end - begin));
}

} // namespace

AdjustmentNote::AdjustmentNote(std::string adjustmentId,
                               std::string debitNoteId,
                               std::string feeItemId,
                               std::int64_t adjustmentAmount,
                               Money originalFeeAmount,
                               std::string reason,
                               DateTime createdAt)
    : adjustmentId_(trimAndRequireNonBlank(adjustmentId, "adjustmentId")),
      debitNoteId_(trimAndRequireNonBlank(debitNoteId, "debitNoteId")),
      feeItemId_(trimAndRequireNonBlank(feeItemId, "feeItemId")),
      adjustmentAmount_(adjustmentAmount),
      reason_(trimAndRequireNonBlank(reason, "reason")),
      createdAt_(createdAt) {
    if (adjustmentAmount_ == 0) {
        throw std::invalid_argument("AdjustmentNote adjustmentAmount must be non-zero");
    }
    const std::int64_t originalValue = originalFeeAmount.getValue();
    if (adjustmentAmount_ < 0) {
        if (adjustmentAmount_ < -originalValue) {
            throw std::invalid_argument(
                "AdjustmentNote negative adjustment exceeds original fee item amount");
        }
    } else if (adjustmentAmount_ > std::numeric_limits<std::int64_t>::max() - originalValue) {
        throw std::overflow_error(
            "AdjustmentNote positive adjustment overflows Money range");
    }
}

const std::string& AdjustmentNote::adjustmentId() const noexcept {
    return adjustmentId_;
}

const std::string& AdjustmentNote::debitNoteId() const noexcept {
    return debitNoteId_;
}

const std::string& AdjustmentNote::feeItemId() const noexcept {
    return feeItemId_;
}

std::int64_t AdjustmentNote::adjustmentAmount() const noexcept {
    return adjustmentAmount_;
}

const std::string& AdjustmentNote::reason() const noexcept {
    return reason_;
}

const DateTime& AdjustmentNote::createdAt() const noexcept {
    return createdAt_;
}

bool AdjustmentNote::operator==(const AdjustmentNote& other) const noexcept {
    return adjustmentId_ == other.adjustmentId_;
}

bool AdjustmentNote::operator!=(const AdjustmentNote& other) const noexcept {
    return !(*this == other);
}

} // namespace logistics
