#include "domain/documents/DebitNote.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace logistics {

namespace {

bool isAsciiSpace(char ch) noexcept {
    return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f' || ch == '\v';
}

std::string trimAndRequireNonBlank(std::string_view input,
                                   const char* ownerName,
                                   const char* fieldName) {
    std::size_t begin = 0;
    while (begin < input.size() && isAsciiSpace(input[begin])) {
        ++begin;
    }
    std::size_t end = input.size();
    while (end > begin && isAsciiSpace(input[end - 1])) {
        --end;
    }
    if (begin == end) {
        throw std::invalid_argument(std::string(ownerName) + " " + fieldName + " must not be blank");
    }
    return std::string(input.substr(begin, end - begin));
}

} // namespace

bool isValidDebitNoteStatus(DebitNoteStatus status) noexcept {
    switch (status) {
        case DebitNoteStatus::Draft:
        case DebitNoteStatus::Issued:
            return true;
    }
    return false;
}

std::string debitNoteStatusToString(DebitNoteStatus status) {
    switch (status) {
        case DebitNoteStatus::Draft:
            return "DRAFT";
        case DebitNoteStatus::Issued:
            return "ISSUED";
    }
    throw std::invalid_argument("Invalid DebitNoteStatus enum value");
}

std::string debitNoteStatusToDisplayLabel(DebitNoteStatus status) {
    switch (status) {
        case DebitNoteStatus::Draft:
            return "Chưa phát hành";
        case DebitNoteStatus::Issued:
            return "Đã phát hành";
    }
    throw std::invalid_argument("Invalid DebitNoteStatus enum value");
}

std::optional<DebitNoteStatus> parseDebitNoteStatus(std::string_view code) {
    if (code == "DRAFT") {
        return DebitNoteStatus::Draft;
    }
    if (code == "ISSUED") {
        return DebitNoteStatus::Issued;
    }
    return std::nullopt;
}

DebitNoteFeeItem::DebitNoteFeeItem(std::string feeItemId,
                                   std::string label,
                                   Money amount)
    : feeItemId_(trimAndRequireNonBlank(feeItemId, "DebitNoteFeeItem", "feeItemId")),
      label_(trimAndRequireNonBlank(label, "DebitNoteFeeItem", "label")),
      amount_(amount) {}

const std::string& DebitNoteFeeItem::feeItemId() const noexcept {
    return feeItemId_;
}

const std::string& DebitNoteFeeItem::label() const noexcept {
    return label_;
}

Money DebitNoteFeeItem::amount() const noexcept {
    return amount_;
}

bool DebitNoteFeeItem::operator==(const DebitNoteFeeItem& other) const noexcept {
    return feeItemId_ == other.feeItemId_
        && label_ == other.label_
        && amount_ == other.amount_;
}

bool DebitNoteFeeItem::operator!=(const DebitNoteFeeItem& other) const noexcept {
    return !(*this == other);
}

DebitNote::DebitNote(std::string debitNoteId,
                     std::string shipmentId,
                     DateTime createdAt,
                     std::vector<DebitNoteFeeItem> feeItems)
    : debitNoteId_(trimAndRequireNonBlank(debitNoteId, "DebitNote", "debitNoteId")),
      shipmentId_(trimAndRequireNonBlank(shipmentId, "DebitNote", "shipmentId")),
      status_(DebitNoteStatus::Draft),
      createdAt_(createdAt),
      issuedAt_(std::nullopt),
      sourceDraftId_(std::nullopt),
      feeItems_(std::move(feeItems)),
      adjustments_() {
    if (feeItems_.empty()) {
        throw std::invalid_argument("DebitNote requires at least one fee item");
    }

    std::unordered_set<std::string> seenFeeIds;
    seenFeeIds.reserve(feeItems_.size());
    Money initialTotal(0);
    for (const auto& item : feeItems_) {
        if (!seenFeeIds.insert(item.feeItemId()).second) {
            throw std::invalid_argument("DebitNote duplicate feeItemId: " + item.feeItemId());
        }
        initialTotal = initialTotal + item.amount();
    }

    if (initialTotal <= Money(0)) {
        throw std::invalid_argument("DebitNote initial total must be strictly positive");
    }
}

DebitNote::DebitNote(std::string issuedDebitNoteId,
                     std::string shipmentId,
                     DateTime createdAt,
                     DateTime issuedAt,
                     std::string sourceDraftId,
                     std::vector<DebitNoteFeeItem> feeItems,
                     std::vector<AdjustmentNote> effectiveAdjustments)
    : debitNoteId_(std::move(issuedDebitNoteId)),
      shipmentId_(std::move(shipmentId)),
      status_(DebitNoteStatus::Issued),
      createdAt_(createdAt),
      issuedAt_(issuedAt),
      sourceDraftId_(std::move(sourceDraftId)),
      feeItems_(std::move(feeItems)),
      adjustments_(std::move(effectiveAdjustments)) {}

