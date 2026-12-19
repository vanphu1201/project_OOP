#pragma once

#include "domain/common/DateTime.h"
#include "domain/fees/Money.h"

#include <cstdint>
#include <string>

namespace logistics {

class AdjustmentNote {
public:
    explicit AdjustmentNote(std::string adjustmentId,
                            std::string debitNoteId,
                            std::string feeItemId,
                            std::int64_t adjustmentAmount,
                            Money originalFeeAmount,
                            std::string reason,
                            DateTime createdAt);

    const std::string& adjustmentId() const noexcept;
    const std::string& debitNoteId() const noexcept;
    const std::string& feeItemId() const noexcept;
    std::int64_t adjustmentAmount() const noexcept;
    const std::string& reason() const noexcept;
    const DateTime& createdAt() const noexcept;

    bool operator==(const AdjustmentNote& other) const noexcept;
    bool operator!=(const AdjustmentNote& other) const noexcept;

private:
    std::string adjustmentId_;
    std::string debitNoteId_;
    std::string feeItemId_;
    std::int64_t adjustmentAmount_;
    std::string reason_;
    DateTime createdAt_;
};

} // namespace logistics
