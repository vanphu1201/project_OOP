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
#include "domain/transport/Container.h"
#include "domain/transport/ShippingLine.h"
#include "domain/transport/ShippingRoute.h"
#include "domain/undo/UndoService.h"
#include "domain/undo/commands/AllocateContainerCommand.h"
#include "domain/undo/commands/RecordSurchargeCommand.h"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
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

std::string safeAuditObjectId(const std::string& candidate) {
    const std::string trimmed = text::trimAscii(candidate);
    return trimmed.empty() ? "UNKNOWN" : trimmed;
}

std::optional<std::string> tryNormalizeIdentifier(const std::string& value) {
    const std::string trimmed = text::trimAscii(value);
    if (trimmed.empty()) {
        return std::nullopt;
    }
    for (char ch : trimmed) {
        if (text::isAsciiWhitespace(ch)) {
            return std::nullopt;
        }
    }
    return trimmed;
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

std::string formatGeneratedBookingId(std::uint64_t number) {
    std::ostringstream oss;
    oss << kBookingIdPrefix << std::setfill('0') << std::setw(4) << number;
    return oss.str();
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

bool hasAnyDebitNoteForShipment(const IDataRepository& repository,
                                const std::string& shipmentId) {
    for (const DebitNote* dn : repository.getAllDebitNotes()) {
        if (dn != nullptr && dn->shipmentId() == shipmentId) {
            return true;
        }
    }
    return false;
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

} // namespace

// --- BookingShipmentResult ---

BookingShipmentResult::BookingShipmentResult(BookingShipmentStatus status,
                                             bool auditLogged,
                                             std::optional<std::string> bookingId,
                                             std::optional<Booking> booking,
                                             std::optional<Shipment> shipment,
                                             std::string message)
    : status_(status),
      auditLogged_(auditLogged),
      bookingId_(std::move(bookingId)),
      booking_(std::move(booking)),
      shipment_(std::move(shipment)),
      message_(std::move(message)) {}

BookingShipmentResult BookingShipmentResult::success(std::string bookingId,
                                                     Booking booking,
                                                     Shipment shipment,
                                                     bool auditLogged,
                                                     std::string message) {
    std::string cleanBookingId = text::requireIdentifier(bookingId, "bookingId");
    std::string validatedMessage = text::requireNonBlank(message, "message");
    return BookingShipmentResult(BookingShipmentStatus::Succeeded,
                                 auditLogged,
                                 std::move(cleanBookingId),
                                 std::move(booking),
                                 std::move(shipment),
                                 std::move(validatedMessage));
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
                                 std::move(validatedMessage));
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
    for (const DebitNote* dn : repository_.getAllDebitNotes()) {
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
            !hasAnyDebitNoteForShipment(repository_, candidate)) {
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

    const std::optional<std::string> cleanCustomerId = tryNormalizeIdentifier(customerId);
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

    const std::optional<std::string> cleanLineId = tryNormalizeIdentifier(shippingLineId);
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

    const std::optional<std::string> cleanRouteId = tryNormalizeIdentifier(routeId);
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

    // Tự sinh ID đồng bộ bookingId == shipmentId và mốc thời gian từ IClock (C-02, C-07, C-49).
    const DateTime now = clock_.now();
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
        (void)candidateBooking->calculateTotalCargoValue();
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
    } catch (const std::overflow_error& ex) {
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

    bool logged = false;
    std::string postCommitError;
    try {
        logged = auditLog_.recordSuccess(
            Role::NVDH,
            kOpCreateBookingShipment,
            cleanCorrelationId,
            AuditActionKind::Create,
            std::move(affectedObjects));
    } catch (const std::exception& ex) {
        logged = false;
        postCommitError = ex.what();
    } catch (...) {
        logged = false;
        postCommitError = "unknown post-commit exception";
    }
    if (!logged) {
        std::string message =
            "Booking and Shipment persisted in repository, but audit logging failed (EC-17)";
        message += postCommitError.empty() ? "." : (": " + postCommitError);
        return BookingShipmentResult::failure(
            BookingShipmentStatus::AuditLogFailed,
            false,
            generatedId,
            std::move(*candidateBooking),
            std::move(*candidateShipment),
            std::move(message));
    }

    return BookingShipmentResult::success(
        generatedId,
        std::move(*candidateBooking),
        std::move(*candidateShipment),
        true,
        "Booking and Shipment created successfully.");
}

BookingShipmentResult BookingShipmentService::assignContainer(
    const std::string& rawRoleCode,
    const std::string& shipmentId,
    const std::string& containerId,
    const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Kiểm tra quyền: chỉ NVDH được gắn container (C-41).
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectWithAudit(
            auditLog_,
            rawRoleCode,
            kOpAssignContainer,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), "", "")},
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVDH) {
        return rejectWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpAssignContainer,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), "", "")},
            "Only NVDH is authorized to assign a container.");
    }

    const std::optional<std::string> cleanShipmentId = tryNormalizeIdentifier(shipmentId);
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

    const std::optional<std::string> cleanContainerId = tryNormalizeIdentifier(containerId);
    if (!cleanContainerId.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAssignContainer,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Container", "UNKNOWN", "", "")},
            "containerId must not be empty or contain internal whitespace.");
    }

    const Booking* existingBooking = repository_.findBookingById(*cleanShipmentId);
    const Shipment* existingShipment = repository_.findShipmentById(*cleanShipmentId);
    if (existingBooking == nullptr && existingShipment == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAssignContainer,
            cleanCorrelationId,
            BookingShipmentStatus::BookingOrShipmentNotFound,
            {AffectedObjectChange("Shipment", *cleanShipmentId, "", "")},
            "Booking and Shipment not found: " + *cleanShipmentId);
    }
    if (existingBooking == nullptr || existingShipment == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAssignContainer,
            cleanCorrelationId,
            BookingShipmentStatus::DataInconsistency,
            {AffectedObjectChange("Shipment", *cleanShipmentId, "", "")},
            "Booking and Shipment pair is inconsistent for id: " + *cleanShipmentId);
    }

    const Booking bookingCopy = *existingBooking;
    const std::string shipmentBeforeSnap = snapshotShipment(*existingShipment);
    Shipment updatedShipment = *existingShipment;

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
                AffectedObjectChange("Container", *cleanContainerId, containerBeforeSnap, containerBeforeSnap)
            },
            "ShippingRoute missing or not operated by Shipment shippingLineId.");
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
                AffectedObjectChange("Container", *cleanContainerId, containerBeforeSnap, containerBeforeSnap)
            },
            "Cannot assign container because a DebitNote already exists for this Shipment.");
    }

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

    bool logged = false;
    std::string postCommitError;
    try {
        if (undoService_ != nullptr) {
            undoService_->registerCommand(Role::NVDH, std::move(undoCommand));
        }
        std::vector<AffectedObjectChange> affectedObjects;
        affectedObjects.reserve(2);
        affectedObjects.emplace_back("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentAfterSnap);
        affectedObjects.emplace_back("Container", *cleanContainerId, containerBeforeSnap, containerAfterSnap);
        logged = auditLog_.recordSuccess(
            Role::NVDH,
            kOpAssignContainer,
            cleanCorrelationId,
            AuditActionKind::Update,
            std::move(affectedObjects));
    } catch (const std::exception& ex) {
        logged = false;
        postCommitError = ex.what();
    } catch (...) {
        logged = false;
        postCommitError = "unknown post-commit exception";
    }
    if (!logged) {
        std::string message =
            "Container assigned in repository, but audit logging failed (EC-17)";
        message += postCommitError.empty() ? "." : (": " + postCommitError);
        return BookingShipmentResult::failure(
            BookingShipmentStatus::AuditLogFailed,
            false,
            *cleanShipmentId,
            bookingCopy,
            std::move(updatedShipment),
            std::move(message));
    }

    return BookingShipmentResult::success(
        *cleanShipmentId,
        bookingCopy,
        std::move(updatedShipment),
        true,
        "Container assigned to Shipment successfully.");
}

