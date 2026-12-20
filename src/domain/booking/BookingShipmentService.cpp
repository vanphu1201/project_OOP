#include "domain/booking/BookingShipmentService.h"

#include "domain/audit/AuditLogEntry.h"
#include "domain/booking/BookingStatus.h"
#include "domain/booking/SurchargeRecord.h"
#include "domain/common/Role.h"
#include "domain/common/StringUtils.h"
#include "domain/customer/Customer.h"
#include "domain/customer/CustomerOperation.h"
#include "domain/customer/CustomerOperationService.h"
#include "domain/documents/DebitNote.h"
#include "domain/fees/Tariff.h"
#include "domain/transport/Container.h"
#include "domain/transport/ShippingLine.h"
#include "domain/transport/ShippingRoute.h"
#include "domain/undo/IUndoableCommand.h"
#include "domain/undo/UndoService.h"
#include "domain/undo/commands/AllocateContainerCommand.h"
#include "domain/undo/commands/RecordSurchargeCommand.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <exception>
#include <limits>
#include <memory>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace logistics {

namespace {

constexpr const char* kBookingIdPrefix = "BKG-";
constexpr std::size_t kBookingIdPrefixLen = 4;

constexpr const char* kOpCreateBookingShipment = "CREATE_BOOKING_SHIPMENT";
constexpr const char* kOpAssignContainer = "ASSIGN_CONTAINER";
constexpr const char* kOpAdvanceShipmentStatus = "ADVANCE_SHIPMENT_STATUS";
constexpr const char* kOpCancelBookingShipment = "CANCEL_BOOKING_SHIPMENT";
constexpr const char* kOpRecordSurcharge = "RECORD_SURCHARGE";
constexpr const char* kOpFindBookingShipment = "FIND_BOOKING_SHIPMENT";
constexpr const char* kOpListBookings = "LIST_BOOKINGS";
constexpr const char* kOpListShipments = "LIST_SHIPMENTS";
constexpr const char* kOpListContainers = "LIST_CONTAINERS";

std::string safeAuditObjectId(const std::string& candidate) {
    const std::string trimmed = text::trimAscii(candidate);
    return trimmed.empty() ? "UNKNOWN" : trimmed;
}

std::optional<std::uint64_t> parseGeneratedBookingNumber(std::string_view id) noexcept {
    if (id.size() <= kBookingIdPrefixLen ||
        id.substr(0, kBookingIdPrefixLen) != kBookingIdPrefix) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    const std::string_view digits = id.substr(kBookingIdPrefixLen);
    for (char ch : digits) {
        if (ch < '0' || ch > '9') {
            return std::nullopt;
        }
        const std::uint64_t digit = static_cast<std::uint64_t>(ch - '0');
        if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) {
            return std::nullopt;
        }
        value = value * 10 + digit;
    }
    return value;
}

// Định dạng mã BKG-XXXX độc lập hoàn toàn với locale (OPT-01 / P2-NEW-01).
std::string formatGeneratedBookingId(std::uint64_t number) {
    char digits[24];
    const auto [ptr, ec] = std::to_chars(digits, digits + sizeof(digits), number, 10);
    const std::size_t digitCount = (ec == std::errc{})
        ? static_cast<std::size_t>(ptr - digits)
        : 0;

    std::string id;
    id.reserve(kBookingIdPrefixLen + (digitCount < 4 ? 4 : digitCount));
    id.append(kBookingIdPrefix, kBookingIdPrefixLen);
    if (digitCount < 4) {
        id.append(4 - digitCount, '0');
    }
    id.append(digits, digitCount);
    return id;
}

std::string containerStatusToString(ContainerStatus status) noexcept {
    switch (status) {
        case ContainerStatus::Available:
            return "Available";
        case ContainerStatus::InUse:
            return "InUse";
        case ContainerStatus::OutOfService:
            return "OutOfService";
    }
    return "Unknown";
}

std::string snapshotBooking(const Booking& booking) {
    std::string cargoTotalText;
    try {
        cargoTotalText = std::to_string(booking.calculateTotalCargoValue().getValue());
    } catch (const std::overflow_error&) {
        cargoTotalText = "OVERFLOW";
    }
    return "bookingId=" + booking.getBookingId()
         + ";customerId=" + booking.getCustomerId()
         + ";line=" + booking.getShippingLineId()
         + ";route=" + booking.getRouteId()
         + ";status=" + std::string(toString(booking.getStatus()))
         + ";cargoItems=" + std::to_string(booking.getCargoItems().size())
         + ";cargoTotal=" + cargoTotalText;
}

bool hasCargoTotalOverflow(const std::vector<CargoItem>& cargoItems) noexcept {
    std::int64_t total = 0;
    constexpr std::int64_t kMaxInt64 = std::numeric_limits<std::int64_t>::max();
    for (const CargoItem& item : cargoItems) {
        const std::int64_t amount = item.getAmount().getValue();
        if (amount > kMaxInt64 - total) {
            return true;
        }
        total += amount;
    }
    return false;
}

std::string snapshotShipment(const Shipment& shipment) {
    std::string snap = "shipmentId=" + shipment.getShipmentId()
                     + ";status=" + std::string(toString(shipment.getStatus()))
                     + ";containerId=" + shipment.getContainerId().value_or("NONE")
                     + ";surcharges=[";
    const auto& surcharges = shipment.getSurcharges();
    for (std::size_t i = 0; i < surcharges.size(); ++i) {
        if (i > 0) {
            snap += ",";
        }
        snap.append(toString(surcharges[i].getSurchargeType()));
        snap += "=" + std::to_string(surcharges[i].getAmount().getValue());
    }
    snap += "]";
    if (shipment.getCancellationFee().has_value()) {
        snap += ";cancellationFee=" + std::to_string(shipment.getCancellationFee()->getValue());
    }
    return snap;
}

std::string snapshotContainer(const Container& container) {
    return "containerId=" + container.getContainerId()
         + ";status=" + containerStatusToString(container.getStatus())
         + ";routeId=" + container.getShippingRouteId()
         + ";shipmentId=" + container.getShipmentId();
}

std::string snapshotCustomerOperation(const CustomerOperation& op) {
    return "customerId=" + op.getCustomerId()
         + ";bookingId=" + op.getBookingId()
         + ";status=" + std::string(toString(op.getStatus()))
         + ";issuedDebitNoteId="
         + (op.getIssuedDebitNoteId().has_value() ? *op.getIssuedDebitNoteId() : "NONE");
}

// Chụp bản ghi hiện tại để bảo đảm C-46 (before == after khi đối tượng đã tồn tại,
// hoặc "" khi đối tượng không tồn tại).
std::string snapshotExistingBookingOrEmpty(const IDataRepository& repository,
                                           const std::string& rawBookingId) {
    const std::optional<std::string> cleanId = text::tryNormalizeIdentifier(rawBookingId);
    if (!cleanId.has_value()) {
        return {};
    }
    const Booking* booking = repository.findBookingById(*cleanId);
    return booking != nullptr ? snapshotBooking(*booking) : std::string{};
}

std::string snapshotExistingShipmentOrEmpty(const IDataRepository& repository,
                                            const std::string& rawShipmentId) {
    const std::optional<std::string> cleanId = text::tryNormalizeIdentifier(rawShipmentId);
    if (!cleanId.has_value()) {
        return {};
    }
    const Shipment* shipment = repository.findShipmentById(*cleanId);
    return shipment != nullptr ? snapshotShipment(*shipment) : std::string{};
}

std::string snapshotExistingContainerOrEmpty(const IDataRepository& repository,
                                             const std::string& rawContainerId) {
    const std::optional<std::string> cleanId = text::tryNormalizeIdentifier(rawContainerId);
    if (!cleanId.has_value()) {
        return {};
    }
    const Container* container = repository.findContainerById(*cleanId);
    return container != nullptr ? snapshotContainer(*container) : std::string{};
}

bool hasAnyAvailableContainer(const IDataRepository& repository) {
    for (const Container* container : repository.getAllContainers()) {
        if (container != nullptr && container->isAvailable()) {
            return true;
        }
    }
    return false;
}

// Đọc thời điểm hiện tại từ IClock an toàn (EC-3, C-49): không để ngoại lệ từ clock thoát ra ngoài.
std::optional<DateTime> tryReadClockNow(const IClock& clock, std::string& outError) noexcept {
    try {
        return clock.now();
    } catch (const std::exception& ex) {
        outError = std::string("System clock unavailable or invalid timestamp (EC-3): ") + ex.what();
        return std::nullopt;
    } catch (...) {
        outError = "System clock unavailable or invalid timestamp (EC-3).";
        return std::nullopt;
    }
}

// Tìm duy nhất 1 Tariff có hiệu lực tại effectiveAt cho cặp (shippingLineId, routeId) sau khi trim
// (C-21A, C-24, C-25, EC-5). Trả nullptr + thông báo lỗi nếu có 0 hoặc >= 2 biểu phí khớp.
const Tariff* findUniqueApplicableTariff(const IDataRepository& repository,
                                         const std::string& shippingLineId,
                                         const std::string& routeId,
                                         const DateTime& effectiveAt,
                                         std::string& outError) {
    const std::string targetLine = text::trimAscii(shippingLineId);
    const std::string targetRoute = text::trimAscii(routeId);

    const Tariff* matched = nullptr;
    std::size_t matchCount = 0;

    for (const Tariff* tariff : repository.getAllTariffs()) {
        if (tariff == nullptr) {
            continue;
        }
        const std::string tariffLine = text::trimAscii(tariff->getShippingLineId());
        const std::string tariffRoute = text::trimAscii(tariff->getRouteId());
        if (tariffLine == targetLine &&
            tariffRoute == targetRoute &&
            effectiveAt >= tariff->getEffectiveFrom() &&
            effectiveAt < tariff->getEffectiveTo()) {
            matched = tariff;
            ++matchCount;
        }
    }

    if (matchCount == 0) {
        outError = "No applicable Tariff found for shippingLine=" + targetLine +
                   ", route=" + targetRoute + " at " + effectiveAt.toString() + ".";
        return nullptr;
    }
    if (matchCount > 1) {
        outError = "Ambiguous Tariff configuration: " + std::to_string(matchCount) +
                   " active Tariffs match shippingLine=" + targetLine +
                   ", route=" + targetRoute + " at " + effectiveAt.toString() + ".";
        return nullptr;
    }
    return matched;
}

