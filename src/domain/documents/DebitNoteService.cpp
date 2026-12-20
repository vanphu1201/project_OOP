#include "domain/documents/DebitNoteService.h"

#include "domain/audit/AuditLogEntry.h"
#include "domain/booking/Booking.h"
#include "domain/customer/CustomerOperationService.h"
#include "domain/booking/Shipment.h"
#include "domain/booking/ShipmentStatus.h"
#include "domain/booking/SurchargeRecord.h"
#include "domain/booking/SurchargeType.h"
#include "domain/common/DateTime.h"
#include "domain/common/Role.h"
#include "domain/common/StringUtils.h"
#include "domain/documents/AdjustmentNote.h"
#include "domain/fees/Money.h"
#include "domain/fees/Tariff.h"
#include "domain/transport/ShippingRoute.h"
#include "domain/undo/commands/CreateAdjustmentCommand.h"
#include "domain/undo/commands/CreateDraftDebitNoteCommand.h"

#include <cctype>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace logistics {

namespace {

constexpr const char* kOpCreateDraft = "CREATE_DRAFT_DEBIT_NOTE";
constexpr const char* kOpAddAdjustment = "ADD_ADJUSTMENT_NOTE";
constexpr const char* kOpIssueDebitNote = "ISSUE_DEBIT_NOTE";
constexpr const char* kOpLookupById = "LOOKUP_DEBIT_NOTE_BY_ID";
constexpr const char* kOpLookupByShipment = "LOOKUP_DEBIT_NOTES_BY_SHIPMENT";

std::string safeAuditObjectId(const std::string& candidate) {
    const std::string trimmed = text::trimAscii(candidate);
    return trimmed.empty() ? "UNKNOWN" : trimmed;
}

std::optional<std::string> tryParseIdentifier(const std::string& value) {
    const std::string trimmed = text::trimAscii(value);
    if (trimmed.empty()) {
        return std::nullopt;
    }
    for (char ch : trimmed) {
        if (std::isspace(static_cast<unsigned char>(ch)) != 0) {
            return std::nullopt;
        }
    }
    return trimmed;
}

std::string snapshotDebitNote(const DebitNote& dn) {
    return "status=" + debitNoteStatusToString(dn.status())
         + ";shipmentId=" + dn.shipmentId()
         + ";total=" + std::to_string(dn.calculateAdjustedTotal().getValue())
         + ";adjustments=" + std::to_string(dn.adjustments().size());
}

const Tariff* findUniqueApplicableTariff(const IDataRepository& repository,
                                         const std::string& shippingLineId,
                                         const std::string& routeId,
                                         const DateTime& effectiveAt) {
    const Tariff* matched = nullptr;
    for (const Tariff* tariff : repository.getAllTariffs()) {
        if (tariff != nullptr && tariff->appliesTo(shippingLineId, routeId, effectiveAt)) {
            if (matched != nullptr) {
                return nullptr;
            }
            matched = tariff;
        }
    }
    return matched;
}

const DebitNote* findExistingDebitNoteForShipment(const IDataRepository& repository,
                                                  const std::string& shipmentId) {
    for (const DebitNote* dn : repository.getAllDebitNotes()) {
        if (dn != nullptr && dn->shipmentId() == shipmentId) {
            return dn;
        }
    }
    return nullptr;
}

DebitNoteOperationResult rejectWithAudit(AuditLog& auditLog,
                                         const std::string& rawRoleCode,
                                         const std::string& operationType,
                                         const std::string& correlationId,
                                         std::optional<std::string> debitNoteId,
                                         std::optional<std::string> adjustmentId,
                                         std::vector<AffectedObjectChange> affectedObjects,
                                         const std::string& reason) {
    const bool logged = auditLog.recordFailure(
        rawRoleCode,
        operationType,
        correlationId,
        std::move(affectedObjects),
        reason);
    const std::string finalMessage = logged
        ? reason
        : reason + " (audit logging failed - EC-17)";
    return DebitNoteOperationResult::failure(
        operationType,
        std::move(debitNoteId),
        std::move(adjustmentId),
        logged,
        finalMessage);
}

} // namespace

