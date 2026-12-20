#pragma once

#include "domain/audit/AuditLog.h"
#include "domain/booking/Booking.h"
#include "domain/booking/CargoItem.h"
#include "domain/booking/Shipment.h"
#include "domain/booking/ShipmentStatus.h"
#include "domain/booking/SurchargeType.h"
#include "domain/common/DateTime.h"
#include "domain/fees/Money.h"
#include "domain/interfaces/IClock.h"
#include "domain/interfaces/IDataRepository.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace logistics {

class CustomerOperationService;
class UndoService;

// Tập trạng thái kết quả của các thao tác điều phối Booking & Shipment
// (C-02..C-09, C-13..C-19, C-23..C-25, C-27, C-41..C-49, EC-1..EC-8, EC-17, YCTC5).
enum class BookingShipmentStatus {
    Succeeded,
    Unauthorized,
    InvalidInput,
    CustomerNotFound,
    TransportNotFound,
    BookingOrShipmentNotFound,
    ContainerNotFound,
    InvalidStateTransition,
    DataInconsistency,
    PersistenceFailed,
    AuditLogFailed
};

// Value Object: BookingShipmentResult
// Invariants:
// - Constructor private; chỉ khởi tạo qua static factory methods.
// - succeeded() chỉ trả về true khi status_ == BookingShipmentStatus::Succeeded.
// - Không bao giờ báo thành công nếu ghi AuditLog thất bại (EC-17 -> AuditLogFailed).
// - Đóng gói bản sao theo giá trị (Booking / Shipment), tuyệt đối không lộ con trỏ nội bộ.
// - Bất biến hoàn toàn sau khi khởi tạo; không lộ setter.
class BookingShipmentResult {
public:
    static BookingShipmentResult success(std::string bookingId,
                                         Booking booking,
                                         Shipment shipment,
                                         bool auditLogged,
                                         std::string message);

    static BookingShipmentResult failure(BookingShipmentStatus status,
                                         bool auditLogged,
                                         std::optional<std::string> bookingId,
                                         std::optional<Booking> booking,
                                         std::optional<Shipment> shipment,
                                         std::string message);

    bool succeeded() const noexcept;
    BookingShipmentStatus status() const noexcept;
    bool auditLogged() const noexcept;
    const std::optional<std::string>& bookingId() const noexcept;
    const std::optional<Booking>& booking() const noexcept;
    const std::optional<Shipment>& shipment() const noexcept;
    const std::string& message() const noexcept;

private:
    BookingShipmentResult(BookingShipmentStatus status,
                          bool auditLogged,
                          std::optional<std::string> bookingId,
                          std::optional<Booking> booking,
                          std::optional<Shipment> shipment,
                          std::string message);

    BookingShipmentStatus status_;
    bool auditLogged_;
    std::optional<std::string> bookingId_;
    std::optional<Booking> booking_;
    std::optional<Shipment> shipment_;
    std::string message_;
};

// Value Object: BookingListResult
// Đóng gói danh sách Booking trả về theo giá trị (đã sắp xếp theo bookingId).
class BookingListResult {
public:
    static BookingListResult success(std::vector<Booking> bookings,
                                     std::string message);

    static BookingListResult failure(BookingShipmentStatus status,
                                     std::string message);

    bool succeeded() const noexcept;
    BookingShipmentStatus status() const noexcept;
    const std::vector<Booking>& bookings() const noexcept;
    const std::string& message() const noexcept;

private:
    BookingListResult(BookingShipmentStatus status,
                      std::vector<Booking> bookings,
                      std::string message);

    BookingShipmentStatus status_;
    std::vector<Booking> bookings_;
    std::string message_;
};

// Value Object: ShipmentListResult
// Đóng gói danh sách Shipment trả về theo giá trị (đã sắp xếp theo shipmentId).
class ShipmentListResult {
public:
    static ShipmentListResult success(std::vector<Shipment> shipments,
                                      std::string message);

    static ShipmentListResult failure(BookingShipmentStatus status,
                                      std::string message);

    bool succeeded() const noexcept;
    BookingShipmentStatus status() const noexcept;
    const std::vector<Shipment>& shipments() const noexcept;
    const std::string& message() const noexcept;

private:
    ShipmentListResult(BookingShipmentStatus status,
                       std::vector<Shipment> shipments,
                       std::string message);

    BookingShipmentStatus status_;
    std::vector<Shipment> shipments_;
    std::string message_;
};