bool hasDebitNoteForShipmentIn(const std::vector<const DebitNote*>& debitNotes,
                               std::string_view shipmentId) noexcept {
    for (const DebitNote* dn : debitNotes) {
        if (dn != nullptr && dn->shipmentId() == shipmentId) {
            return true;
        }
    }
    return false;
}

bool hasAnyDebitNoteForShipment(const IDataRepository& repository,
                                const std::string& shipmentId) {
    return hasDebitNoteForShipmentIn(repository.getAllDebitNotes(), shipmentId);
}

bool isBookingShipmentPairConsistent(const Booking& booking,
                                     const Shipment& shipment) noexcept {
    if (shipment.getShipmentId() != booking.getBookingId() ||
        shipment.getShippingLineId() != booking.getShippingLineId() ||
        shipment.getRouteId() != booking.getRouteId()) {
        return false;
    }
    const bool bookingCancelled = (booking.getStatus() == BookingStatus::Cancelled);
    const bool shipmentCancelled = (shipment.getStatus() == ShipmentStatus::Cancelled);
    return bookingCancelled == shipmentCancelled;
}

BookingShipmentStatus mapCustomerOperationSyncFailure(CustomerOperationSyncStatus status) noexcept {
    switch (status) {
        case CustomerOperationSyncStatus::Unauthorized:
            return BookingShipmentStatus::Unauthorized;
        case CustomerOperationSyncStatus::InvalidInput:
            return BookingShipmentStatus::InvalidInput;
        case CustomerOperationSyncStatus::InvalidStateTransition:
            return BookingShipmentStatus::InvalidStateTransition;
        case CustomerOperationSyncStatus::NoActiveTransaction:
        case CustomerOperationSyncStatus::DataInconsistency:
        case CustomerOperationSyncStatus::Succeeded:
            return BookingShipmentStatus::DataInconsistency;
    }
    return BookingShipmentStatus::DataInconsistency;
}

BookingShipmentResult rejectWithAudit(AuditLog& auditLog,
                                      const std::string& rawRoleCode,
                                      const std::string& operationType,
                                      const std::string& correlationId,
                                      BookingShipmentStatus status,
                                      std::vector<AffectedObjectChange> affectedObjects,
                                      const std::string& reason,
                                      std::optional<std::string> bookingId = std::nullopt,
                                      std::optional<Booking> booking = std::nullopt,
                                      std::optional<Shipment> shipment = std::nullopt) {
    bool logged = false;
    try {
        logged = auditLog.recordFailure(
            rawRoleCode,
            operationType,
            correlationId,
            std::move(affectedObjects),
            reason);
    } catch (...) {
        logged = false;
    }
    const std::string finalMessage = logged
        ? reason
        : reason + " (audit logging failed - EC-17)";
    return BookingShipmentResult::failure(status,
                                          logged,
                                          std::move(bookingId),
                                          std::move(booking),
                                          std::move(shipment),
                                          finalMessage);
}

// Tách đăng ký Undo Command khỏi AuditLog để lỗi Undo không nuốt AuditLog hay gán nhầm EC-17 (DRY-01).
std::string tryRegisterUndoCommand(UndoService* undoService,
                                   Role role,
                                   std::unique_ptr<IUndoableCommand> command) noexcept {
    if (undoService == nullptr) {
        return {};
    }
    try {
        undoService->registerCommand(role, std::move(command));
        return {};
    } catch (const std::exception& ex) {
        return ex.what();
    } catch (...) {
        return "unknown undo registration exception";
    }
}

BookingShipmentResult finalizeCommittedAudit(
    AuditLog& auditLog,
    const std::string& operationType,
    const std::string& correlationId,
    AuditActionKind actionKind,
    std::vector<AffectedObjectChange> affectedObjects,
    std::string bookingId,
    Booking booking,
    Shipment shipment,
    const std::string& committedPrefix,
    const std::string& successMessage,
    const std::string& undoRegistrationError = {},
    std::optional<std::string> nvctNotification = std::nullopt) {
    bool logged = false;
    std::string postCommitError;
    try {
        logged = auditLog.recordSuccess(
            Role::NVDH,
            operationType,
            correlationId,
            actionKind,
            std::move(affectedObjects));
    } catch (const std::exception& ex) {
        logged = false;
        postCommitError = ex.what();
    } catch (...) {
        logged = false;
        postCommitError = "unknown post-commit exception";
    }

    if (!logged) {
        std::string message = committedPrefix + ", but audit logging failed (EC-17)";
        message += postCommitError.empty() ? "." : (": " + postCommitError);
        if (!undoRegistrationError.empty()) {
            message += " (Warning: undo registration failed: " + undoRegistrationError + ")";
        }
        return BookingShipmentResult::failure(
            BookingShipmentStatus::AuditLogFailed,
            false,
            std::move(bookingId),
            std::move(booking),
            std::move(shipment),
            std::move(message));
    }

    std::string finalSuccessMessage = successMessage;
    if (!undoRegistrationError.empty()) {
        finalSuccessMessage +=
            " (Warning: undo registration failed: " + undoRegistrationError + ")";
    }
    return BookingShipmentResult::success(
        std::move(bookingId),
        std::move(booking),
        std::move(shipment),
        true,
        std::move(finalSuccessMessage),
        std::move(nvctNotification));
}

struct LoadedBookingShipmentPair {
    std::optional<Booking> booking;
    std::optional<Shipment> shipment;
    std::string bookingBeforeSnap;
    std::string shipmentBeforeSnap;
    std::optional<BookingShipmentResult> errorResult;
};

LoadedBookingShipmentPair loadVerifiedBookingShipmentPair(
    const IDataRepository& repository,
    AuditLog& auditLog,
    const std::string& operationType,
    const std::string& correlationId,
    const std::string& id,
    bool includeBookingInAudit) {
    LoadedBookingShipmentPair loaded;
    const Booking* existingBooking = repository.findBookingById(id);
    const Shipment* existingShipment = repository.findShipmentById(id);

    if (existingBooking == nullptr && existingShipment == nullptr) {
        std::vector<AffectedObjectChange> affected;
        if (includeBookingInAudit) {
            affected.emplace_back("Booking", id, "", "");
        }
        affected.emplace_back("Shipment", id, "", "");
        loaded.errorResult = rejectWithAudit(
            auditLog,
            roleToString(Role::NVDH),
            operationType,
            correlationId,
            BookingShipmentStatus::BookingOrShipmentNotFound,
            std::move(affected),
            "Booking and Shipment not found: " + id);
        return loaded;
    }

    if (existingBooking == nullptr || existingShipment == nullptr) {
        std::vector<AffectedObjectChange> affected;
        const std::string bSnap = existingBooking != nullptr ? snapshotBooking(*existingBooking) : "";
        const std::string sSnap = existingShipment != nullptr ? snapshotShipment(*existingShipment) : "";
        if (includeBookingInAudit) {
            affected.emplace_back("Booking", id, bSnap, bSnap);
            affected.emplace_back("Shipment", id, sSnap, sSnap);
        } else {
            affected.emplace_back("Shipment", id, sSnap, sSnap);
        }
        loaded.errorResult = rejectWithAudit(
            auditLog,
            roleToString(Role::NVDH),
            operationType,
            correlationId,
            BookingShipmentStatus::DataInconsistency,
            std::move(affected),
            "Booking and Shipment pair is inconsistent for id: " + id);
        return loaded;
    }

    const std::string bookingBeforeSnap = snapshotBooking(*existingBooking);
    const std::string shipmentBeforeSnap = snapshotShipment(*existingShipment);

    if (!isBookingShipmentPairConsistent(*existingBooking, *existingShipment)) {
        loaded.errorResult = rejectWithAudit(
            auditLog,
            roleToString(Role::NVDH),
            operationType,
            correlationId,
            BookingShipmentStatus::DataInconsistency,
            {
                AffectedObjectChange("Booking", id, bookingBeforeSnap, bookingBeforeSnap),
                AffectedObjectChange("Shipment", id, shipmentBeforeSnap, shipmentBeforeSnap)
            },
            "Booking and Shipment pair metadata or status is inconsistent for id: " + id);
        return loaded;
    }

    loaded.booking.emplace(*existingBooking);
    loaded.shipment.emplace(*existingShipment);
    loaded.bookingBeforeSnap = bookingBeforeSnap;
    loaded.shipmentBeforeSnap = shipmentBeforeSnap;
    return loaded;
}

struct ContainerReleasePlan {
    std::optional<Container> releasedContainer;
    std::string containerBeforeSnap;
    std::string containerAfterSnap;
    std::optional<BookingShipmentResult> errorResult;
};