DebitNoteOperationResult::DebitNoteOperationResult(bool succeeded,
                                                   bool auditLogged,
                                                   std::string operationType,
                                                   std::optional<std::string> debitNoteId,
                                                   std::optional<std::string> adjustmentId,
                                                   std::string message)
    : succeeded_(succeeded),
      auditLogged_(auditLogged),
      operationType_(std::move(operationType)),
      debitNoteId_(std::move(debitNoteId)),
      adjustmentId_(std::move(adjustmentId)),
      message_(std::move(message)) {}

DebitNoteOperationResult DebitNoteOperationResult::success(std::string operationType,
                                                           std::string debitNoteId,
                                                           std::optional<std::string> adjustmentId,
                                                           bool auditLogged,
                                                           std::string message) {
    return DebitNoteOperationResult(
        true,
        auditLogged,
        std::move(operationType),
        std::move(debitNoteId),
        std::move(adjustmentId),
        std::move(message));
}

DebitNoteOperationResult DebitNoteOperationResult::failure(std::string operationType,
                                                           std::optional<std::string> debitNoteId,
                                                           std::optional<std::string> adjustmentId,
                                                           bool auditLogged,
                                                           std::string message) {
    return DebitNoteOperationResult(
        false,
        auditLogged,
        std::move(operationType),
        std::move(debitNoteId),
        std::move(adjustmentId),
        std::move(message));
}

bool DebitNoteOperationResult::succeeded() const noexcept {
    return succeeded_;
}

bool DebitNoteOperationResult::auditLogged() const noexcept {
    return auditLogged_;
}

const std::string& DebitNoteOperationResult::operationType() const noexcept {
    return operationType_;
}

const std::optional<std::string>& DebitNoteOperationResult::debitNoteId() const noexcept {
    return debitNoteId_;
}

const std::optional<std::string>& DebitNoteOperationResult::adjustmentId() const noexcept {
    return adjustmentId_;
}

const std::string& DebitNoteOperationResult::message() const noexcept {
    return message_;
}

DebitNoteService::DebitNoteService(IDataRepository& repository,
                                   const IClock& clock,
                                   AuditLog& auditLog,
                                   UndoService& undoService,
                                   const IFeeCalculator& freightCalculator,
                                   const IFeeCalculator& demCalculator,
                                   const IFeeCalculator& detCalculator,
                                   CustomerOperationService* customerOperationService)
    : repository_(repository),
      clock_(clock),
      auditLog_(auditLog),
      undoService_(undoService),
      freightCalculator_(freightCalculator),
      demCalculator_(demCalculator),
      detCalculator_(detCalculator),
      customerOperationService_(customerOperationService) {
    if (freightCalculator_.getFeeType() != FeeType::Freight) {
        throw std::invalid_argument("DebitNoteService requires a Freight IFeeCalculator.");
    }
    if (demCalculator_.getFeeType() != FeeType::DEM) {
        throw std::invalid_argument("DebitNoteService requires a DEM IFeeCalculator.");
    }
    if (detCalculator_.getFeeType() != FeeType::DET) {
        throw std::invalid_argument("DebitNoteService requires a DET IFeeCalculator.");
    }
}