const std::string& DebitNote::debitNoteId() const noexcept {
    return debitNoteId_;
}

const std::string& DebitNote::shipmentId() const noexcept {
    return shipmentId_;
}

DebitNoteStatus DebitNote::status() const noexcept {
    return status_;
}

bool DebitNote::isDraft() const noexcept {
    return status_ == DebitNoteStatus::Draft;
}

bool DebitNote::isIssued() const noexcept {
    return status_ == DebitNoteStatus::Issued;
}

const DateTime& DebitNote::createdAt() const noexcept {
    return createdAt_;
}

const std::optional<DateTime>& DebitNote::issuedAt() const noexcept {
    return issuedAt_;
}

const std::optional<std::string>& DebitNote::sourceDraftId() const noexcept {
    return sourceDraftId_;
}

const std::vector<DebitNoteFeeItem>& DebitNote::feeItems() const noexcept {
    return feeItems_;
}

const std::vector<AdjustmentNote>& DebitNote::adjustments() const noexcept {
    return adjustments_;
}

const DebitNoteFeeItem* DebitNote::findFeeItem(std::string_view feeItemId) const noexcept {
    for (const auto& item : feeItems_) {
        if (item.feeItemId() == feeItemId) {
            return &item;
        }
    }
    return nullptr;
}

bool DebitNote::hasFeeItem(std::string_view feeItemId) const noexcept {
    return findFeeItem(feeItemId) != nullptr;
}

bool DebitNote::hasAdjustment(std::string_view adjustmentId) const noexcept {
    for (const auto& adj : adjustments_) {
        if (adj.adjustmentId() == adjustmentId) {
            return true;
        }
    }
    return false;
}

Money DebitNote::calculateInitialTotal() const {
    Money total(0);
    for (const auto& item : feeItems_) {
        total = total + item.amount();
    }
    return total;
}

std::vector<AdjustmentNote> DebitNote::effectiveAdjustments() const {
    std::vector<AdjustmentNote> result;
    result.reserve(feeItems_.size());
    for (const auto& item : feeItems_) {
        const AdjustmentNote* latest = findLatestAdjustmentForFee(adjustments_, item.feeItemId());
        if (latest != nullptr) {
            result.push_back(*latest);
        }
    }
    return result;
}

std::vector<DebitNoteFeeItem> DebitNote::calculateAdjustedFeeItems() const {
    std::vector<DebitNoteFeeItem> adjusted;
    adjusted.reserve(feeItems_.size());
    for (const auto& item : feeItems_) {
        const AdjustmentNote* latest = findLatestAdjustmentForFee(adjustments_, item.feeItemId());
        if (latest == nullptr) {
            adjusted.push_back(item);
        } else {
            const Money updatedAmount = applyAdjustmentToFee(item.amount(), latest->adjustmentAmount());
            adjusted.emplace_back(item.feeItemId(), item.label(), updatedAmount);
        }
    }
    return adjusted;
}

Money DebitNote::calculateAdjustedTotal() const {
    Money total(0);
    for (const auto& item : feeItems_) {
        const AdjustmentNote* latest = findLatestAdjustmentForFee(adjustments_, item.feeItemId());
        const Money itemAmount = (latest == nullptr)
            ? item.amount()
            : applyAdjustmentToFee(item.amount(), latest->adjustmentAmount());
        total = total + itemAmount;
    }
    return total;
}