ContainerReleasePlan prepareContainerRelease(
    const IDataRepository& repository,
    AuditLog& auditLog,
    const std::string& operationType,
    const std::string& correlationId,
    const std::string& shipmentId,
    Shipment& updatedShipment,
    const std::string& shipmentBeforeSnap,
    const std::string* bookingBeforeSnap,
    const char* stageLabel) {
    ContainerReleasePlan plan;
    if (!updatedShipment.getContainerId().has_value()) {
        return plan;
    }

    const std::string linkedContainerId = *updatedShipment.getContainerId();
    const Container* existingContainer = repository.findContainerById(linkedContainerId);
    if (existingContainer == nullptr ||
        !existingContainer->isInUse() ||
        existingContainer->getShipmentId() != shipmentId) {
        std::vector<AffectedObjectChange> affected;
        if (bookingBeforeSnap != nullptr) {
            affected.emplace_back("Booking", shipmentId, *bookingBeforeSnap, *bookingBeforeSnap);
        }
        affected.emplace_back("Shipment", shipmentId, shipmentBeforeSnap, shipmentBeforeSnap);
        const std::string existingContSnap =
            existingContainer != nullptr ? snapshotContainer(*existingContainer) : "";
        affected.emplace_back("Container", linkedContainerId, existingContSnap, existingContSnap);
        plan.errorResult = rejectWithAudit(
            auditLog,
            roleToString(Role::NVDH),
            operationType,
            correlationId,
            BookingShipmentStatus::DataInconsistency,
            std::move(affected),
            std::string("Linked Container is missing or not InUse by this Shipment during ") +
                stageLabel + ": " + linkedContainerId);
        return plan;
    }

    plan.containerBeforeSnap = snapshotContainer(*existingContainer);
    plan.releasedContainer.emplace(*existingContainer);
    plan.releasedContainer->release();
    updatedShipment.detachContainer();
    plan.containerAfterSnap = snapshotContainer(*plan.releasedContainer);
    return plan;
}

} // namespace

// --- BookingShipmentResult ---

BookingShipmentResult::BookingShipmentResult(BookingShipmentStatus status,
                                             bool auditLogged,
                                             std::optional<std::string> bookingId,
                                             std::optional<Booking> booking,
                                             std::optional<Shipment> shipment,
                                             std::string message,
                                             std::optional<std::string> nvctNotification)
    : status_(status),
      auditLogged_(auditLogged),
      bookingId_(std::move(bookingId)),
      booking_(std::move(booking)),
      shipment_(std::move(shipment)),
      message_(std::move(message)),
      nvctNotification_(std::move(nvctNotification)) {}

BookingShipmentResult BookingShipmentResult::success(std::string bookingId,
                                                     Booking booking,
                                                     Shipment shipment,
                                                     bool auditLogged,
                                                     std::string message,
                                                     std::optional<std::string> nvctNotification) {
    std::string cleanBookingId = text::requireIdentifier(bookingId, "bookingId");
    std::string validatedMessage = text::requireNonBlank(message, "message");
    std::optional<std::string> validatedNotification;
    if (nvctNotification.has_value()) {
        validatedNotification = text::requireNonBlank(*nvctNotification, "nvctNotification");
    }
    return BookingShipmentResult(BookingShipmentStatus::Succeeded,
                                 auditLogged,
                                 std::move(cleanBookingId),
                                 std::move(booking),
                                 std::move(shipment),
                                 std::move(validatedMessage),
                                 std::move(validatedNotification));
}

BookingShipmentResult BookingShipmentResult::failure(BookingShipmentStatus status,
                                                     bool auditLogged,
                                                     std::optional<std::string> bookingId,
                                                     std::optional<Booking> booking,
                                                     std::optional<Shipment> shipment,
                                                     std::string message) {
    if (status == BookingShipmentStatus::Succeeded) {
        throw std::invalid_argument(
            "BookingShipmentResult::failure cannot use Succeeded status.");
    }
    std::string validatedMessage = text::requireNonBlank(message, "message");
    return BookingShipmentResult(status,
                                 auditLogged,
                                 std::move(bookingId),
                                 std::move(booking),
                                 std::move(shipment),
                                 std::move(validatedMessage),
                                 std::nullopt);
}

bool BookingShipmentResult::succeeded() const noexcept {
    return status_ == BookingShipmentStatus::Succeeded;
}

BookingShipmentStatus BookingShipmentResult::status() const noexcept {
    return status_;
}

bool BookingShipmentResult::auditLogged() const noexcept {
    return auditLogged_;
}

const std::optional<std::string>& BookingShipmentResult::bookingId() const noexcept {
    return bookingId_;
}

const std::optional<Booking>& BookingShipmentResult::booking() const noexcept {
    return booking_;
}

const std::optional<Shipment>& BookingShipmentResult::shipment() const noexcept {
    return shipment_;
}

const std::string& BookingShipmentResult::message() const noexcept {
    return message_;
}

const std::optional<std::string>& BookingShipmentResult::nvctNotification() const noexcept {
    return nvctNotification_;
}

// --- BookingListResult ---

BookingListResult::BookingListResult(BookingShipmentStatus status,
                                     std::vector<Booking> bookings,
                                     std::string message)
    : status_(status),
      bookings_(std::move(bookings)),
      message_(std::move(message)) {}

BookingListResult BookingListResult::success(std::vector<Booking> bookings,
                                             std::string message) {
    std::string validatedMessage = text::requireNonBlank(message, "message");
    return BookingListResult(BookingShipmentStatus::Succeeded,
                             std::move(bookings),
                             std::move(validatedMessage));
}

BookingListResult BookingListResult::failure(BookingShipmentStatus status,
                                             std::string message) {
    if (status == BookingShipmentStatus::Succeeded) {
        throw std::invalid_argument("BookingListResult::failure cannot use Succeeded status.");
    }
    std::string validatedMessage = text::requireNonBlank(message, "message");
    return BookingListResult(status, {}, std::move(validatedMessage));
}

bool BookingListResult::succeeded() const noexcept {
    return status_ == BookingShipmentStatus::Succeeded;
}

BookingShipmentStatus BookingListResult::status() const noexcept {
    return status_;
}

const std::vector<Booking>& BookingListResult::bookings() const noexcept {
    return bookings_;
}

const std::string& BookingListResult::message() const noexcept {
    return message_;
}

// --- ShipmentListResult ---

ShipmentListResult::ShipmentListResult(BookingShipmentStatus status,
                                       std::vector<Shipment> shipments,
                                       std::string message)
    : status_(status),
      shipments_(std::move(shipments)),
      message_(std::move(message)) {}

ShipmentListResult ShipmentListResult::success(std::vector<Shipment> shipments,
                                               std::string message) {
    std::string validatedMessage = text::requireNonBlank(message, "message");
    return ShipmentListResult(BookingShipmentStatus::Succeeded,
                              std::move(shipments),
                              std::move(validatedMessage));
}

ShipmentListResult ShipmentListResult::failure(BookingShipmentStatus status,
                                               std::string message) {
    if (status == BookingShipmentStatus::Succeeded) {
        throw std::invalid_argument("ShipmentListResult::failure cannot use Succeeded status.");
    }
    std::string validatedMessage = text::requireNonBlank(message, "message");
    return ShipmentListResult(status, {}, std::move(validatedMessage));
}

bool ShipmentListResult::succeeded() const noexcept {
    return status_ == BookingShipmentStatus::Succeeded;
}

BookingShipmentStatus ShipmentListResult::status() const noexcept {
    return status_;
}

const std::vector<Shipment>& ShipmentListResult::shipments() const noexcept {
    return shipments_;
}

const std::string& ShipmentListResult::message() const noexcept {
    return message_;
}

// --- ContainerListResult ---

ContainerListResult::ContainerListResult(BookingShipmentStatus status,
                                         std::vector<Container> containers,
                                         std::string message)
    : status_(status),
      containers_(std::move(containers)),
      message_(std::move(message)) {}

ContainerListResult ContainerListResult::success(std::vector<Container> containers,
                                                 std::string message) {
    std::string validatedMessage = text::requireNonBlank(message, "message");
    return ContainerListResult(BookingShipmentStatus::Succeeded,
                               std::move(containers),
                               std::move(validatedMessage));
}

ContainerListResult ContainerListResult::failure(BookingShipmentStatus status,
                                                 std::string message) {
    if (status == BookingShipmentStatus::Succeeded) {
        throw std::invalid_argument("ContainerListResult::failure cannot use Succeeded status.");
    }
    std::string validatedMessage = text::requireNonBlank(message, "message");
    return ContainerListResult(status, {}, std::move(validatedMessage));
}

bool ContainerListResult::succeeded() const noexcept {
    return status_ == BookingShipmentStatus::Succeeded;
}

BookingShipmentStatus ContainerListResult::status() const noexcept {
    return status_;
}

const std::vector<Container>& ContainerListResult::containers() const noexcept {
    return containers_;
}

const std::string& ContainerListResult::message() const noexcept {
    return message_;
}

// --- BookingShipmentService ---

BookingShipmentService::BookingShipmentService(
    IDataRepository& repository,
    const IClock& clock,
    AuditLog& auditLog,
    CustomerOperationService* customerOperationService,
    UndoService* undoService) noexcept
    : repository_(repository),
      clock_(clock),
      auditLog_(auditLog),
      customerOperationService_(customerOperationService),
      undoService_(undoService) {}