// Service: BookingShipmentService (Domain Core — phân hệ Booking)
// Invariants:
// - Phụ thuộc quan sát (không sở hữu): IDataRepository&, const IClock&, AuditLog&,
//   cùng các dịch vụ cộng tác tùy chọn CustomerOperationService* và UndoService*.
// - Không phụ thuộc I/O (<fstream>), đồng hồ hệ điều hành hay tầng Infrastructure/Presentation.
// - Cấm Copy/Move (= delete) để duy trì tham chiếu dịch vụ ổn định.
// - Tự sinh mã định danh đồng bộ bookingId == shipmentId (tránh trùng dữ liệu hiện có trong kho).
// - Phân quyền: chỉ NVDH được thực hiện thao tác ghi (tạo, gắn container, chuyển trạng thái,
//   hủy, ghi nhận phụ phí); cả NVDH và NVCT được tra cứu chỉ đọc.
// - Mọi thao tác ghi được bọc trong một giao dịch nguyên tử (TransactionScope); khi xảy ra lỗi
//   (lưu trữ, đồng bộ CustomerOperation, dự phòng Undo) đều tự động rollback sạch.
// - Ghi AuditLog cho mọi thao tác thành công và bị từ chối; không báo thành công nếu ghi AuditLog
//   thất bại (EC-17).
class BookingShipmentService {
public:
    BookingShipmentService(IDataRepository& repository,
                           const IClock& clock,
                           AuditLog& auditLog,
                           CustomerOperationService* customerOperationService = nullptr,
                           UndoService* undoService = nullptr) noexcept;

    BookingShipmentService(const BookingShipmentService&) = delete;
    BookingShipmentService& operator=(const BookingShipmentService&) = delete;
    BookingShipmentService(BookingShipmentService&&) = delete;
    BookingShipmentService& operator=(BookingShipmentService&&) = delete;

    // Tạo đồng thời Booking và Shipment với mã tự sinh đồng bộ bookingId == shipmentId (chỉ NVDH).
    // Nếu customerOperationService_ được cấu hình, đồng bộ CustomerOperation trong cùng giao dịch.
    BookingShipmentResult createBookingAndShipment(
        const std::string& rawRoleCode,
        const std::string& customerId,
        const std::string& shippingLineId,
        const std::string& routeId,
        const DateTime& cutOffTime,
        const std::vector<CargoItem>& cargoItems,
        const std::string& correlationId = "CREATE_BOOKING_SHIPMENT");

    // Gắn vỏ container Available vào Shipment ở trạng thái BookingIssued (chỉ NVDH).
    // Nếu undoService_ được cấu hình, đăng ký AllocateContainerCommand sau khi commit thành công.
    BookingShipmentResult assignContainer(
        const std::string& rawRoleCode,
        const std::string& shipmentId,
        const std::string& containerId,
        const std::string& correlationId = "ASSIGN_CONTAINER");

    // Chuyển trạng thái tuần tự một chiều BookingIssued -> InTransit -> ArrivedAtPort -> Completed (chỉ NVDH).
    // Khi chuyển sang Completed và có container gắn kèm, tự động thu hồi container nguyên tử (C-19).
    BookingShipmentResult advanceShipmentStatus(
        const std::string& rawRoleCode,
        const std::string& shipmentId,
        ShipmentStatus nextStatus,
        const std::string& correlationId = "ADVANCE_SHIPMENT_STATUS");

    // Hủy đồng bộ Booking và Shipment từ trạng thái BookingIssued với phí hủy > 0 (chỉ NVDH).
    // Tự động thu hồi container nếu đang gắn và đồng bộ CustomerOperation nếu được cấu hình.
    BookingShipmentResult cancelBookingAndShipment(
        const std::string& rawRoleCode,
        const std::string& bookingId,
        const Money& cancellationFee,
        const std::string& correlationId = "CANCEL_BOOKING_SHIPMENT");

    // Ghi nhận phụ phí phát sinh SurchargeRecord theo danh mục đóng SSOT SurchargeType (chỉ NVDH).
    // Nếu undoService_ được cấu hình, đăng ký RecordSurchargeCommand sau khi commit thành công.
    BookingShipmentResult recordSurcharge(
        const std::string& rawRoleCode,
        const std::string& shipmentId,
        SurchargeType surchargeType,
        const Money& amount,
        const std::optional<std::string>& description = std::nullopt,
        const std::string& correlationId = "RECORD_SURCHARGE");

    // Nạp chồng nhận mã loại phụ phí dạng chuỗi thô, kiểm tra chặt qua parseSurchargeType() SSOT.
    BookingShipmentResult recordSurcharge(
        const std::string& rawRoleCode,
        const std::string& shipmentId,
        std::string_view rawSurchargeTypeCode,
        const Money& amount,
        const std::optional<std::string>& description = std::nullopt,
        const std::string& correlationId = "RECORD_SURCHARGE");

    // Tra cứu đồng bộ cặp Booking & Shipment theo mã (NVDH và NVCT; trả bản sao giá trị).
    BookingShipmentResult findBookingAndShipment(
        const std::string& rawRoleCode,
        const std::string& bookingId,
        const std::string& correlationId = "FIND_BOOKING_SHIPMENT") const;

    // Liệt kê toàn bộ Booking đã sắp xếp theo bookingId (NVDH và NVCT).
    BookingListResult listBookings(
        const std::string& rawRoleCode,
        const std::string& correlationId = "LIST_BOOKINGS") const;

    // Liệt kê toàn bộ Shipment đã sắp xếp theo shipmentId (NVDH và NVCT).
    ShipmentListResult listShipments(
        const std::string& rawRoleCode,
        const std::string& correlationId = "LIST_SHIPMENTS") const;

private:
    std::string generateUniqueBookingShipmentId() const;

    IDataRepository& repository_;
    const IClock& clock_;
    AuditLog& auditLog_;
    CustomerOperationService* customerOperationService_;
    UndoService* undoService_;
};

} // namespace logistics