BookingShipmentResult BookingShipmentService::advanceShipmentStatus(
    const std::string& rawRoleCode,
    const std::string& shipmentId,
    ShipmentStatus nextStatus,
    const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Kiểm tra quyền: chỉ NVDH được chuyển trạng thái vận hành Shipment.
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectWithAudit(
            auditLog_,
            rawRoleCode,
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), "", "")},
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVDH) {
        return rejectWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), "", "")},
            "Only NVDH is authorized to advance Shipment status.");
    }

    const std::optional<std::string> cleanShipmentId = tryNormalizeIdentifier(shipmentId);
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
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Shipment", *cleanShipmentId, "", "")},
            "Invalid target ShipmentStatus.");
    }

    const Booking* existingBooking = repository_.findBookingById(*cleanShipmentId);
    const Shipment* existingShipment = repository_.findShipmentById(*cleanShipmentId);
    if (existingBooking == nullptr && existingShipment == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            BookingShipmentStatus::BookingOrShipmentNotFound,
            {AffectedObjectChange("Shipment", *cleanShipmentId, "", "")},
            "Booking and Shipment not found: " + *cleanShipmentId);
    }
    if (existingBooking == nullptr || existingShipment == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            BookingShipmentStatus::DataInconsistency,
            {AffectedObjectChange("Shipment", *cleanShipmentId, "", "")},
            "Booking and Shipment pair is inconsistent for id: " + *cleanShipmentId);
    }

    const Booking bookingCopy = *existingBooking;
    const std::string shipmentBeforeSnap = snapshotShipment(*existingShipment);
    Shipment updatedShipment = *existingShipment;

    const DateTime now = clock_.now();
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
    std::optional<Container> releasedContainer;
    std::string containerBeforeSnap;
    std::string containerAfterSnap;
    if (nextStatus == ShipmentStatus::Completed && updatedShipment.getContainerId().has_value()) {
        const std::string linkedContainerId = *updatedShipment.getContainerId();
        const Container* existingContainer = repository_.findContainerById(linkedContainerId);
        if (existingContainer == nullptr ||
            !existingContainer->isInUse() ||
            existingContainer->getShipmentId() != *cleanShipmentId) {
            return rejectWithAudit(
                auditLog_,
                roleToString(Role::NVDH),
                kOpAdvanceShipmentStatus,
                cleanCorrelationId,
                BookingShipmentStatus::DataInconsistency,
                {
                    AffectedObjectChange("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap),
                    AffectedObjectChange("Container", linkedContainerId,
                                         existingContainer != nullptr ? snapshotContainer(*existingContainer) : "",
                                         existingContainer != nullptr ? snapshotContainer(*existingContainer) : "")
                },
                "Linked Container is missing or not InUse by this Shipment during completion: " +
                    linkedContainerId);
        }

        containerBeforeSnap = snapshotContainer(*existingContainer);
        releasedContainer.emplace(*existingContainer);
        releasedContainer->release();
        updatedShipment.detachContainer();
        containerAfterSnap = snapshotContainer(*releasedContainer);
    }

    const std::string shipmentAfterSnap = snapshotShipment(updatedShipment);

    try {
        TransactionScope scope(repository_);
        repository_.saveShipment(updatedShipment);
        if (releasedContainer.has_value()) {
            repository_.saveContainer(*releasedContainer);
        }
        scope.commit();
    } catch (const std::exception& ex) {
        std::vector<AffectedObjectChange> failedObjects;
        failedObjects.emplace_back("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentBeforeSnap);
        if (releasedContainer.has_value()) {
            failedObjects.emplace_back("Container", releasedContainer->getContainerId(),
                                       containerBeforeSnap, containerBeforeSnap);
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

    bool logged = false;
    std::string postCommitError;
    try {
        std::vector<AffectedObjectChange> affectedObjects;
        affectedObjects.emplace_back("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentAfterSnap);
        if (releasedContainer.has_value()) {
            affectedObjects.emplace_back("Container", releasedContainer->getContainerId(),
                                         containerBeforeSnap, containerAfterSnap);
        }
        logged = auditLog_.recordSuccess(
            Role::NVDH,
            kOpAdvanceShipmentStatus,
            cleanCorrelationId,
            AuditActionKind::Update,
            std::move(affectedObjects));
    } catch (const std::exception& ex) {
        logged = false;
        postCommitError = ex.what();
    } catch (...) {
        logged = false;
        postCommitError = "unknown post-commit exception";
    }
    if (!logged) {
        std::string message =
            "Shipment status persisted in repository, but audit logging failed (EC-17)";
        message += postCommitError.empty() ? "." : (": " + postCommitError);
        return BookingShipmentResult::failure(
            BookingShipmentStatus::AuditLogFailed,
            false,
            *cleanShipmentId,
            bookingCopy,
            std::move(updatedShipment),
            std::move(message));
    }

    return BookingShipmentResult::success(
        *cleanShipmentId,
        bookingCopy,
        std::move(updatedShipment),
        true,
        "Shipment status advanced successfully.");
}

BookingShipmentResult BookingShipmentService::cancelBookingAndShipment(
    const std::string& rawRoleCode,
    const std::string& bookingId,
    const Money& cancellationFee,
    const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Kiểm tra quyền: chỉ NVDH được hủy Booking & Shipment.
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectWithAudit(
            auditLog_,
            rawRoleCode,
            kOpCancelBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Booking", safeAuditObjectId(bookingId), "", "")},
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVDH) {
        return rejectWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpCancelBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Booking", safeAuditObjectId(bookingId), "", "")},
            "Only NVDH is authorized to cancel Booking and Shipment.");
    }

    const std::optional<std::string> cleanBookingId = tryNormalizeIdentifier(bookingId);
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

    const Booking* existingBooking = repository_.findBookingById(*cleanBookingId);
    const Shipment* existingShipment = repository_.findShipmentById(*cleanBookingId);
    if (existingBooking == nullptr && existingShipment == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCancelBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::BookingOrShipmentNotFound,
            {
                AffectedObjectChange("Booking", *cleanBookingId, "", ""),
                AffectedObjectChange("Shipment", *cleanBookingId, "", "")
            },
            "Booking and Shipment not found: " + *cleanBookingId);
    }
    if (existingBooking == nullptr || existingShipment == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCancelBookingShipment,
            cleanCorrelationId,
            BookingShipmentStatus::DataInconsistency,
            {
                AffectedObjectChange("Booking", *cleanBookingId,
                                     existingBooking != nullptr ? snapshotBooking(*existingBooking) : "",
                                     existingBooking != nullptr ? snapshotBooking(*existingBooking) : ""),
                AffectedObjectChange("Shipment", *cleanBookingId,
                                     existingShipment != nullptr ? snapshotShipment(*existingShipment) : "",
                                     existingShipment != nullptr ? snapshotShipment(*existingShipment) : "")
            },
            "Booking and Shipment pair is inconsistent for id: " + *cleanBookingId);
    }

    const std::string bookingBeforeSnap = snapshotBooking(*existingBooking);
    const std::string shipmentBeforeSnap = snapshotShipment(*existingShipment);
    Booking updatedBooking = *existingBooking;
    Shipment updatedShipment = *existingShipment;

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

    const DateTime now = clock_.now();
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
    std::optional<Container> releasedContainer;
    std::string containerBeforeSnap;
    std::string containerAfterSnap;
    if (updatedShipment.getContainerId().has_value()) {
        const std::string linkedContainerId = *updatedShipment.getContainerId();
        const Container* existingContainer = repository_.findContainerById(linkedContainerId);
        if (existingContainer == nullptr ||
            !existingContainer->isInUse() ||
            existingContainer->getShipmentId() != *cleanBookingId) {
            return rejectWithAudit(
                auditLog_,
                roleToString(Role::NVDH),
                kOpCancelBookingShipment,
                cleanCorrelationId,
                BookingShipmentStatus::DataInconsistency,
                {
                    AffectedObjectChange("Booking", *cleanBookingId, bookingBeforeSnap, bookingBeforeSnap),
                    AffectedObjectChange("Shipment", *cleanBookingId, shipmentBeforeSnap, shipmentBeforeSnap),
                    AffectedObjectChange("Container", linkedContainerId,
                                         existingContainer != nullptr ? snapshotContainer(*existingContainer) : "",
                                         existingContainer != nullptr ? snapshotContainer(*existingContainer) : "")
                },
                "Linked Container is missing or not InUse by this Shipment during cancellation: " +
                    linkedContainerId);
        }

        containerBeforeSnap = snapshotContainer(*existingContainer);
        releasedContainer.emplace(*existingContainer);
        releasedContainer->release();
        updatedShipment.detachContainer();
        containerAfterSnap = snapshotContainer(*releasedContainer);
    }

    const std::string bookingAfterSnap = snapshotBooking(updatedBooking);
    const std::string shipmentAfterSnap = snapshotShipment(updatedShipment);

    std::vector<AffectedObjectChange> affectedObjects;
    affectedObjects.emplace_back("Booking", *cleanBookingId, bookingBeforeSnap, bookingAfterSnap);
    affectedObjects.emplace_back("Shipment", *cleanBookingId, shipmentBeforeSnap, shipmentAfterSnap);
    if (releasedContainer.has_value()) {
        affectedObjects.emplace_back("Container", releasedContainer->getContainerId(),
                                     containerBeforeSnap, containerAfterSnap);
    }

    std::optional<BookingShipmentStatus> syncFailureStatus;
    std::string syncFailureReason;
    try {
        TransactionScope scope(repository_);
        repository_.saveBooking(updatedBooking);
        repository_.saveShipment(updatedShipment);
        if (releasedContainer.has_value()) {
            repository_.saveContainer(*releasedContainer);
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
        if (releasedContainer.has_value()) {
            failedObjects.emplace_back("Container", releasedContainer->getContainerId(),
                                       containerBeforeSnap, containerBeforeSnap);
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
        if (releasedContainer.has_value()) {
            failedObjects.emplace_back("Container", releasedContainer->getContainerId(),
                                       containerBeforeSnap, containerBeforeSnap);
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

    bool logged = false;
    std::string postCommitError;
    try {
        logged = auditLog_.recordSuccess(
            Role::NVDH,
            kOpCancelBookingShipment,
            cleanCorrelationId,
            AuditActionKind::Update,
            std::move(affectedObjects));
    } catch (const std::exception& ex) {
        logged = false;
        postCommitError = ex.what();
    } catch (...) {
        logged = false;
        postCommitError = "unknown post-commit exception";
    }
    if (!logged) {
        std::string message =
            "Booking and Shipment cancelled in repository, but audit logging failed (EC-17)";
        message += postCommitError.empty() ? "." : (": " + postCommitError);
        return BookingShipmentResult::failure(
            BookingShipmentStatus::AuditLogFailed,
            false,
            *cleanBookingId,
            std::move(updatedBooking),
            std::move(updatedShipment),
            std::move(message));
    }

    return BookingShipmentResult::success(
        *cleanBookingId,
        std::move(updatedBooking),
        std::move(updatedShipment),
        true,
        "Booking and Shipment cancelled successfully.");
}

BookingShipmentResult BookingShipmentService::recordSurcharge(
    const std::string& rawRoleCode,
    const std::string& shipmentId,
    SurchargeType surchargeType,
    const Money& amount,
    const std::optional<std::string>& description,
    const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Kiểm tra quyền: chỉ NVDH được ghi nhận phụ phí phát sinh (C-24, YCTC5).
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectWithAudit(
            auditLog_,
            rawRoleCode,
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), "", "")},
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVDH) {
        return rejectWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), "", "")},
            "Only NVDH is authorized to record Shipment surcharges.");
    }

    const std::optional<std::string> cleanShipmentId = tryNormalizeIdentifier(shipmentId);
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
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Shipment", *cleanShipmentId, "", "")},
            "SurchargeType is outside the closed SSOT catalog (THC, SealFee, BillOfLadingFee).");
    }

    const Booking* existingBooking = repository_.findBookingById(*cleanShipmentId);
    const Shipment* existingShipment = repository_.findShipmentById(*cleanShipmentId);
    if (existingBooking == nullptr && existingShipment == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::BookingOrShipmentNotFound,
            {AffectedObjectChange("Shipment", *cleanShipmentId, "", "")},
            "Booking and Shipment not found: " + *cleanShipmentId);
    }
    if (existingBooking == nullptr || existingShipment == nullptr) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::DataInconsistency,
            {AffectedObjectChange("Shipment", *cleanShipmentId, "", "")},
            "Booking and Shipment pair is inconsistent for id: " + *cleanShipmentId);
    }

    const Booking bookingCopy = *existingBooking;
    const std::string shipmentBeforeSnap = snapshotShipment(*existingShipment);
    Shipment updatedShipment = *existingShipment;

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

    const DateTime now = clock_.now();
    try {
        const SurchargeRecord record(surchargeType, amount, now, description);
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

    bool logged = false;
    std::string postCommitError;
    try {
        if (undoService_ != nullptr) {
            undoService_->registerCommand(Role::NVDH, std::move(undoCommand));
        }
        std::vector<AffectedObjectChange> affectedObjects;
        affectedObjects.emplace_back("Shipment", *cleanShipmentId, shipmentBeforeSnap, shipmentAfterSnap);
        logged = auditLog_.recordSuccess(
            Role::NVDH,
            kOpRecordSurcharge,
            cleanCorrelationId,
            AuditActionKind::Update,
            std::move(affectedObjects));
    } catch (const std::exception& ex) {
        logged = false;
        postCommitError = ex.what();
    } catch (...) {
        logged = false;
        postCommitError = "unknown post-commit exception";
    }
    if (!logged) {
        std::string message =
            "Surcharge persisted in repository, but audit logging failed (EC-17)";
        message += postCommitError.empty() ? "." : (": " + postCommitError);
        return BookingShipmentResult::failure(
            BookingShipmentStatus::AuditLogFailed,
            false,
            *cleanShipmentId,
            bookingCopy,
            std::move(updatedShipment),
            std::move(message));
    }

    return BookingShipmentResult::success(
        *cleanShipmentId,
        bookingCopy,
        std::move(updatedShipment),
        true,
        "Surcharge recorded successfully.");
}