std::string BookingShipmentService::generateUniqueBookingShipmentId() const {
    std::uint64_t maxNumber = 0;

    auto observeId = [&maxNumber](const std::string& id) noexcept {
        if (const auto parsed = parseGeneratedBookingNumber(id); parsed.has_value()) {
            if (*parsed > maxNumber) {
                maxNumber = *parsed;
            }
        }
    };

    for (const Booking* booking : repository_.getAllBookings()) {
        if (booking != nullptr) {
            observeId(booking->getBookingId());
        }
    }
    for (const Shipment* shipment : repository_.getAllShipments()) {
        if (shipment != nullptr) {
            observeId(shipment->getShipmentId());
        }
    }
    for (const CustomerOperation* op : repository_.getAllCustomerOperations()) {
        if (op != nullptr) {
            observeId(op->getBookingId());
        }
    }
    const std::vector<const DebitNote*> debitNotes = repository_.getAllDebitNotes();
    for (const DebitNote* dn : debitNotes) {
        if (dn != nullptr) {
            observeId(dn->shipmentId());
            observeId(dn->debitNoteId());
        }
    }

    std::uint64_t nextNumber = maxNumber;
    while (true) {
        if (nextNumber == std::numeric_limits<std::uint64_t>::max()) {
            throw std::overflow_error("Booking/Shipment ID sequence exhausted.");
        }
        ++nextNumber;
        std::string candidate = formatGeneratedBookingId(nextNumber);
        if (!repository_.existsBooking(candidate) &&
            !repository_.existsShipment(candidate) &&
            !repository_.existsCustomerOperation(candidate) &&
            !repository_.existsDebitNote(candidate) &&
            !hasDebitNoteForShipmentIn(debitNotes, candidate)) {
            return candidate;
        }
    }
}

BookingShipmentResult BookingShipmentService::createBookingAndShipment(
    const std::string& rawRoleCode,
    const std::string& customerId,
    const std::string& shippingLineId,
    const std::string& routeId,
    const DateTime& cutOffTime,
    const std::vector<CargoItem>& cargoItems,
    const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Kiểm tra quyền: chỉ NVDH được tạo Booking + Shipment (C-41, C-44).
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectWithAudit(
            auditLog_,
            rawRoleCode,
            kOpCreateBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Booking", safeAuditObjectId(customerId), "", "")},
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVDH) {
        return rejectWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpCreateBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Booking", safeAuditObjectId(customerId), "", "")},
            "Only NVDH is authorized to create Booking and Shipment.");
    }

    const std::optional<std::string> cleanCustomerId = text::tryNormalizeIdentifier(customerId);
    if (!cleanCustomerId.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCreateBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Customer", "UNKNOWN", "", "")},
            "customerId must not be empty or contain internal whitespace.");
    }

    const std::optional<std::string> cleanLineId = text::tryNormalizeIdentifier(shippingLineId);
    if (!cleanLineId.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCreateBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("ShippingLine", "UNKNOWN", "", "")},
            "shippingLineId must not be empty or contain internal whitespace.");
    }

    const std::optional<std::string> cleanRouteId = text::tryNormalizeIdentifier(routeId);
    if (!cleanRouteId.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCreateBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("ShippingRoute", "UNKNOWN", "", "")},
            "routeId must not be empty or contain internal whitespace.");
    }

    // Kiểm tra chống tràn số tổng giá trị hàng hóa (INT64_MAX) ngay bước validate đầu (P1-14).
    if (hasCargoTotalOverflow(cargoItems)) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCreateBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Booking", *cleanCustomerId, "", "")},
            "Total cargo value overflows INT64_MAX.");
    }

    // Kiểm tra tồn tại Customer (C-05).
    if (repository_.findCustomerById(*cleanCustomerId) == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCreateBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::CustomerNotFound,
            {AffectedObjectChange("Customer", *cleanCustomerId, "", "")},
            "Customer not found: " + *cleanCustomerId);
    }

    // Kiểm tra tồn tại và khớp cặp ShippingLine - ShippingRoute (C-05, C-09).
    const ShippingLine* shippingLine = repository_.findShippingLineById(*cleanLineId);
    if (shippingLine == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCreateBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::TransportNotFound,
            {AffectedObjectChange("ShippingLine", *cleanLineId, "", "")},
            "ShippingLine not found: " + *cleanLineId);
    }

    const ShippingRoute* shippingRoute = repository_.findShippingRouteById(*cleanRouteId);
    if (shippingRoute == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCreateBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::TransportNotFound,
            {AffectedObjectChange("ShippingRoute", *cleanRouteId, "", "")},
            "ShippingRoute not found: " + *cleanRouteId);
    }

    if (!shippingLine->operatesShippingRoute(*cleanRouteId) ||
        !shippingRoute->isOperatedBy(*cleanLineId)) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCreateBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {
                AffectedObjectChange("ShippingLine", *cleanLineId, "", ""),
                AffectedObjectChange("ShippingRoute", *cleanRouteId, "", "")
            },
            "ShippingLine " + *cleanLineId + " does not operate ShippingRoute " + *cleanRouteId + ".");
    }

    // Tự sinh ID đồng bộ bookingId == shipmentId và mốc thời gian từ IClock (C-02, C-07, C-49, EC-3).
    std::string clockError;
    const std::optional<DateTime> nowOpt = tryReadClockNow(clock_, clockError);
    if (!nowOpt.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCreateBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Booking", *cleanCustomerId, "", "")},
            clockError);
    }
    const DateTime now = *nowOpt;
    std::string generatedId;
    try {
        generatedId = generateUniqueBookingShipmentId();
    } catch (const std::exception& ex) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCreateBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::PersistenceFailed,
            {AffectedObjectChange("Booking", "UNKNOWN", "", "")},
            ex.what());
    }

    // Ủy quyền toàn bộ kiểm tra bất biến (cutOffTime > bookingDate, !cargoItems.empty()) cho Entity.
    std::optional<Booking> candidateBooking;
    std::optional<Shipment> candidateShipment;
    try {
        candidateBooking.emplace(generatedId,
                                 *cleanCustomerId,
                                 *cleanLineId,
                                 *cleanRouteId,
                                 now,
                                 cutOffTime,
                                 cargoItems);
        candidateShipment.emplace(generatedId, *cleanLineId, *cleanRouteId, now);
    } catch (const std::invalid_argument& ex) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCreateBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Booking", generatedId, "", "")},
            ex.what());
    }

    const std::string bookingAfterSnap = snapshotBooking(*candidateBooking);
    const std::string shipmentAfterSnap = snapshotShipment(*candidateShipment);

    std::vector<AffectedObjectChange> affectedObjects;
    affectedObjects.emplace_back("Booking", generatedId, "", bookingAfterSnap);
    affectedObjects.emplace_back("Shipment", generatedId, "", shipmentAfterSnap);

    // Ghi nguyên tử trong một TransactionScope; tự động rollback nếu có bất kỳ lỗi nào.
    std::optional<BookingShipmentStatus> syncFailureStatus;
    std::string syncFailureReason;
    try {
        TransactionScope scope(repository_);
        repository_.saveBooking(*candidateBooking);
        repository_.saveShipment(*candidateShipment);

        if (customerOperationService_ != nullptr) {
            const CustomerOperationSyncResult syncResult =
                customerOperationService_->recordOnBookingCreated(
                    roleToString(Role::NVDH),
                    *cleanCustomerId,
                    generatedId,
                    cleanCorrelationId);
            if (!syncResult.succeeded() || !syncResult.auditChange().has_value()) {
                syncFailureStatus = mapCustomerOperationSyncFailure(syncResult.status());
                syncFailureReason = "CustomerOperation sync failed: " + syncResult.message();
            } else {
                affectedObjects.push_back(*syncResult.auditChange());
            }
        }

        if (!syncFailureStatus.has_value()) {
            scope.commit();
        }
    } catch (const std::exception& ex) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCreateBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::PersistenceFailed,
            {
                AffectedObjectChange("Booking", generatedId, "", ""),
                AffectedObjectChange("Shipment", generatedId, "", "")
            },
            std::string("Failed to persist Booking and Shipment: ") + ex.what());
    }

    if (syncFailureStatus.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCreateBookingShipment,
            cleanCorrelationId,
            *syncFailureStatus,
            {
                AffectedObjectChange("Booking", generatedId, "", ""),
                AffectedObjectChange("Shipment", generatedId, "", "")
            },
            syncFailureReason);
    }

    return finalizeCommittedAudit(
        auditLog_,
        kOpCreateBookingShipment,
        cleanCorrelationId,
        AuditActionKind::Create,
        std::move(affectedObjects),
        std::move(generatedId),
        std::move(*candidateBooking),
        std::move(*candidateShipment),
        "Booking and Shipment persisted in repository",
        "Booking and Shipment created successfully.");
}

BookingShipmentResult BookingShipmentService::createBookingAndShipment(
    const std::string& rawRoleCode,
    const std::string& customerId,
    const std::string& shippingLineId,
    const std::string& routeId,
    std::string_view rawCutOffTime,
    const std::vector<RawCargoItemInput>& rawCargoItems,
    const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Kiểm tra quyền TRƯỚC phân tích input để bảo toàn phân quyền và truy vết AuditLog (EC-16, C-43).
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectWithAudit(
            auditLog_,
            rawRoleCode,
            kOpCreateBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Booking", safeAuditObjectId(customerId), "", "")},
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVDH) {
        return rejectWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpCreateBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Booking", safeAuditObjectId(customerId), "", "")},
            "Only NVDH is authorized to create Booking and Shipment.");
    }

    const std::string auditObjId = safeAuditObjectId(customerId);
    std::optional<DateTime> cutOffTime;
    try {
        cutOffTime = DateTime::parse(rawCutOffTime);
    } catch (const std::exception& ex) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCreateBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Booking", auditObjId, "", "")},
            std::string("Invalid cutOffTime format: ") + ex.what());
    }

    if (rawCargoItems.empty()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCreateBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Booking", auditObjId, "", "")},
            "Booking must contain at least one CargoItem.");
    }

    std::vector<CargoItem> cargoItems;
    cargoItems.reserve(rawCargoItems.size());
    for (std::size_t i = 0; i < rawCargoItems.size(); ++i) {
        const RawCargoItemInput& rawItem = rawCargoItems[i];
        const std::optional<std::int64_t> parsedAmount = text::tryParseStrictInt64(rawItem.rawAmount);
        if (!parsedAmount.has_value()) {
            return rejectWithAudit(
                auditLog_,
                roleToString(Role::NVDH),
                kOpCreateBookingShipment,
                cleanCorrelationId,
                BookingShipmentStatus::InvalidInput,
                {AffectedObjectChange("Booking", auditObjId, "", "")},
                "Invalid integer amount for cargo item #" + std::to_string(i + 1) + ".");
        }
        try {
            cargoItems.emplace_back(rawItem.productName, Money(*parsedAmount));
        } catch (const std::invalid_argument& ex) {
            return rejectWithAudit(
                auditLog_,
                roleToString(Role::NVDH),
                kOpCreateBookingShipment,
                cleanCorrelationId,
                BookingShipmentStatus::InvalidInput,
                {AffectedObjectChange("Booking", auditObjId, "", "")},
                std::string("Invalid cargo item #") + std::to_string(i + 1) + ": " + ex.what());
        }
    }

    return createBookingAndShipment(rawRoleCode,
                                    customerId,
                                    shippingLineId,
                                    routeId,
                                    *cutOffTime,
                                    cargoItems,
                                    cleanCorrelationId);
}