void DebitNote::addAdjustment(const AdjustmentNote& adjustment) {
    if (status_ != DebitNoteStatus::Draft) {
        throw std::logic_error("Cannot add AdjustmentNote to an issued DebitNote");
    }
    if (adjustment.debitNoteId() != debitNoteId_) {
        throw std::invalid_argument("AdjustmentNote debitNoteId does not match this DebitNote");
    }
    if (hasAdjustment(adjustment.adjustmentId())) {
        throw std::invalid_argument("Duplicate AdjustmentNote adjustmentId: " + adjustment.adjustmentId());
    }

    const DebitNoteFeeItem* feeItem = findFeeItem(adjustment.feeItemId());
    if (feeItem == nullptr) {
        throw std::invalid_argument("AdjustmentNote references non-existent feeItemId: " + adjustment.feeItemId());
    }

    const Money adjustedFeeAmount = applyAdjustmentToFee(feeItem->amount(), adjustment.adjustmentAmount());

    Money simulatedTotal(0);
    for (const auto& item : feeItems_) {
        Money effectiveAmount = item.amount();
        if (item.feeItemId() == adjustment.feeItemId()) {
            const AdjustmentNote* currentLatest = findLatestAdjustmentForFee(adjustments_, item.feeItemId());
            if (currentLatest == nullptr || adjustment.createdAt() >= currentLatest->createdAt()) {
                effectiveAmount = adjustedFeeAmount;
            } else {
                effectiveAmount = applyAdjustmentToFee(item.amount(), currentLatest->adjustmentAmount());
            }
        } else {
            const AdjustmentNote* currentLatest = findLatestAdjustmentForFee(adjustments_, item.feeItemId());
            if (currentLatest != nullptr) {
                effectiveAmount = applyAdjustmentToFee(item.amount(), currentLatest->adjustmentAmount());
            }
        }
        simulatedTotal = simulatedTotal + effectiveAmount;
    }
    (void)simulatedTotal;

    adjustments_.push_back(adjustment);
}

AdjustmentNote DebitNote::removeAdjustment(std::string_view adjustmentId) {
    if (status_ != DebitNoteStatus::Draft) {
        throw std::logic_error("Cannot remove AdjustmentNote from an issued DebitNote");
    }
    for (auto it = adjustments_.begin(); it != adjustments_.end(); ++it) {
        if (it->adjustmentId() == adjustmentId) {
            AdjustmentNote removed = *it;
            adjustments_.erase(it);
            return removed;
        }
    }
    throw std::invalid_argument("AdjustmentNote not found: " + std::string(adjustmentId));
}

bool DebitNote::canRevokeDraft() const noexcept {
    return status_ == DebitNoteStatus::Draft && adjustments_.empty();
}

DebitNote DebitNote::createIssuedSnapshot(std::string issuedDebitNoteId,
                                          DateTime issuedAt) const {
    if (status_ != DebitNoteStatus::Draft) {
        throw std::logic_error("Cannot create issued snapshot from an already issued DebitNote");
    }

    std::string normalizedIssuedId =
        trimAndRequireNonBlank(issuedDebitNoteId, "DebitNote", "issuedDebitNoteId");
    if (normalizedIssuedId == debitNoteId_) {
        throw std::invalid_argument(
            "Issued DebitNote must have a new debitNoteId distinct from draft debitNoteId");
    }
    if (issuedAt < createdAt_) {
        throw std::invalid_argument("DebitNote issuedAt cannot precede createdAt");
    }

    const Money finalTotal = calculateAdjustedTotal();
    if (finalTotal <= Money(0)) {
        throw std::logic_error("Cannot issue DebitNote when adjusted total is not strictly positive");
    }

    return DebitNote(std::move(normalizedIssuedId),
                     shipmentId_,
                     createdAt_,
                     issuedAt,
                     debitNoteId_,
                     feeItems_,
                     effectiveAdjustments());
}

bool DebitNote::operator==(const DebitNote& other) const noexcept {
    return debitNoteId_ == other.debitNoteId_;
}

bool DebitNote::operator!=(const DebitNote& other) const noexcept {
    return !(*this == other);
}

const AdjustmentNote* DebitNote::findLatestAdjustmentForFee(
    const std::vector<AdjustmentNote>& adjustments,
    std::string_view feeItemId) noexcept {
    const AdjustmentNote* latest = nullptr;
    for (const auto& adj : adjustments) {
        if (adj.feeItemId() != feeItemId) {
            continue;
        }
        if (latest == nullptr || adj.createdAt() >= latest->createdAt()) {
            latest = &adj;
        }
    }
    return latest;
}

Money DebitNote::applyAdjustmentToFee(Money originalAmount,
                                      std::int64_t adjustmentAmount) {
    if (adjustmentAmount == 0) {
        throw std::invalid_argument("Adjustment amount must be non-zero");
    }
    const std::int64_t originalValue = originalAmount.getValue();
    if (adjustmentAmount < 0) {
        if (adjustmentAmount < -originalValue) {
            throw std::invalid_argument(
                "Negative adjustment exceeds original fee item amount");
        }
        return Money(originalValue + adjustmentAmount);
    }
    if (adjustmentAmount > std::numeric_limits<std::int64_t>::max() - originalValue) {
        throw std::overflow_error("Positive adjustment overflows Money range");
    }
    return Money(originalValue + adjustmentAmount);
}

} // namespace logistics