DebitNoteOperationResult DebitNoteService::createDraftDebitNote(const std::string& rawRoleCode,
                                                                const std::string& debitNoteId,
                                                                const std::string& shipmentId,
                                                                const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectWithAudit(
            auditLog_,
            rawRoleCode,
            kOpCreateDraft,
            cleanCorrelationId,
            std::nullopt,
            std::nullopt,
            {AffectedObjectChange("DebitNote", safeAuditObjectId(debitNoteId), "", "")},
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVCT) {
        return rejectWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpCreateDraft,
            cleanCorrelationId,
            std::nullopt,
            std::nullopt,
            {AffectedObjectChange("DebitNote", safeAuditObjectId(debitNoteId), "", "")},
            "Only NVCT is authorized to create a draft DebitNote.");
    }

    const std::string roleCode = roleToString(*parsedRole);
    const std::optional<std::string> cleanDebitNoteId = tryParseIdentifier(debitNoteId);
    const std::optional<std::string> cleanShipmentId = tryParseIdentifier(shipmentId);
    if (!cleanDebitNoteId.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpCreateDraft,
            cleanCorrelationId,
            std::nullopt,
            std::nullopt,
            {AffectedObjectChange("DebitNote", "UNKNOWN", "", "")},
            "debitNoteId must not be empty or contain whitespace.");
    }
    if (!cleanShipmentId.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpCreateDraft,
            cleanCorrelationId,
            *cleanDebitNoteId,
            std::nullopt,
            {AffectedObjectChange("Shipment", "UNKNOWN", "", "")},
            "shipmentId must not be empty or contain whitespace.");
    }

    if (const DebitNote* existingById = repository_.findDebitNoteById(*cleanDebitNoteId);
        existingById != nullptr) {
        const std::string snap = snapshotDebitNote(*existingById);
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpCreateDraft,
            cleanCorrelationId,
            *cleanDebitNoteId,
            std::nullopt,
            {AffectedObjectChange("DebitNote", *cleanDebitNoteId, snap, snap)},
            "DebitNote ID already exists.");
    }

    const Shipment* shipment = repository_.findShipmentById(*cleanShipmentId);
    if (shipment == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpCreateDraft,
            cleanCorrelationId,
            *cleanDebitNoteId,
            std::nullopt,
            {AffectedObjectChange("Shipment", *cleanShipmentId, "", "")},
            "Shipment not found.");
    }

    const Booking* booking = repository_.findBookingById(*cleanShipmentId);
    if (booking == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpCreateDraft,
            cleanCorrelationId,
            *cleanDebitNoteId,
            std::nullopt,
            {AffectedObjectChange("Booking", *cleanShipmentId, "", "")},
            "Associated Booking not found for Shipment.");
    }

    if (const DebitNote* existingForShipment =
            findExistingDebitNoteForShipment(repository_, *cleanShipmentId);
        existingForShipment != nullptr) {
        const std::string snap = snapshotDebitNote(*existingForShipment);
        const std::string reason = existingForShipment->isIssued()
            ? "Shipment already has an issued DebitNote."
            : "Shipment already has an active draft DebitNote.";
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpCreateDraft,
            cleanCorrelationId,
            existingForShipment->debitNoteId(),
            std::nullopt,
            {AffectedObjectChange("DebitNote", existingForShipment->debitNoteId(), snap, snap)},
            reason);
    }

    const ShipmentStatus status = shipment->getStatus();
    if (status != ShipmentStatus::Completed && status != ShipmentStatus::Cancelled) {
        const std::string shipSnap = "status=" + std::string(toString(status));
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpCreateDraft,
            cleanCorrelationId,
            *cleanDebitNoteId,
            std::nullopt,
            {AffectedObjectChange("Shipment", *cleanShipmentId, shipSnap, shipSnap)},
            "DebitNote can only be created for Completed or Cancelled shipments.");
    }

    std::vector<DebitNoteFeeItem> feeItems;
    bool committed = false;
    try {
        if (status == ShipmentStatus::Cancelled) {
            const std::optional<Money>& cancellationFee = shipment->getCancellationFee();
            if (!cancellationFee.has_value() || !(*cancellationFee > Money(0))) {
                throw std::logic_error("Cancelled shipment is missing a positive cancellation fee.");
            }
            feeItems.emplace_back("CANCELLATION_FEE", "Cancellation Fee", *cancellationFee);
            for (const SurchargeRecord& surcharge : shipment->getSurcharges()) {
                const std::string code(toString(surcharge.getSurchargeType()));
                feeItems.emplace_back("SURCHARGE_" + code, "Surcharge - " + code, surcharge.getAmount());
            }
        } else {
            const ShippingRoute* route = repository_.findShippingRouteById(shipment->getRouteId());
            if (route == nullptr) {
                throw std::runtime_error("ShippingRoute not found for Shipment.");
            }
            const std::optional<DateTime>& arrivedAt = shipment->getArrivedAt();
            const std::optional<DateTime>& completedAt = shipment->getCompletedAt();
            if (!arrivedAt.has_value() || !completedAt.has_value()) {
                throw std::logic_error("Completed shipment is missing arrival or completion timestamp.");
            }

            const Tariff* freightTariff = findUniqueApplicableTariff(
                repository_,
                shipment->getShippingLineId(),
                shipment->getRouteId(),
                booking->getBookingDate());
            if (freightTariff == nullptr) {
                throw std::runtime_error("Missing or ambiguous applicable tariff for Freight.");
            }

            const Tariff* demDetTariff = findUniqueApplicableTariff(
                repository_,
                shipment->getShippingLineId(),
                shipment->getRouteId(),
                *arrivedAt);
            if (demDetTariff == nullptr) {
                throw std::runtime_error("Missing or ambiguous applicable tariff for DEM/DET.");
            }

            const Money cargoValue = booking->calculateTotalCargoValue();
            if (cargoValue > Money(0)) {
                feeItems.emplace_back("CARGO_VALUE", "Total Cargo Value", cargoValue);
            }

            const FeeCalculationContext freightCtx{
                *booking, *shipment, *route, *freightTariff, booking->getBookingDate()
            };
            const Money freightFee = freightCalculator_.calculate(freightCtx);
            feeItems.emplace_back("FREIGHT", "Freight Fee", freightFee);

            const FeeCalculationContext demDetCtx{
                *booking, *shipment, *route, *demDetTariff, *arrivedAt
            };
            const Money demFee = demCalculator_.calculate(demDetCtx);
            if (demFee > Money(0)) {
                feeItems.emplace_back("DEM", "Demurrage (DEM) Fee", demFee);
            }

            const Money detFee = detCalculator_.calculate(demDetCtx);
            if (detFee > Money(0)) {
                feeItems.emplace_back("DET", "Detention (DET) Fee", detFee);
            }

            for (const SurchargeRecord& surcharge : shipment->getSurcharges()) {
                const std::string code(toString(surcharge.getSurchargeType()));
                feeItems.emplace_back("SURCHARGE_" + code, "Surcharge - " + code, surcharge.getAmount());
            }
        }

        auto debitNote = std::make_unique<DebitNote>(
            *cleanDebitNoteId,
            *cleanShipmentId,
            clock_.now(),
            std::move(feeItems));
        const std::string afterSnap = snapshotDebitNote(*debitNote);

        // Chuẩn bị dung lượng ngăn xếp và cấp phát Command trước khi chốt giao dịch (D3 P1).
        undoService_.reserveCapacity(Role::NVCT);
        auto undoCmd = std::make_unique<CreateDraftDebitNoteCommand>(repository_, *cleanDebitNoteId);

        {
            TransactionScope scope(repository_);
            repository_.addDebitNote(std::move(debitNote));
            scope.commit();
            committed = true;
        }

        undoService_.registerCommand(Role::NVCT, std::move(undoCmd));

        const bool logged = auditLog_.recordSuccess(
            Role::NVCT,
            kOpCreateDraft,
            cleanCorrelationId,
            AuditActionKind::Create,
            {AffectedObjectChange("DebitNote", *cleanDebitNoteId, "", afterSnap)});

        if (!logged) {
            return DebitNoteOperationResult::failure(
                kOpCreateDraft,
                *cleanDebitNoteId,
                std::nullopt,
                false,
                "Draft DebitNote created and committed, but audit logging failed (EC-17).");
        }
        return DebitNoteOperationResult::success(
            kOpCreateDraft,
            *cleanDebitNoteId,
            std::nullopt,
            true,
            "Draft DebitNote created.");
    } catch (const std::exception& ex) {
        if (committed) {
            return DebitNoteOperationResult::failure(
                kOpCreateDraft,
                *cleanDebitNoteId,
                std::nullopt,
                false,
                std::string("Draft DebitNote committed, but post-commit step failed: ") + ex.what());
        }
        const std::string shipSnap = "status=" + std::string(toString(status));
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpCreateDraft,
            cleanCorrelationId,
            *cleanDebitNoteId,
            std::nullopt,
            {AffectedObjectChange("Shipment", *cleanShipmentId, shipSnap, shipSnap)},
            ex.what());
    }
}