BookingShipmentResult BookingShipmentService::assignContainer(
    const std::string& rawRoleCode,
    const std::string& shipmentId,
    const std::string& containerId,
    const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // 1. Kiểm tra quyền: chỉ NVDH được gắn container (C-41, C-46).
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        const std::string existingSnap = snapshotExistingShipmentOrEmpty(repository_, shipmentId);
        return rejectWithAudit(
            auditLog_,
            rawRoleCode,
            kOpAssignContainer,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), existingSnap, existingSnap)},
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVDH) {
        const std::string existingSnap = snapshotExistingShipmentOrEmpty(repository_, shipmentId);
        return rejectWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpAssignContainer,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), existingSnap, existingSnap)},
            "Only NVDH is authorized to assign a container.");
    }

    const std::optional<std::string> cleanShipmentId = text::tryNormalizeIdentifier(shipmentId);
    if (!cleanShipmentId.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAssignContainer,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Shipment", "UNKNOWN", "", "")},
            "shipmentId must not be empty or contain internal whitespace.");
    }

    const std::optional<std::string> cleanContainerId = text::tryNormalizeIdentifier(containerId);
    if (!cleanContainerId.has_value()) {
        const std::string existingSnap = snapshotExistingShipmentOrEmpty(repository_, *cleanShipmentId);
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAssignContainer,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {
                AffectedObjectChange("Shipment", *cleanShipmentId, existingSnap, existingSnap),
                AffectedObjectChange("Container", "UNKNOWN", "", "")
            },
            "containerId must not be empty or contain internal whitespace.");
    }

    // 2. Kiểm tra cặp Booking/Shipment tồn tại và nhất quán.
    LoadedBookingShipmentPair loaded = loadVerifiedBookingShipmentPair(
        repository_, auditLog_, kOpAssignContainer, cleanCorrelationId, *cleanShipmentId, false);
    if (loaded.errorResult.has_value()) {
        return std::move(*loaded.errorResult);
    }

    Booking bookingCopy = std::move(*loaded.booking);
    const std::string shipmentBeforeSnap = std::move(loaded.shipmentBeforeSnap);
    Shipment updatedShipment = std::move(*loaded.shipment);

    const std::string preContainerSnap = snapshotExistingContainerOrEmpty(repository_, *cleanContainerId);

    // 3. Kiểm tra trạng thái BookingIssued, chưa có container và chưa có DebitNote TRƯỚC EC-7.
    if (updatedShipment.getStatus() != ShipmentStatus::BookingIssued) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAssignContainer,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidStateTransition,
            {
                AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap),
                AffectedObjectChange("Container", *cleanContainerId, preContainerSnap, preContainerSnap)
            },
            "Container can only be assigned when Shipment is BookingIssued.");
    }

    if (updatedShipment.getContainerId().has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAssignContainer,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidStateTransition,
            {
                AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap),
                AffectedObjectChange("Container", *cleanContainerId, preContainerSnap, preContainerSnap)
            },
            "Shipment already has an assigned container.");
    }

    if (hasAnyDebitNoteForShipment(repository_, *cleanShipmentId)) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAssignContainer,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidStateTransition,
            {
                AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap),
                AffectedObjectChange("Container", *cleanContainerId, preContainerSnap, preContainerSnap)
            },
            "Cannot assign container because a DebitNote already exists for this Shipment.");
    }

    const ShippingRoute* route = repository_.findShippingRouteById(updatedShipment.getRouteId());
    if (route == nullptr || !route->isOperatedBy(updatedShipment.getShippingLineId())) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAssignContainer,
            cleanCorrelationId,
            BookingShipmentStatus::DataInconsistency,
            {
                AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap),
                AffectedObjectChange("Container", *cleanContainerId, preContainerSnap, preContainerSnap)
            },
            "ShippingRoute missing or not operated by Shipment shippingLineId.");
    }

    // 4. EC-7: Kiểm tra còn vỏ container nào Sẵn sàng trong bãi hay không sau các tiền điều kiện trên.
    if (!hasAnyAvailableContainer(repository_)) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAssignContainer,
            cleanCorrelationId,
            BookingShipmentStatus::NoAvailableContainer,
            {
                AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap),
                AffectedObjectChange("Container", *cleanContainerId, preContainerSnap, preContainerSnap)
            },
            "No available container in yard to allocate (EC-7).");
    }

    // 5. Tìm và xác thực Container cụ thể được chọn (EC-6).
    const Container* existingContainer = repository_.findContainerById(*cleanContainerId);
    if (existingContainer == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAssignContainer,
            cleanCorrelationId,
            BookingShipmentStatus::ContainerNotFound,
            {
                AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap),
                AffectedObjectChange("Container", *cleanContainerId, "", "")
            },
            "Container not found: " + *cleanContainerId);
    }

    const std::string containerBeforeSnap = snapshotContainer(*existingContainer);
    Container updatedContainer = *existingContainer;

    try {
        updatedShipment.assignContainer(*cleanContainerId);
        updatedContainer.allocate(updatedShipment.getRouteId(), *cleanShipmentId);
    } catch (const std::invalid_argument& ex) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAssignContainer,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {
                AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap),
                AffectedObjectChange("Container", *cleanContainerId, containerBeforeSnap, containerBeforeSnap)
            },
            ex.what());
    } catch (const std::logic_error& ex) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAssignContainer,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidStateTransition,
            {
                AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap),
                AffectedObjectChange("Container", *cleanContainerId, containerBeforeSnap, containerBeforeSnap)
            },
            ex.what());
    }

    const std::string shipmentAfterSnap = snapshotShipment(updatedShipment);
    const std::string containerAfterSnap = snapshotContainer(updatedContainer);

    std::vector<AffectedObjectChange> affectedObjects;
    affectedObjects.reserve(2);
    affectedObjects.emplace_back("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentAfterSnap);
    affectedObjects.emplace_back("Container", *cleanContainerId, containerBeforeSnap, containerAfterSnap);

    std::unique_ptr<AllocateContainerCommand> undoCommand;
    try {
        TransactionScope scope(repository_);
        repository_.saveShipment(updatedShipment);
        repository_.saveContainer(updatedContainer);
        if (undoService_ != nullptr) {
            undoCommand = std::make_unique<AllocateContainerCommand>(
                repository_, *cleanShipmentId, *cleanContainerId);
            undoService_->reserveCapacity(Role::NVDH);
        }
        scope.commit();
    } catch (const std::exception& ex) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAssignContainer,
            cleanCorrelationId,
            BookingShipmentStatus::PersistenceFailed,
            {
                AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap),
                AffectedObjectChange("Container", *cleanContainerId, containerBeforeSnap, containerBeforeSnap)
            },
            std::string("Failed to persist container assignment: ") + ex.what());
    }

    const std::string undoError =
        tryRegisterUndoCommand(undoService_, Role::NVDH, std::move(undoCommand));

    return finalizeCommittedAudit(
        auditLog_,
        kOpAssignContainer,
        cleanCorrelationId,
        AuditActionKind::Update,
        std::move(affectedObjects),
        *cleanShipmentId,
        std::move(bookingCopy),
        std::move(updatedShipment),
        "Container assigned in repository",
        "Container assigned to Shipment successfully.",
        undoError);
}

