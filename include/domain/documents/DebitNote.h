#pragma once

#include "domain/common/DateTime.h"
#include "domain/documents/AdjustmentNote.h"
#include "domain/fees/Money.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace logistics {

enum class DebitNoteStatus {
    Draft,
    Issued
};

bool isValidDebitNoteStatus(DebitNoteStatus status) noexcept;
std::string debitNoteStatusToString(DebitNoteStatus status);
std::string debitNoteStatusToDisplayLabel(DebitNoteStatus status);
std::optional<DebitNoteStatus> parseDebitNoteStatus(std::string_view code);

class DebitNoteFeeItem {
public:
    explicit DebitNoteFeeItem(std::string feeItemId,
                              std::string label,
                              Money amount);

    const std::string& feeItemId() const noexcept;
    const std::string& label() const noexcept;
    Money amount() const noexcept;

    bool operator==(const DebitNoteFeeItem& other) const noexcept;
    bool operator!=(const DebitNoteFeeItem& other) const noexcept;

private:
    std::string feeItemId_;
    std::string label_;
    Money amount_;
};

class DebitNote {
public:
    explicit DebitNote(std::string debitNoteId,
                       std::string shipmentId,
                       DateTime createdAt,
                       std::vector<DebitNoteFeeItem> feeItems);

    DebitNote(const DebitNote&) = delete;
    DebitNote& operator=(const DebitNote&) = delete;
    DebitNote(DebitNote&&) noexcept = default;
    DebitNote& operator=(DebitNote&&) noexcept = default;
    ~DebitNote() = default;

    const std::string& debitNoteId() const noexcept;
    const std::string& shipmentId() const noexcept;
    DebitNoteStatus status() const noexcept;
    bool isDraft() const noexcept;
    bool isIssued() const noexcept;
    const DateTime& createdAt() const noexcept;
    const std::optional<DateTime>& issuedAt() const noexcept;
    const std::optional<std::string>& sourceDraftId() const noexcept;

    const std::vector<DebitNoteFeeItem>& feeItems() const noexcept;
    const std::vector<AdjustmentNote>& adjustments() const noexcept;

    const DebitNoteFeeItem* findFeeItem(std::string_view feeItemId) const noexcept;
    bool hasFeeItem(std::string_view feeItemId) const noexcept;
    bool hasAdjustment(std::string_view adjustmentId) const noexcept;

    Money calculateInitialTotal() const;
    std::vector<AdjustmentNote> effectiveAdjustments() const;
    std::vector<DebitNoteFeeItem> calculateAdjustedFeeItems() const;
    Money calculateAdjustedTotal() const;

    void addAdjustment(const AdjustmentNote& adjustment);
    AdjustmentNote removeAdjustment(std::string_view adjustmentId);
    bool canRevokeDraft() const noexcept;
    DebitNote createIssuedSnapshot(std::string issuedDebitNoteId,
                                   DateTime issuedAt) const;

    bool operator==(const DebitNote& other) const noexcept;
    bool operator!=(const DebitNote& other) const noexcept;

private:
    std::string debitNoteId_;
    std::string shipmentId_;
    DebitNoteStatus status_;
    DateTime createdAt_;
    std::optional<DateTime> issuedAt_;
    std::optional<std::string> sourceDraftId_;
    std::vector<DebitNoteFeeItem> feeItems_;
    std::vector<AdjustmentNote> adjustments_;

    explicit DebitNote(std::string issuedDebitNoteId,
                       std::string shipmentId,
                       DateTime createdAt,
                       DateTime issuedAt,
                       std::string sourceDraftId,
                       std::vector<DebitNoteFeeItem> feeItems,
                       std::vector<AdjustmentNote> effectiveAdjustments);

    static const AdjustmentNote* findLatestAdjustmentForFee(
        const std::vector<AdjustmentNote>& adjustments,
        std::string_view feeItemId) noexcept;

    static Money applyAdjustmentToFee(Money originalAmount,
                                      std::int64_t adjustmentAmount);
};

} // namespace logistics