DebitNoteOperationResult DebitNoteService::addAdjustment(const std::string& rawRoleCode,
                                                         const std::string& debitNoteId,
                                                         const std::string& adjustmentId,
                                                         const std::string& feeItemId,
                                                         std::int64_t adjustmentAmount,
                                                         const std::string& reason,
                                                         const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectWithAudit(
            auditLog_,
            rawRoleCode,
            kOpAddAdjustment,
            cleanCorrelationId,
            std::nullopt,
            std::nullopt,
            {AffectedObjectChange("DebitNote", safeAuditObjectId(debitNoteId), "", "")},
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVCT) {
        return rejectWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpAddAdjustment,
            cleanCorrelationId,
            std::nullopt,
            std::nullopt,
            {AffectedObjectChange("DebitNote", safeAuditObjectId(debitNoteId), "", "")},
            "Only NVCT is authorized to add an AdjustmentNote.");
    }

    const std::string roleCode = roleToString(*parsedRole);
    const std::optional<std::string> cleanDebitNoteId = tryParseIdentifier(debitNoteId);
    const std::optional<std::string> cleanAdjustmentId = tryParseIdentifier(adjustmentId);
    const std::optional<std::string> cleanFeeItemId = tryParseIdentifier(feeItemId);

    if (!cleanDebitNoteId.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpAddAdjustment,
            cleanCorrelationId,
            std::nullopt,
            std::nullopt,
            {AffectedObjectChange("DebitNote", "UNKNOWN", "", "")},
            "debitNoteId must not be empty or contain whitespace.");
    }

    DebitNote* dn = repository_.findDebitNoteById(*cleanDebitNoteId);
    if (dn == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpAddAdjustment,
            cleanCorrelationId,
            *cleanDebitNoteId,
            cleanAdjustmentId,
            {AffectedObjectChange("DebitNote", *cleanDebitNoteId, "", "")},
            "DebitNote not found.");
    }

    const std::string beforeSnap = snapshotDebitNote(*dn);

    if (!cleanAdjustmentId.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpAddAdjustment,
            cleanCorrelationId,
            *cleanDebitNoteId,
            std::nullopt,
            {AffectedObjectChange("DebitNote", *cleanDebitNoteId, beforeSnap, beforeSnap)},
            "adjustmentId must not be empty or contain whitespace.");
    }
    if (!cleanFeeItemId.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpAddAdjustment,
            cleanCorrelationId,
            *cleanDebitNoteId,
            *cleanAdjustmentId,
            {AffectedObjectChange("DebitNote", *cleanDebitNoteId, beforeSnap, beforeSnap)},
            "feeItemId must not be empty or contain whitespace.");
    }
    if (!dn->isDraft()) {
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpAddAdjustment,
            cleanCorrelationId,
            *cleanDebitNoteId,
            *cleanAdjustmentId,
            {AffectedObjectChange("DebitNote", *cleanDebitNoteId, beforeSnap, beforeSnap)},
            "Cannot add adjustment to an issued DebitNote.");
    }

    const DebitNoteFeeItem* feeItem = dn->findFeeItem(*cleanFeeItemId);
    if (feeItem == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpAddAdjustment,
            cleanCorrelationId,
            *cleanDebitNoteId,
            *cleanAdjustmentId,
            {AffectedObjectChange("DebitNote", *cleanDebitNoteId, beforeSnap, beforeSnap)},
            "Target fee item not found on DebitNote.");
    }

    bool committed = false;
    bool adjustmentApplied = false;
    try {
        const AdjustmentNote note(
            *cleanAdjustmentId,
            *cleanDebitNoteId,
            *cleanFeeItemId,
            adjustmentAmount,
            feeItem->amount(),
            reason,
            clock_.now());

        undoService_.reserveCapacity(Role::NVCT);
        auto undoCmd = std::make_unique<CreateAdjustmentCommand>(
            repository_, *cleanDebitNoteId, *cleanAdjustmentId);

        std::string afterSnap;
        {
            TransactionScope scope(repository_);
            DebitNote* txDn = repository_.findDebitNoteById(*cleanDebitNoteId);
            if (txDn == nullptr || !txDn->isDraft()) {
                throw std::logic_error("Draft DebitNote is unavailable inside transaction.");
            }
            txDn->addAdjustment(note);
            adjustmentApplied = true;
            afterSnap = snapshotDebitNote(*txDn);
            scope.commit();
            committed = true;
        }

        undoService_.registerCommand(Role::NVCT, std::move(undoCmd));

        const bool logged = auditLog_.recordSuccess(
            Role::NVCT,
            kOpAddAdjustment,
            cleanCorrelationId,
            AuditActionKind::Update,
            {AffectedObjectChange("DebitNote", *cleanDebitNoteId, beforeSnap, afterSnap)});

        if (!logged) {
            return DebitNoteOperationResult::failure(
                kOpAddAdjustment,
                *cleanDebitNoteId,
                *cleanAdjustmentId,
                false,
                "AdjustmentNote added and committed, but audit logging failed (EC-17).");
        }
        return DebitNoteOperationResult::success(
            kOpAddAdjustment,
            *cleanDebitNoteId,
            *cleanAdjustmentId,
            true,
            "AdjustmentNote added to draft DebitNote.");
    } catch (const std::exception& ex) {
        if (!committed && adjustmentApplied) {
            DebitNote* rollbackDn = repository_.findDebitNoteById(*cleanDebitNoteId);
            if (rollbackDn != nullptr && rollbackDn->isDraft()) {
                for (const AdjustmentNote& existing : rollbackDn->adjustments()) {
                    if (existing.adjustmentId() == *cleanAdjustmentId) {
                        (void)rollbackDn->removeAdjustment(*cleanAdjustmentId);
                        break;
                    }
                }
            }
        }
        if (committed) {
            return DebitNoteOperationResult::failure(
                kOpAddAdjustment,
                *cleanDebitNoteId,
                *cleanAdjustmentId,
                false,
                std::string("AdjustmentNote committed, but post-commit step failed: ") + ex.what());
        }
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpAddAdjustment,
            cleanCorrelationId,
            *cleanDebitNoteId,
            *cleanAdjustmentId,
            {AffectedObjectChange("DebitNote", *cleanDebitNoteId, beforeSnap, beforeSnap)},
            ex.what());
    }
}