BookingShipmentResult BookingShipmentService::advanceShipmentStatus(
    const std::string& rawRoleCode,
    const std::string& shipmentId,
    ShipmentStatus nextStatus,
    const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Kiểm tra quyền: chỉ NVDH được chuyển trạng thái vận hành Shipment (C-41, C-46).
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        const std::string existingSnap = snapshotExistingShipmentOrEmpty(repository_, shipmentId);
        return rejectWithAudit(
            auditLog_,
            rawRoleCode,
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), existingSnap, existingSnap)},
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVDH) {
        const std::string existingSnap = snapshotExistingShipmentOrEmpty(repository_, shipmentId);
        return rejectWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), existingSnap, existingSnap)},
            "Only NVDH is authorized to advance Shipment status.");
    }

    const std::optional<std::string> cleanShipmentId = text::tryNormalizeIdentifier(shipmentId);
    if (!cleanShipmentId.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Shipment", "UNKNOWN", "", "")},
            "shipmentId must not be empty or contain internal whitespace.");
    }

    if (!isValidShipmentStatus(nextStatus)) {
        const std::string existingSnap = snapshotExistingShipmentOrEmpty(repository_, *cleanShipmentId);
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Shipment", *cleanShipmentId, existingSnap, existingSnap)},
            "Invalid target ShipmentStatus.");
    }

    LoadedBookingShipmentPair loaded = loadVerifiedBookingShipmentPair(
        repository_, auditLog_, kOpAdvanceShipmentStatus, cleanCorrelationId, *cleanShipmentId, false);
    if (loaded.errorResult.has_value()) {
        return std::move(*loaded.errorResult);
    }

    Booking bookingCopy = std::move(*loaded.booking);
    const std::string shipmentBeforeSnap = std::move(loaded.shipmentBeforeSnap);
    Shipment updatedShipment = std::move(*loaded.shipment);

    std::string clockError;
    const std::optional<DateTime> nowOpt = tryReadClockNow(clock_, clockError);
    if (!nowOpt.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap)},
            clockError);
    }
    const DateTime now = *nowOpt;
    try {
        updatedShipment.advanceStatus(nextStatus, now);
    } catch (const std::invalid_argument& ex) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap)},
            ex.what());
    } catch (const std::logic_error& ex) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidStateTransition,
            {AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap)},
            ex.what());
    }

    // Khi hoàn thành lô hàng (Completed), tự động thu hồi vỏ container nếu đang gắn (C-19).
    ContainerReleasePlan releasePlan;
    if (nextStatus == ShipmentStatus::Completed) {
        releasePlan = prepareContainerRelease(
            repository_,
            auditLog_,
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            *cleanShipmentId,
            updatedShipment,
            shipmentBeforeSnap,
            nullptr,
            "completion");
        if (releasePlan.errorResult.has_value()) {
            return std::move(*releasePlan.errorResult);
        }
    }

    const std::string shipmentAfterSnap = snapshotShipment(updatedShipment);

    std::vector<AffectedObjectChange> affectedObjects;
    affectedObjects.emplace_back("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentAfterSnap);
    if (releasePlan.releasedContainer.has_value()) {
        affectedObjects.emplace_back("Container", releasePlan.releasedContainer->getContainerId(),
                                     releasePlan.containerBeforeSnap, releasePlan.containerAfterSnap);
    }

    try {
        TransactionScope scope(repository_);
        repository_.saveShipment(updatedShipment);
        if (releasePlan.releasedContainer.has_value()) {
            repository_.saveContainer(*releasePlan.releasedContainer);
        }
        scope.commit();
    } catch (const std::exception& ex) {
        std::vector<AffectedObjectChange> failedObjects;
        failedObjects.emplace_back("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap);
        if (releasePlan.releasedContainer.has_value()) {
            failedObjects.emplace_back("Container", releasePlan.releasedContainer->getContainerId(),
                                       releasePlan.containerBeforeSnap, releasePlan.containerBeforeSnap);
        }
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            BookingShipmentStatus::PersistenceFailed,
            std::move(failedObjects),
            std::string("Failed to persist Shipment status update: ") + ex.what());
    }

    std::optional<std::string> nvctNotice;
    if (nextStatus == ShipmentStatus::Completed) {
        nvctNotice = "NVCT notification: Shipment " + *cleanShipmentId +
                     " has completed transport and is ready for cost aggregation and Debit Note creation.";
    }

    return finalizeCommittedAudit(
        auditLog_,
        kOpAdvanceShipmentStatus,
        cleanCorrelationId,
        AuditActionKind::Update,
        std::move(affectedObjects),
        *cleanShipmentId,
        std::move(bookingCopy),
        std::move(updatedShipment),
        "Shipment status persisted in repository",
        "Shipment status advanced successfully.",
        {},
        std::move(nvctNotice));
}

BookingShipmentResult BookingShipmentService::advanceShipmentStatus(
    const std::string& rawRoleCode,
    const std::string& shipmentId,
    std::string_view rawNextStatus,
    const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Kiểm tra quyền TRƯỚC phân tích trạng thái để bảo toàn phân quyền và AuditLog (EC-16, C-46).
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        const std::string existingSnap = snapshotExistingShipmentOrEmpty(repository_, shipmentId);
        return rejectWithAudit(
            auditLog_,
            rawRoleCode,
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), existingSnap, existingSnap)},
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVDH) {
        const std::string existingSnap = snapshotExistingShipmentOrEmpty(repository_, shipmentId);
        return rejectWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), existingSnap, existingSnap)},
            "Only NVDH is authorized to advance Shipment status.");
    }

    const std::optional<std::string> cleanShipmentId = text::tryNormalizeIdentifier(shipmentId);
    if (!cleanShipmentId.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Shipment", "UNKNOWN", "", "")},
            "shipmentId must not be empty or contain internal whitespace.");
    }

    const std::optional<ShipmentStatus> parsedStatus = parseShipmentStatus(rawNextStatus);
    if (!parsedStatus.has_value()) {
        const std::string existingSnap = snapshotExistingShipmentOrEmpty(repository_, *cleanShipmentId);
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Shipment", *cleanShipmentId, existingSnap, existingSnap)},
            "Invalid target ShipmentStatus code: " + std::string(rawNextStatus));
    }

    return advanceShipmentStatus(rawRoleCode, *cleanShipmentId, *parsedStatus, cleanCorrelationId);
}