BookingShipmentResult BookingShipmentService::recordSurcharge(
    const std::string& rawRoleCode,
    const std::string& shipmentId,
    std::string_view rawSurchargeTypeCode,
    const Money& amount,
    const std::optional<std::string>& description,
    const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Kiểm tra quyền trước để bảo toàn thứ tự từ chối nhất quán (C-44).
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectWithAudit(
            auditLog_,
            rawRoleCode,
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), "", "")},
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVDH) {
        return rejectWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::Unauthorized,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), "", "")},
            "Only NVDH is authorized to record Shipment surcharges.");
    }

    const std::optional<SurchargeType> parsedType = parseSurchargeType(rawSurchargeTypeCode);
    if (!parsedType.has_value()) {
        return rejectWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpRecordSurcharge,
            cleanCorrelationId,
            BookingShipmentStatus::InvalidInput,
            {AffectedObjectChange("Shipment", safeAuditObjectId(shipmentId), "", "")},
            "Unsupported SurchargeType code (only THC, SealFee, BillOfLadingFee are allowed): " +
                std::string(rawSurchargeTypeCode));
    }

    return recordSurcharge(rawRoleCode,
                           shipmentId,
                           *parsedType,
                           amount,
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

    const std::optional<std::string> cleanBookingId = tryNormalizeIdentifier(bookingId);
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

} // namespace logistics