DebitNoteOperationResult DebitNoteService::issueDebitNote(const std::string& rawRoleCode,
                                                          const std::string& draftDebitNoteId,
                                                          const std::string& issuedDebitNoteId,
                                                          const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectWithAudit(
            auditLog_,
            rawRoleCode,
            kOpIssueDebitNote,
            cleanCorrelationId,
            std::nullopt,
            std::nullopt,
            {AffectedObjectChange("DebitNote", safeAuditObjectId(draftDebitNoteId), "", "")},
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVCT) {
        return rejectWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpIssueDebitNote,
            cleanCorrelationId,
            std::nullopt,
            std::nullopt,
            {AffectedObjectChange("DebitNote", safeAuditObjectId(draftDebitNoteId), "", "")},
            "Only NVCT is authorized to issue a DebitNote.");
    }

    const std::string roleCode = roleToString(*parsedRole);
    const std::optional<std::string> cleanDraftId = tryParseIdentifier(draftDebitNoteId);
    const std::optional<std::string> cleanIssuedId = tryParseIdentifier(issuedDebitNoteId);

    if (!cleanDraftId.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpIssueDebitNote,
            cleanCorrelationId,
            std::nullopt,
            std::nullopt,
            {AffectedObjectChange("DebitNote", "UNKNOWN", "", "")},
            "draftDebitNoteId must not be empty or contain whitespace.");
    }

    const DebitNote* draft = repository_.findDebitNoteById(*cleanDraftId);
    if (draft == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpIssueDebitNote,
            cleanCorrelationId,
            *cleanDraftId,
            std::nullopt,
            {AffectedObjectChange("DebitNote", *cleanDraftId, "", "")},
            "Draft DebitNote not found.");
    }

    const std::string draftBeforeSnap = snapshotDebitNote(*draft);

    if (!cleanIssuedId.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpIssueDebitNote,
            cleanCorrelationId,
            *cleanDraftId,
            std::nullopt,
            {AffectedObjectChange("DebitNote", *cleanDraftId, draftBeforeSnap, draftBeforeSnap)},
            "issuedDebitNoteId must not be empty or contain whitespace.");
    }
    if (!draft->isDraft()) {
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpIssueDebitNote,
            cleanCorrelationId,
            *cleanDraftId,
            std::nullopt,
            {AffectedObjectChange("DebitNote", *cleanDraftId, draftBeforeSnap, draftBeforeSnap)},
            "DebitNote is already issued.");
    }
    if (repository_.existsDebitNote(*cleanIssuedId)) {
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpIssueDebitNote,
            cleanCorrelationId,
            *cleanIssuedId,
            std::nullopt,
            {AffectedObjectChange("DebitNote", *cleanDraftId, draftBeforeSnap, draftBeforeSnap)},
            "Issued DebitNote ID already exists.");
    }

    bool committed = false;
    try {
        const std::string bookingId = draft->shipmentId();
        auto issued = std::make_unique<DebitNote>(
            draft->createIssuedSnapshot(*cleanIssuedId, clock_.now()));
        const std::string issuedAfterSnap = snapshotDebitNote(*issued);
        std::optional<AffectedObjectChange> customerOpAuditChange;

        {
            TransactionScope scope(repository_);
            if (!repository_.removeDraftDebitNote(*cleanDraftId)) {
                throw std::runtime_error("Repository failed to remove draft DebitNote during issue.");
            }
            repository_.addDebitNote(std::move(issued));

            if (customerOperationService_ != nullptr) {
                const CustomerOperationSyncResult syncResult =
                    customerOperationService_->updateOnDebitNoteIssued(
                        roleCode, bookingId, *cleanIssuedId, cleanCorrelationId);
                if (!syncResult.succeeded()) {
                    throw std::runtime_error(syncResult.message());
                }
                customerOpAuditChange = syncResult.auditChange();
            }

            scope.commit();
            committed = true;
        }

        std::vector<AffectedObjectChange> auditChanges{
            AffectedObjectChange("DebitNote", *cleanDraftId, draftBeforeSnap, ""),
            AffectedObjectChange("DebitNote", *cleanIssuedId, "", issuedAfterSnap)
        };
        if (customerOpAuditChange.has_value()) {
            auditChanges.push_back(*customerOpAuditChange);
        }

        const bool logged = auditLog_.recordSuccess(
            Role::NVCT,
            kOpIssueDebitNote,
            cleanCorrelationId,
            AuditActionKind::Replace,
            std::move(auditChanges));

        if (!logged) {
            return DebitNoteOperationResult::failure(
                kOpIssueDebitNote,
                *cleanIssuedId,
                std::nullopt,
                false,
                "DebitNote issued and committed, but audit logging failed (EC-17).");
        }
        return DebitNoteOperationResult::success(
            kOpIssueDebitNote,
            *cleanIssuedId,
            std::nullopt,
            true,
            "DebitNote issued successfully.");
    } catch (const std::exception& ex) {
        if (committed) {
            return DebitNoteOperationResult::failure(
                kOpIssueDebitNote,
                *cleanIssuedId,
                std::nullopt,
                false,
                std::string("DebitNote issued and committed, but post-commit step failed: ") + ex.what());
        }
        return rejectWithAudit(
            auditLog_,
            roleCode,
            kOpIssueDebitNote,
            cleanCorrelationId,
            *cleanDraftId,
            std::nullopt,
            {AffectedObjectChange("DebitNote", *cleanDraftId, draftBeforeSnap, draftBeforeSnap)},
            ex.what());
    }
}