BookingShipmentResult BookingShipmentService::cancelBookingAndShipment(
    const std::string& rawRoleCode,
    const std::string& bookingId,
    const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Kiểm tra quyền: chỉ NVDH được hủy Booking & Shipment (C-41, C-46).
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        const std::string existingSnap = snapshotExistingBookingOrEmpty(repository_, bookingId);
        return rejectWithAudit(
            auditLog_,
            rawRoleCode,
            kOpCancelBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Booking", safeAuditObjectId(bookingId), existingSnap, existingSnap)},
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVDH) {
        const std::string existingSnap = snapshotExistingBookingOrEmpty(repository_, bookingId);
        return rejectWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpCancelBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Booking", safeAuditObjectId(bookingId), existingSnap, existingSnap)},
            "Only NVDH is authorized to cancel Booking and Shipment.");
    }

    const std::optional<std::string> cleanBookingId = text::tryNormalizeIdentifier(bookingId);
    if (!cleanBookingId.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCancelBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Booking", "UNKNOWN", "", "")},
            "bookingId must not be empty or contain internal whitespace.");
    }

    LoadedBookingShipmentPair loaded = loadVerifiedBookingShipmentPair(
        repository_, auditLog_, kOpCancelBookingShipment, cleanCorrelationId, *cleanBookingId, true);
    if (loaded.errorResult.has_value()) {
        return std::move(*loaded.errorResult);
    }

    const std::string bookingBeforeSnap = std::move(loaded.bookingBeforeSnap);
    const std::string shipmentBeforeSnap = std::move(loaded.shipmentBeforeSnap);
    Booking updatedBooking = std::move(*loaded.booking);
    Shipment updatedShipment = std::move(*loaded.shipment);

    if (hasAnyDebitNoteForShipment(repository_, *cleanBookingId)) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCancelBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidStateTransition,
            {
                AffectedObjectChange("Booking", *cleanBookingId, bookingBeforeSnap, bookingBeforeSnap),
                AffectedObjectChange("Shipment", *cleanBookingId, shipmentBeforeSnap, shipmentBeforeSnap)
            },
            "Cannot cancel Booking/Shipment because a DebitNote already exists.");
    }

    // Kiểm tra trạng thái hợp lệ trước khi tra Tariff (EC-4: đã hủy hoặc đã rời cảng).
    if (updatedBooking.getStatus() != BookingStatus::Issued ||
        updatedShipment.getStatus() != ShipmentStatus::BookingIssued) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCancelBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidStateTransition,
            {
                AffectedObjectChange("Booking", *cleanBookingId, bookingBeforeSnap, bookingBeforeSnap),
                AffectedObjectChange("Shipment", *cleanBookingId, shipmentBeforeSnap, shipmentBeforeSnap)
            },
            "Booking and Shipment can only be cancelled from Issued/BookingIssued status.");
    }

    std::string clockError;
    const std::optional<DateTime> nowOpt = tryReadClockNow(clock_, clockError);
    if (!nowOpt.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCancelBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {
                AffectedObjectChange("Booking", *cleanBookingId, bookingBeforeSnap, bookingBeforeSnap),
                AffectedObjectChange("Shipment", *cleanBookingId, shipmentBeforeSnap, shipmentBeforeSnap)
            },
            clockError);
    }
    const DateTime now = *nowOpt;

    if (now < updatedShipment.getCreatedAt()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCancelBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {
                AffectedObjectChange("Booking", *cleanBookingId, bookingBeforeSnap, bookingBeforeSnap),
                AffectedObjectChange("Shipment", *cleanBookingId, shipmentBeforeSnap, shipmentBeforeSnap)
            },
            "cancelledAt must not be earlier than createdAt.");
    }

    // Tự động tra biểu phí hủy duy nhất theo hãng, tuyến và thời điểm hủy qua IClock (C-19A, C-21A, C-25, EC-5).
    std::string tariffError;
    const Tariff* applicableTariff = findUniqueApplicableTariff(
        repository_,
        updatedBooking.getShippingLineId(),
        updatedBooking.getRouteId(),
        now,
        tariffError);
    if (applicableTariff == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCancelBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::TariffNotFound,
            {
                AffectedObjectChange("Booking", *cleanBookingId, bookingBeforeSnap, bookingBeforeSnap),
                AffectedObjectChange("Shipment", *cleanBookingId, shipmentBeforeSnap, shipmentBeforeSnap)
            },
            "Cannot determine cancellation fee (C-19A/C-25): " + tariffError);
    }

    Money cancellationFee(0);
    try {
        cancellationFee = applicableTariff->lookupCancellationFee(
            applicableTariff->getShippingLineId(),
            applicableTariff->getRouteId(),
            now,
            updatedBooking.getCutOffTime());
    } catch (const std::exception& ex) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCancelBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::TariffNotFound,
            {
                AffectedObjectChange("Booking", *cleanBookingId, bookingBeforeSnap, bookingBeforeSnap),
                AffectedObjectChange("Shipment", *cleanBookingId, shipmentBeforeSnap, shipmentBeforeSnap)
            },
            std::string("Cannot determine cancellation fee from Tariff (C-19A/C-25): ") + ex.what());
    }
    if (!(cancellationFee > Money(0))) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCancelBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::TariffNotFound,
            {
                AffectedObjectChange("Booking", *cleanBookingId, bookingBeforeSnap, bookingBeforeSnap),
                AffectedObjectChange("Shipment", *cleanBookingId, shipmentBeforeSnap, shipmentBeforeSnap)
            },
            "Cancellation fee resolved from Tariff must be strictly positive (C-25).");
    }

    try {
        updatedBooking.cancel();
        updatedShipment.cancel(cancellationFee, now);
    } catch (const std::invalid_argument& ex) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCancelBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {
                AffectedObjectChange("Booking", *cleanBookingId, bookingBeforeSnap, bookingBeforeSnap),
                AffectedObjectChange("Shipment", *cleanBookingId, shipmentBeforeSnap, shipmentBeforeSnap)
            },
            ex.what());
    } catch (const std::logic_error& ex) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCancelBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidStateTransition,
            {
                AffectedObjectChange("Booking", *cleanBookingId, bookingBeforeSnap, bookingBeforeSnap),
                AffectedObjectChange("Shipment", *cleanBookingId, shipmentBeforeSnap, shipmentBeforeSnap)
            },
            ex.what());
    }

    // Nếu Shipment đang gắn container, thu hồi container nguyên tử trong cùng giao dịch (C-19).
    ContainerReleasePlan releasePlan = prepareContainerRelease(
        repository_,
        auditLog_,
        kOpCancelBookingShipment,
        cleanCorrelationId,
        *cleanBookingId,
        updatedShipment,
        shipmentBeforeSnap,
        &bookingBeforeSnap,
        "cancellation");
    if (releasePlan.errorResult.has_value()) {
        return std::move(*releasePlan.errorResult);
    }

    const std::string bookingAfterSnap = snapshotBooking(updatedBooking);
    const std::string shipmentAfterSnap = snapshotShipment(updatedShipment);

    std::vector<AffectedObjectChange> affectedObjects;
    affectedObjects.emplace_back("Booking", *cleanBookingId, bookingBeforeSnap, bookingAfterSnap);
    affectedObjects.emplace_back("Shipment", *cleanBookingId, shipmentBeforeSnap, shipmentAfterSnap);
    if (releasePlan.releasedContainer.has_value()) {
        affectedObjects.emplace_back("Container", releasePlan.releasedContainer->getContainerId(),
                                     releasePlan.containerBeforeSnap, releasePlan.containerAfterSnap);
    }

    std::optional<BookingShipmentStatus> syncFailureStatus;
    std::string syncFailureReason;
    try {
        TransactionScope scope(repository_);
        repository_.saveBooking(updatedBooking);
        repository_.saveShipment(updatedShipment);
        if (releasePlan.releasedContainer.has_value()) {
            repository_.saveContainer(*releasePlan.releasedContainer);
        }

        if (customerOperationService_ != nullptr) {
            const CustomerOperationSyncResult syncResult =
                customerOperationService_->updateOnBookingCancelled(
                    roleToString(Role::NVDH),
                    *cleanBookingId,
                    cleanCorrelationId);
            if (!syncResult.succeeded() || !syncResult.auditChange().has_value()) {
                syncFailureStatus = mapCustomerOperationSyncFailure(syncResult.status());
                syncFailureReason = "CustomerOperation sync failed: " + syncResult.message();
            } else {
                affectedObjects.push_back(*syncResult.auditChange());
            }
        }

        if (!syncFailureStatus.has_value()) {
            scope.commit();
        }
    } catch (const std::exception& ex) {
        std::vector<AffectedObjectChange> failedObjects;
        failedObjects.emplace_back("Booking", *cleanBookingId, bookingBeforeSnap, bookingBeforeSnap);
        failedObjects.emplace_back("Shipment", *cleanBookingId, shipmentBeforeSnap, shipmentBeforeSnap);
        if (releasePlan.releasedContainer.has_value()) {
            failedObjects.emplace_back("Container", releasePlan.releasedContainer->getContainerId(),
                                       releasePlan.containerBeforeSnap, releasePlan.containerBeforeSnap);
        }
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCancelBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::PersistenceFailed,
            std::move(failedObjects),
            std::string("Failed to persist cancellation: ") + ex.what());
    }

    if (syncFailureStatus.has_value()) {
        std::vector<AffectedObjectChange> failedObjects;
        failedObjects.emplace_back("Booking", *cleanBookingId, bookingBeforeSnap, bookingBeforeSnap);
        failedObjects.emplace_back("Shipment", *cleanBookingId, shipmentBeforeSnap, shipmentBeforeSnap);
        if (releasePlan.releasedContainer.has_value()) {
            failedObjects.emplace_back("Container", releasePlan.releasedContainer->getContainerId(),
                                       releasePlan.containerBeforeSnap, releasePlan.containerBeforeSnap);
        }
        if (const CustomerOperation* existingOp = repository_.findCustomerOperationById(*cleanBookingId);
            existingOp != nullptr) {
            const std::string opSnap = snapshotCustomerOperation(*existingOp);
            failedObjects.emplace_back("CustomerOperation", *cleanBookingId, opSnap, opSnap);
        }
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCancelBookingShipment,
            cleanCorrelationId,
            *syncFailureStatus,
            std::move(failedObjects),
            syncFailureReason);
    }

    std::string nvctCancelNotice =
        "NVCT notification: Booking/Shipment " + *cleanBookingId +
        " has been cancelled (cancellationFee=" + std::to_string(cancellationFee.getValue()) +
        ") and is ready for Debit Note creation.";

    return finalizeCommittedAudit(
        auditLog_,
        kOpCancelBookingShipment,
        cleanCorrelationId,
        AuditActionKind::Update,
        std::move(affectedObjects),
        *cleanBookingId,
        std::move(updatedBooking),
        std::move(updatedShipment),
        "Booking and Shipment cancelled in repository",
        "Booking and Shipment cancelled successfully.",
        {},
        std::move(nvctCancelNotice));
}

BookingShipmentResult BookingShipmentService::recordSurcharge(
    const std::string& rawRoleCode,
    const std::string& shipmentId,
    SurchargeType surchargeType,
    const std::optional<std::string>& description,
    const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Kiểm tra quyền: chỉ NVDH được ghi nhận phụ phí phát sinh (C-24, C-46, YCTC5).
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        const std::string existingSnap = snapshotExistingShipmentOrEmpty(repository_, shipmentId);
        return rejectWithAudit(
            auditLog_,
            rawRoleCode,
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), existingSnap, existingSnap)},
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVDH) {
        const std::string existingSnap = snapshotExistingShipmentOrEmpty(repository_, shipmentId);
        return rejectWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), existingSnap, existingSnap)},
            "Only NVDH is authorized to record Shipment surcharges.");
    }

    const std::optional<std::string> cleanShipmentId = text::tryNormalizeIdentifier(shipmentId);
    if (!cleanShipmentId.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Shipment", "UNKNOWN", "", "")},
            "shipmentId must not be empty or contain internal whitespace.");
    }

    if (!isValidSurchargeType(surchargeType)) {
        const std::string existingSnap = snapshotExistingShipmentOrEmpty(repository_, *cleanShipmentId);
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Shipment", *cleanShipmentId, existingSnap, existingSnap)},
            "SurchargeType is outside the closed SSOT catalog (THC, SealFee, BillOfLadingFee).");
    }

    LoadedBookingShipmentPair loaded = loadVerifiedBookingShipmentPair(
        repository_, auditLog_, kOpRecordSurcharge, cleanCorrelationId, *cleanShipmentId, false);
    if (loaded.errorResult.has_value()) {
        return std::move(*loaded.errorResult);
    }

    Booking bookingCopy = std::move(*loaded.booking);
    const std::string shipmentBeforeSnap = std::move(loaded.shipmentBeforeSnap);
    Shipment updatedShipment = std::move(*loaded.shipment);

    if (hasAnyDebitNoteForShipment(repository_, *cleanShipmentId)) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidStateTransition,
            {AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap)},
            "Cannot record surcharge because a DebitNote already exists for this Shipment.");
    }

    // Kiểm tra trạng thái Cancelled & trùng loại phụ phí trước khi tra Tariff (C-24).
    if (updatedShipment.getStatus() == ShipmentStatus::Cancelled) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidStateTransition,
            {AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap)},
            "Cannot add surcharge to a Cancelled Shipment.");
    }
    for (const SurchargeRecord& existing : updatedShipment.getSurcharges()) {
        if (existing.getSurchargeType() == surchargeType) {
            return rejectWithAudit(
                auditLog_,
                roleToString(Role::NVDH),
                kOpRecordSurcharge,
                cleanCorrelationId,
                BookingShipmentStatus::InvalidStateTransition,
                {AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap)},
                "Duplicate SurchargeType on the same Shipment.");
        }
    }

    std::string clockError;
    const std::optional<DateTime> nowOpt = tryReadClockNow(clock_, clockError);
    if (!nowOpt.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap)},
            clockError);
    }
    const DateTime now = *nowOpt;

    if (now < updatedShipment.getCreatedAt()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap)},
            "Surcharge recordedAt must not be earlier than Shipment createdAt.");
    }

    // Tự động tra mức phụ phí duy nhất từ Tariff tại thời điểm ghi nhận (C-21A, C-24, C-49).
    std::string tariffError;
    const Tariff* applicableTariff = findUniqueApplicableTariff(
        repository_,
        updatedShipment.getShippingLineId(),
        updatedShipment.getRouteId(),
        now,
        tariffError);
    if (applicableTariff == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::TariffNotFound,
            {AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap)},
            "Cannot determine surcharge amount (C-21A/C-24): " + tariffError);
    }

    Money resolvedAmount(0);
    try {
        resolvedAmount = applicableTariff->lookupSurcharge(
            surchargeType,
            applicableTariff->getShippingLineId(),
            applicableTariff->getRouteId(),
            now);
    } catch (const std::exception& ex) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::TariffNotFound,
            {AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap)},
            std::string("Cannot determine surcharge amount from Tariff (C-21A/C-24): ") + ex.what());
    }
    if (!(resolvedAmount > Money(0))) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::TariffNotFound,
            {AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap)},
            "Surcharge amount resolved from Tariff must be strictly positive (C-24).");
    }

    try {
        const SurchargeRecord record(surchargeType, resolvedAmount, now, description);
        updatedShipment.addSurcharge(record);
    } catch (const std::invalid_argument& ex) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap)},
            ex.what());
    } catch (const std::logic_error& ex) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidStateTransition,
            {AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap)},
            ex.what());
    }

    const std::string shipmentAfterSnap = snapshotShipment(updatedShipment);

    std::vector<AffectedObjectChange> affectedObjects;
    affectedObjects.emplace_back("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentAfterSnap);

    std::unique_ptr<RecordSurchargeCommand> undoCommand;
    try {
        TransactionScope scope(repository_);
        repository_.saveShipment(updatedShipment);
        if (undoService_ != nullptr) {
            undoCommand = std::make_unique<RecordSurchargeCommand>(
                repository_, *cleanShipmentId, surchargeType);
            undoService_->reserveCapacity(Role::NVDH);
        }
        scope.commit();
    } catch (const std::exception& ex) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::PersistenceFailed,
            {AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap)},
            std::string("Failed to persist Shipment surcharge: ") + ex.what());
    }

    const std::string undoError =
        tryRegisterUndoCommand(undoService_, Role::NVDH, std::move(undoCommand));

    return finalizeCommittedAudit(
        auditLog_,
        kOpRecordSurcharge,
        cleanCorrelationId,
        AuditActionKind::Update,
        std::move(affectedObjects),
        *cleanShipmentId,
        std::move(bookingCopy),
        std::move(updatedShipment),
        "Surcharge persisted in repository",
        "Surcharge recorded successfully.",
        undoError);
}

