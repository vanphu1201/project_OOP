#include "presentation/booking/BookingMenu.h"

#include "domain/booking/BookingStatus.h"
#include "domain/booking/CargoItem.h"
#include "domain/booking/ShipmentStatus.h"
#include "domain/booking/SurchargeType.h"
#include "domain/common/StringUtils.h"

#include <cstdint>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace logistics {

namespace {

constexpr std::int64_t kMaxCargoItemsPerBooking = 1000;

// Đọc một dòng từ stream, bỏ '\r' cuối dòng (tương thích CRLF/LF); trả false khi gặp EOF.
bool readLine(std::istream& input, std::string& out) {
    if (!std::getline(input, out)) {
        return false;
    }
    if (!out.empty() && out.back() == '\r') {
        out.pop_back();
    }
    return true;
}

const char* bookingShipmentStatusToString(BookingShipmentStatus status) noexcept {
    switch (status) {
        case BookingShipmentStatus::Succeeded:
            return "Succeeded";
        case BookingShipmentStatus::Unauthorized:
            return "Unauthorized";
        case BookingShipmentStatus::InvalidInput:
            return "InvalidInput";
        case BookingShipmentStatus::CustomerNotFound:
            return "CustomerNotFound";
        case BookingShipmentStatus::TransportNotFound:
            return "TransportNotFound";
        case BookingShipmentStatus::BookingOrShipmentNotFound:
            return "BookingOrShipmentNotFound";
        case BookingShipmentStatus::ContainerNotFound:
            return "ContainerNotFound";
        case BookingShipmentStatus::NoAvailableContainer:
            return "NoAvailableContainer";
        case BookingShipmentStatus::TariffNotFound:
            return "TariffNotFound";
        case BookingShipmentStatus::InvalidStateTransition:
            return "InvalidStateTransition";
        case BookingShipmentStatus::DataInconsistency:
            return "DataInconsistency";
        case BookingShipmentStatus::PersistenceFailed:
            return "PersistenceFailed";
        case BookingShipmentStatus::AuditLogFailed:
            return "AuditLogFailed";
    }
    return "Unknown";
}

const char* containerStatusToString(ContainerStatus status) noexcept {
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

bool readCorrelationIdOrDefault(std::istream& input,
                                std::ostream& output,
                                const std::string& defaultValue,
                                std::string& outCorrelationId) {
    output << "Nhap correlationId (de trong = " << defaultValue << "): ";
    std::string raw;
    if (!readLine(input, raw)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return false;
    }
    if (raw.empty()) {
        outCorrelationId = defaultValue;
    } else {
        const std::string trimmed = text::trimAscii(raw);
        outCorrelationId = trimmed.empty() ? raw : trimmed;
    }
    return true;
}

// Chỉ ánh xạ phím tắt giao diện (1/2/3 -> mã trạng thái chuẩn); mọi chuỗi khác truyền nguyên
// xuống Domain Core để kiểm tra quyền trước và ghi AuditLog tập trung (C-43, EC-2, EC-16).
std::string mapTargetShipmentStatusInput(const std::string& raw) {
    if (raw == "1") {
        return "InTransit";
    }
    if (raw == "2") {
        return "ArrivedAtPort";
    }
    if (raw == "3") {
        return "Completed";
    }
    return raw;
}

} // namespace

BookingMenu::BookingMenu(BookingShipmentService& bookingShipmentService) noexcept
    : bookingShipmentService_(bookingShipmentService) {}

void BookingMenu::run(const std::string& rawRoleCode,
                      std::istream& input,
                      std::ostream& output) {
    while (true) {
        output << "\n=== YCTC1: DIEU PHOI BOOKING & SHIPMENT ===\n"
               << "Vai tro hien tai: " << (rawRoleCode.empty() ? "(trong)" : rawRoleCode) << '\n'
               << "1. Tao moi Booking & Shipment\n"
               << "2. Gan vo container cho Shipment\n"
               << "3. Chuyen trang thai van hanh Shipment\n"
               << "4. Huy Booking & Shipment\n"
               << "5. Ghi nhan phu phi phat sinh\n"
               << "6. Tra cuu cap Booking & Shipment theo ma\n"
               << "7. Liet ke toan bo Booking\n"
               << "8. Liet ke toan bo Shipment\n"
               << "9. Liet ke toan bo Container\n"
               << "0. Quay lai\n"
               << "Chon: ";

        std::string choice;
        if (!readLine(input, choice)) {
            output << '\n';
            break;
        }
        choice = text::trimAscii(choice);

        if (choice == "0") {
            break;
        } else if (choice == "1") {
            handleCreateBookingAndShipment(rawRoleCode, input, output);
        } else if (choice == "2") {
            handleAssignContainer(rawRoleCode, input, output);
        } else if (choice == "3") {
            handleAdvanceShipmentStatus(rawRoleCode, input, output);
        } else if (choice == "4") {
            handleCancelBookingAndShipment(rawRoleCode, input, output);
        } else if (choice == "5") {
            handleRecordSurcharge(rawRoleCode, input, output);
        } else if (choice == "6") {
            handleFindBookingAndShipment(rawRoleCode, input, output);
        } else if (choice == "7") {
            handleListBookings(rawRoleCode, input, output);
        } else if (choice == "8") {
            handleListShipments(rawRoleCode, input, output);
        } else if (choice == "9") {
            handleListContainers(rawRoleCode, input, output);
        } else {
            output << "Lua chon khong hop le.\n";
        }
    }
}

void BookingMenu::showBooking(const Booking& booking, std::ostream& output) const {
    std::string totalCargoText;
    try {
        totalCargoText = std::to_string(booking.calculateTotalCargoValue().getValue());
    } catch (const std::overflow_error&) {
        totalCargoText = "OVERFLOW";
    }
    output << "  [Booking] ID=" << booking.getBookingId()
           << " | Customer=" << booking.getCustomerId()
           << " | Line=" << booking.getShippingLineId()
           << " | Route=" << booking.getRouteId()
           << " | Status=" << toString(booking.getStatus())
           << " | BookingDate=" << booking.getBookingDate().toString()
           << " | CutOff=" << booking.getCutOffTime().toString()
           << " | TotalCargo=" << totalCargoText << '\n';
    for (const CargoItem& item : booking.getCargoItems()) {
        output << "      * Hang hoa: " << item.getProductName()
               << " | Gia tri: " << item.getAmount().getValue() << '\n';
    }
}

void BookingMenu::showShipment(const Shipment& shipment, std::ostream& output) const {
    output << "  [Shipment] ID=" << shipment.getShipmentId()
           << " | Line=" << shipment.getShippingLineId()
           << " | Route=" << shipment.getRouteId()
           << " | Status=" << toString(shipment.getStatus())
           << " | Container=" << shipment.getContainerId().value_or("(chua gan)")
           << " | CreatedAt=" << shipment.getCreatedAt().toString() << '\n';
    if (shipment.getDepartedAt().has_value()) {
        output << "      DepartedAt=" << shipment.getDepartedAt()->toString() << '\n';
    }
    if (shipment.getArrivedAt().has_value()) {
        output << "      ArrivedAt=" << shipment.getArrivedAt()->toString() << '\n';
    }
    if (shipment.getCompletedAt().has_value()) {
        output << "      CompletedAt=" << shipment.getCompletedAt()->toString() << '\n';
    }
    if (shipment.getCancelledAt().has_value()) {
        output << "      CancelledAt=" << shipment.getCancelledAt()->toString() << '\n';
    }
    if (shipment.getCancellationFee().has_value()) {
        output << "      CancellationFee=" << shipment.getCancellationFee()->getValue() << '\n';
    }
    const auto& surcharges = shipment.getSurcharges();
    if (!surcharges.empty()) {
        output << "      Phu phi (" << surcharges.size() << "):\n";
        for (const SurchargeRecord& record : surcharges) {
            output << "        - " << toString(record.getSurchargeType())
                   << " | Amount=" << record.getAmount().getValue()
                   << " | RecordedAt=" << record.getRecordedAt().toString();
            if (record.getDescription().has_value()) {
                output << " | Desc=" << *record.getDescription();
            }
            output << '\n';
        }
    }
}

void BookingMenu::showBookingShipmentResult(const BookingShipmentResult& result,
                                            std::ostream& output) const {
    if (result.succeeded()) {
        output << "THANH CONG [" << bookingShipmentStatusToString(result.status()) << "]: "
               << result.message() << '\n';
    } else {
        output << "BI TU CHOI [" << bookingShipmentStatusToString(result.status()) << "]: "
               << result.message() << '\n';
    }
    if (result.booking().has_value()) {
        showBooking(*result.booking(), output);
    }
    if (result.shipment().has_value()) {
        showShipment(*result.shipment(), output);
    }
    if (result.nvctNotification().has_value()) {
        output << "[THONG BAO NVCT] " << *result.nvctNotification() << '\n';
    }
}

void BookingMenu::showContainer(const Container& container, std::ostream& output) const {
    output << "  [Container] ID=" << container.getContainerId()
           << " | Status=" << containerStatusToString(container.getStatus())
           << " | Route="
           << (container.getShippingRouteId().empty() ? "(trong)" : container.getShippingRouteId())
           << " | Shipment="
           << (container.getShipmentId().empty() ? "(trong)" : container.getShipmentId())
           << '\n';
}

void BookingMenu::showBookingListResult(const BookingListResult& result,
                                        std::ostream& output) const {
    if (!result.succeeded()) {
        output << "BI TU CHOI [" << bookingShipmentStatusToString(result.status()) << "]: "
               << result.message() << '\n';
        return;
    }

    const auto& bookings = result.bookings();
    output << "--- Danh sach Booking (" << bookings.size() << " ban ghi) ---\n";
    if (bookings.empty()) {
        output << "Khong co Booking nao.\n";
        return;
    }
    for (const Booking& booking : bookings) {
        showBooking(booking, output);
    }
}

void BookingMenu::showShipmentListResult(const ShipmentListResult& result,
                                         std::ostream& output) const {
    if (!result.succeeded()) {
        output << "BI TU CHOI [" << bookingShipmentStatusToString(result.status()) << "]: "
               << result.message() << '\n';
        return;
    }

    const auto& shipments = result.shipments();
    output << "--- Danh sach Shipment (" << shipments.size() << " ban ghi) ---\n";
    if (shipments.empty()) {
        output << "Khong co Shipment nao.\n";
        return;
    }
    for (const Shipment& shipment : shipments) {
        showShipment(shipment, output);
    }
}

void BookingMenu::showContainerListResult(const ContainerListResult& result,
                                          std::ostream& output) const {
    if (!result.succeeded()) {
        output << "BI TU CHOI [" << bookingShipmentStatusToString(result.status()) << "]: "
               << result.message() << '\n';
        return;
    }

    const auto& containers = result.containers();
    output << "--- Danh sach Container (" << containers.size() << " ban ghi) ---\n";
    if (containers.empty()) {
        output << "Khong co Container nao.\n";
        return;
    }
    for (const Container& container : containers) {
        showContainer(container, output);
    }
}

std::string BookingMenu::nextDefaultCorrelationId(const char* prefix) const {
    ++correlationSequence_;
    return std::string(prefix) + "-" + std::to_string(correlationSequence_);
}

void BookingMenu::handleCreateBookingAndShipment(const std::string& rawRoleCode,
                                                 std::istream& input,
                                                 std::ostream& output) {
    std::string customerId;
    std::string shippingLineId;
    std::string routeId;
    std::string rawCutOff;
    std::string rawItemCount;

    output << "Nhap ma khach hang (customerId): ";
    if (!readLine(input, customerId)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    output << "Nhap ma hang van chuyen (shippingLineId): ";
    if (!readLine(input, shippingLineId)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    output << "Nhap ma tuyen van chuyen (routeId): ";
    if (!readLine(input, routeId)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    output << "Nhap thoi diem cat mang (YYYY-MM-DD HH:MM:SS hoac YYYY-MM-DD): ";
    if (!readLine(input, rawCutOff)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }

    output << "Nhap so luong dong hang hoa (>= 1): ";
    if (!readLine(input, rawItemCount)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    const std::optional<std::int64_t> parsedItemCount = text::tryParseStrictInt64(rawItemCount);
    if (!parsedItemCount.has_value() || *parsedItemCount < 0) {
        output << "Loi nhap lieu: So luong dong hang hoa phai la so nguyen >= 0.\n";
        return;
    }
    const std::int64_t itemCount = *parsedItemCount;
    if (itemCount > kMaxCargoItemsPerBooking) {
        output << "Loi nhap lieu: So luong dong hang hoa vuot qua gioi han cho phep (toi da "
               << kMaxCargoItemsPerBooking << ").\n";
        return;
    }

    std::vector<RawCargoItemInput> rawCargoItems;
    rawCargoItems.reserve(static_cast<std::size_t>(itemCount));
    for (std::int64_t i = 0; i < itemCount; ++i) {
        std::string productName;
        std::string rawAmount;

        output << "Nhap ten hang hoa #" << (i + 1) << ": ";
        if (!readLine(input, productName)) {
            output << "\nDa huy thao tac do ket thuc luong nhap.\n";
            return;
        }
        output << "Nhap gia tri hang hoa #" << (i + 1) << " (so nguyen duong): ";
        if (!readLine(input, rawAmount)) {
            output << "\nDa huy thao tac do ket thuc luong nhap.\n";
            return;
        }

        rawCargoItems.push_back(RawCargoItemInput{std::move(productName), std::move(rawAmount)});
    }

    std::string correlationId;
    if (!readCorrelationIdOrDefault(
            input, output, nextDefaultCorrelationId("CREATE_BOOKING_SHIPMENT"), correlationId)) {
        return;
    }

    try {
        // Truyền dữ liệu thô xuống Domain Core để kiểm tra quyền trước và ghi AuditLog đầy đủ.
        const BookingShipmentResult result = bookingShipmentService_.createBookingAndShipment(
            rawRoleCode,
            customerId,
            shippingLineId,
            routeId,
            std::string_view(rawCutOff),
            rawCargoItems,
            correlationId);
        showBookingShipmentResult(result, output);
    } catch (const std::exception& ex) {
        output << "Loi tao Booking & Shipment: " << ex.what() << '\n';
    }
}

void BookingMenu::handleAssignContainer(const std::string& rawRoleCode,
                                        std::istream& input,
                                        std::ostream& output) {
    std::string shipmentId;
    std::string containerId;
    std::string correlationId;

    output << "Nhap ma Shipment (shipmentId): ";
    if (!readLine(input, shipmentId)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    output << "Nhap ma vo container (containerId): ";
    if (!readLine(input, containerId)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    if (!readCorrelationIdOrDefault(
            input, output, nextDefaultCorrelationId("ASSIGN_CONTAINER"), correlationId)) {
        return;
    }

    try {
        const BookingShipmentResult result = bookingShipmentService_.assignContainer(
            rawRoleCode, shipmentId, containerId, correlationId);
        showBookingShipmentResult(result, output);
    } catch (const std::exception& ex) {
        output << "Loi gan container: " << ex.what() << '\n';
    }
}

void BookingMenu::handleAdvanceShipmentStatus(const std::string& rawRoleCode,
                                              std::istream& input,
                                              std::ostream& output) {
    std::string shipmentId;
    std::string rawTargetStatus;
    std::string correlationId;

    output << "Nhap ma Shipment (shipmentId): ";
    if (!readLine(input, shipmentId)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    output << "Chon trang thai dich (1=InTransit, 2=ArrivedAtPort, 3=Completed hoac nhap ten): ";
    if (!readLine(input, rawTargetStatus)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    const std::string mappedTargetStatus = mapTargetShipmentStatusInput(rawTargetStatus);
    if (!readCorrelationIdOrDefault(
            input, output, nextDefaultCorrelationId("ADVANCE_SHIPMENT_STATUS"), correlationId)) {
        return;
    }

    try {
        // Truyền chuỗi trạng thái đích xuống Domain Core để kiểm tra quyền trước và ghi AuditLog.
        const BookingShipmentResult result = bookingShipmentService_.advanceShipmentStatus(
            rawRoleCode, shipmentId, std::string_view(mappedTargetStatus), correlationId);
        showBookingShipmentResult(result, output);
    } catch (const std::exception& ex) {
        output << "Loi chuyen trang thai Shipment: " << ex.what() << '\n';
    }
}

void BookingMenu::handleCancelBookingAndShipment(const std::string& rawRoleCode,
                                                 std::istream& input,
                                                 std::ostream& output) {
    std::string bookingId;
    std::string correlationId;

    output << "Nhap ma Booking/Shipment can huy: ";
    if (!readLine(input, bookingId)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    if (!readCorrelationIdOrDefault(
            input, output, nextDefaultCorrelationId("CANCEL_BOOKING_SHIPMENT"), correlationId)) {
        return;
    }

    try {
        // C-21A, C-25: Không cho nhân viên nhập tay phí hủy; hệ thống tự tra từ Tariff.
        const BookingShipmentResult result = bookingShipmentService_.cancelBookingAndShipment(
            rawRoleCode, bookingId, correlationId);
        showBookingShipmentResult(result, output);
    } catch (const std::exception& ex) {
        output << "Loi huy Booking & Shipment: " << ex.what() << '\n';
    }
}

void BookingMenu::handleRecordSurcharge(const std::string& rawRoleCode,
                                        std::istream& input,
                                        std::ostream& output) {
    std::string shipmentId;
    std::string rawSurchargeType;
    std::string rawDescription;
    std::string correlationId;

    output << "Nhap ma Shipment (shipmentId): ";
    if (!readLine(input, shipmentId)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    output << "Nhap ma loai phu phi (THC / SealFee / BillOfLadingFee): ";
    if (!readLine(input, rawSurchargeType)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    output << "Nhap mo ta tuy chon (de trong = khong co): ";
    if (!readLine(input, rawDescription)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    const std::optional<std::string> description =
        rawDescription.empty() ? std::nullopt : std::optional<std::string>(rawDescription);

    if (!readCorrelationIdOrDefault(
            input, output, nextDefaultCorrelationId("RECORD_SURCHARGE"), correlationId)) {
        return;
    }

    try {
        // C-21A, C-24: Không cho nhân viên nhập tay tiền phụ phí; Domain Core tự tra từ Tariff
        // và kiểm tra quyền + parseSurchargeType() SSOT tập trung.
        const BookingShipmentResult result = bookingShipmentService_.recordSurcharge(
            rawRoleCode,
            shipmentId,
            std::string_view(rawSurchargeType),
            description,
            correlationId);
        showBookingShipmentResult(result, output);
    } catch (const std::exception& ex) {
        output << "Loi ghi nhan phu phi: " << ex.what() << '\n';
    }
}

void BookingMenu::handleFindBookingAndShipment(const std::string& rawRoleCode,
                                               std::istream& input,
                                               std::ostream& output) const {
    std::string bookingId;
    std::string correlationId;

    output << "Nhap ma Booking/Shipment can tra cuu: ";
    if (!readLine(input, bookingId)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    if (!readCorrelationIdOrDefault(
            input, output, nextDefaultCorrelationId("FIND_BOOKING_SHIPMENT"), correlationId)) {
        return;
    }

    try {
        const BookingShipmentResult result = bookingShipmentService_.findBookingAndShipment(
            rawRoleCode, bookingId, correlationId);
        showBookingShipmentResult(result, output);
    } catch (const std::exception& ex) {
        output << "Loi tra cuu Booking & Shipment: " << ex.what() << '\n';
    }
}

void BookingMenu::handleListBookings(const std::string& rawRoleCode,
                                     std::istream& input,
                                     std::ostream& output) const {
    std::string correlationId;
    if (!readCorrelationIdOrDefault(
            input, output, nextDefaultCorrelationId("LIST_BOOKINGS"), correlationId)) {
        return;
    }

    try {
        const BookingListResult result =
            bookingShipmentService_.listBookings(rawRoleCode, correlationId);
        showBookingListResult(result, output);
    } catch (const std::exception& ex) {
        output << "Loi liet ke Booking: " << ex.what() << '\n';
    }
}

void BookingMenu::handleListShipments(const std::string& rawRoleCode,
                                      std::istream& input,
                                      std::ostream& output) const {
    std::string correlationId;
    if (!readCorrelationIdOrDefault(
            input, output, nextDefaultCorrelationId("LIST_SHIPMENTS"), correlationId)) {
        return;
    }

    try {
        const ShipmentListResult result =
            bookingShipmentService_.listShipments(rawRoleCode, correlationId);
        showShipmentListResult(result, output);
    } catch (const std::exception& ex) {
        output << "Loi liet ke Shipment: " << ex.what() << '\n';
    }
}

void BookingMenu::handleListContainers(const std::string& rawRoleCode,
                                       std::istream& input,
                                       std::ostream& output) const {
    std::string correlationId;
    if (!readCorrelationIdOrDefault(
            input, output, nextDefaultCorrelationId("LIST_CONTAINERS"), correlationId)) {
        return;
    }

    try {
        const ContainerListResult result =
            bookingShipmentService_.listContainers(rawRoleCode, correlationId);
        showContainerListResult(result, output);
    } catch (const std::exception& ex) {
        output << "Loi liet ke Container: " << ex.what() << '\n';
    }
}

} // namespace logistics