const DebitNote* DebitNoteService::findDebitNoteById(const std::string& debitNoteId) const {
    const std::optional<std::string> cleanId = tryParseIdentifier(debitNoteId);
    if (!cleanId.has_value()) {
        return nullptr;
    }
    return repository_.findDebitNoteById(*cleanId);
}

std::vector<const DebitNote*> DebitNoteService::findDebitNotesByShipmentId(
    const std::string& shipmentId) const {
    std::vector<const DebitNote*> result;
    const std::optional<std::string> cleanId = tryParseIdentifier(shipmentId);
    if (!cleanId.has_value()) {
        return result;
    }
    for (const DebitNote* dn : repository_.getAllDebitNotes()) {
        if (dn != nullptr && dn->shipmentId() == *cleanId) {
            result.push_back(dn);
        }
    }
    return result;
}

const DebitNote* DebitNoteService::findDebitNoteById(const std::string& rawRoleCode,
                                                     const std::string& debitNoteId,
                                                     const std::string& correlationId,
                                                     std::string* errorOut) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        const std::string reason = "Invalid or missing role code.";
        auditLog_.recordFailure(
            rawRoleCode,
            kOpLookupById,
            cleanCorrelationId,
            {AffectedObjectChange("DebitNote", safeAuditObjectId(debitNoteId), "", "")},
            reason);
        if (errorOut != nullptr) {
            *errorOut = reason;
        }
        return nullptr;
    }
    if (*parsedRole != Role::NVCT) {
        const std::string reason = "Only NVCT is authorized to look up DebitNotes.";
        auditLog_.recordFailure(
            roleToString(*parsedRole),
            kOpLookupById,
            cleanCorrelationId,
            {AffectedObjectChange("DebitNote", safeAuditObjectId(debitNoteId), "", "")},
            reason);
        if (errorOut != nullptr) {
            *errorOut = reason;
        }
        return nullptr;
    }
    return findDebitNoteById(debitNoteId);
}

std::vector<const DebitNote*> DebitNoteService::findDebitNotesByShipmentId(
    const std::string& rawRoleCode,
    const std::string& shipmentId,
    const std::string& correlationId,
    std::string* errorOut) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        const std::string reason = "Invalid or missing role code.";
        auditLog_.recordFailure(
            rawRoleCode,
            kOpLookupByShipment,
            cleanCorrelationId,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), "", "")},
            reason);
        if (errorOut != nullptr) {
            *errorOut = reason;
        }
        return {};
    }
    if (*parsedRole != Role::NVCT) {
        const std::string reason = "Only NVCT is authorized to look up DebitNotes.";
        auditLog_.recordFailure(
            roleToString(*parsedRole),
            kOpLookupByShipment,
            cleanCorrelationId,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), "", "")},
            reason);
        if (errorOut != nullptr) {
            *errorOut = reason;
        }
        return {};
    }
    return findDebitNotesByShipmentId(shipmentId);
}

} // namespace logistics