BookingShipmentResult BookingShipmentService::recordSurcharge(
    const std::string& rawRoleCode,
    const std::string& shipmentId,
    std::string_view rawSurchargeTypeCode,
    const std::optional<std::string>& description,
    const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Kiểm tra quyền trước để bảo toàn thứ tự từ chối nhất quán (C-44, C-46).
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        const std::string existingSnap = snapshotExistingShipmentOrEmpty(repository_, shipmentId);
        return rejectWithAudit(
            auditLog_,
            rawRoleCode,
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), existingSnap, existingSnap)},
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVDH) {
        const std::string existingSnap = snapshotExistingShipmentOrEmpty(repository_, shipmentId);
        return rejectWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), existingSnap, existingSnap)},
            "Only NVDH is authorized to record Shipment surcharges.");
    }

    const std::optional<SurchargeType> parsedType = parseSurchargeType(rawSurchargeTypeCode);
    if (!parsedType.has_value()) {
        const std::string existingSnap = snapshotExistingShipmentOrEmpty(repository_, shipmentId);
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), existingSnap, existingSnap)},
            "Unsupported SurchargeType code (only THC, SealFee, BillOfLadingFee are allowed): " +
                std::string(rawSurchargeTypeCode));
    }

    return recordSurcharge(rawRoleCode,
                           shipmentId,
                           *parsedType,
                           description,
                           cleanCorrelationId);
}

BookingShipmentResult BookingShipmentService::findBookingAndShipment(
    const std::string& rawRoleCode,
    const std::string& bookingId,
    const std::string& correlationId) const {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Cả NVDH và NVCT được phép tra cứu chỉ đọc.
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectWithAudit(
            auditLog_,
            rawRoleCode,
            kOpFindBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Booking", safeAuditObjectId(bookingId), "", "")},
            "Invalid or missing role code.");
    }

    const std::optional<std::string> cleanBookingId = text::tryNormalizeIdentifier(bookingId);
    if (!cleanBookingId.has_value()) {
        return BookingShipmentResult::failure(
            BookingShipmentStatus::BookingOrShipmentNotFound,
            false,
            std::nullopt,
            std::nullopt,
            std::nullopt,
            "Booking and Shipment not found for blank or invalid bookingId.");
    }

    const Booking* existingBooking = repository_.findBookingById(*cleanBookingId);
    const Shipment* existingShipment = repository_.findShipmentById(*cleanBookingId);
    if (existingBooking == nullptr && existingShipment == nullptr) {
        return BookingShipmentResult::failure(
            BookingShipmentStatus::BookingOrShipmentNotFound,
            false,
            *cleanBookingId,
            std::nullopt,
            std::nullopt,
            "Booking and Shipment not found: " + *cleanBookingId);
    }
    if (existingBooking == nullptr || existingShipment == nullptr) {
        return BookingShipmentResult::failure(
            BookingShipmentStatus::DataInconsistency,
            false,
            *cleanBookingId,
            existingBooking != nullptr ? std::optional<Booking>(*existingBooking) : std::nullopt,
            existingShipment != nullptr ? std::optional<Shipment>(*existingShipment) : std::nullopt,
            "Booking and Shipment pair is inconsistent for id: " + *cleanBookingId);
    }
    if (!isBookingShipmentPairConsistent(*existingBooking, *existingShipment)) {
        return BookingShipmentResult::failure(
            BookingShipmentStatus::DataInconsistency,
            false,
            *cleanBookingId,
            *existingBooking,
            *existingShipment,
            "Booking and Shipment pair metadata or status is inconsistent for id: " + *cleanBookingId);
    }

    return BookingShipmentResult::success(
        *cleanBookingId,
        *existingBooking,
        *existingShipment,
        false,
        "Booking and Shipment found.");
}

BookingListResult BookingShipmentService::listBookings(
    const std::string& rawRoleCode,
    const std::string& correlationId) const {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        const std::string reason = "Invalid or missing role code.";
        bool logged = false;
        try {
            logged = auditLog_.recordFailure(
                rawRoleCode,
                kOpListBookings,
                cleanCorrelationId,
                {AffectedObjectChange("Booking", "ALL", "", "")},
                reason);
        } catch (...) {
            logged = false;
        }
        return BookingListResult::failure(
            BookingShipmentStatus::Unauthorized,
            logged ? reason : reason + " (audit logging failed - EC-17)");
    }

    std::vector<Booking> result;
    const std::vector<const Booking*> rawBookings = repository_.getAllBookings();
    result.reserve(rawBookings.size());
    for (const Booking* item : rawBookings) {
        if (item != nullptr) {
            result.push_back(*item);
        }
    }

    std::sort(result.begin(), result.end(), [](const Booking& lhs, const Booking& rhs) {
        return lhs.getBookingId() < rhs.getBookingId();
    });

    return BookingListResult::success(std::move(result), "Bookings retrieved successfully.");
}

ShipmentListResult BookingShipmentService::listShipments(
    const std::string& rawRoleCode,
    const std::string& correlationId) const {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        const std::string reason = "Invalid or missing role code.";
        bool logged = false;
        try {
            logged = auditLog_.recordFailure(
                rawRoleCode,
                kOpListShipments,
                cleanCorrelationId,
                {AffectedObjectChange("Shipment", "ALL", "", "")},
                reason);
        } catch (...) {
            logged = false;
        }
        return ShipmentListResult::failure(
            BookingShipmentStatus::Unauthorized,
            logged ? reason : reason + " (audit logging failed - EC-17)");
    }

    std::vector<Shipment> result;
    const std::vector<const Shipment*> rawShipments = repository_.getAllShipments();
    result.reserve(rawShipments.size());
    for (const Shipment* item : rawShipments) {
        if (item != nullptr) {
            result.push_back(*item);
        }
    }

    std::sort(result.begin(), result.end(), [](const Shipment& lhs, const Shipment& rhs) {
        return lhs.getShipmentId() < rhs.getShipmentId();
    });

    return ShipmentListResult::success(std::move(result), "Shipments retrieved successfully.");
}

ContainerListResult BookingShipmentService::listContainers(
    const std::string& rawRoleCode,
    const std::string& correlationId) const {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        const std::string reason = "Invalid or missing role code.";
        bool logged = false;
        try {
            logged = auditLog_.recordFailure(
                rawRoleCode,
                kOpListContainers,
                cleanCorrelationId,
                {AffectedObjectChange("Container", "ALL", "", "")},
                reason);
        } catch (...) {
            logged = false;
        }
        return ContainerListResult::failure(
            BookingShipmentStatus::Unauthorized,
            logged ? reason : reason + " (audit logging failed - EC-17)");
    }

    std::vector<Container> result;
    const std::vector<const Container*> rawContainers = repository_.getAllContainers();
    result.reserve(rawContainers.size());
    for (const Container* item : rawContainers) {
        if (item != nullptr) {
            result.push_back(*item);
        }
    }

    std::sort(result.begin(), result.end(), [](const Container& lhs, const Container& rhs) {
        return lhs.getContainerId() < rhs.getContainerId();
    });

    return ContainerListResult::success(std::move(result), "Containers retrieved successfully.");
}

} // namespace logistics
