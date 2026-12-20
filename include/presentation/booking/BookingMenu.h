#pragma once

#include "domain/booking/BookingShipmentService.h"

#include <cstdint>
#include <iostream>
#include <string>

namespace logistics {

// Presentation: BookingMenu (YCTC1 — Điều phối Booking, Shipment, Container & Phụ phí)
// Invariants (D3 mục 7 & C1-11):
// - Chỉ chịu trách nhiệm nhập/xuất (I/O) qua std::istream / std::ostream và điều phối hiển thị.
// - Không chứa quy tắc nghiệp vụ, không tự kiểm tra hay chặn phân quyền: luôn truyền nguyên
//   rawRoleCode xuống BookingShipmentService để Domain Core kiểm soát phân quyền và bảo toàn
//   truy vết Audit Log (C-41, C-44).
// - Tuyệt đối không nhận hay gọi IDataRepository, CustomerOperationService, UndoService hoặc IClock.
// - Không sở hữu dịch vụ cộng tác; bên khởi tạo (main() hoặc test) phải bảo đảm
//   bookingShipmentService_ sống lâu hơn BookingMenu.
// - Vô hiệu hóa Copy/Move (= delete) để giữ ổn định tham chiếu dịch vụ.
class BookingMenu {
public:
    explicit BookingMenu(BookingShipmentService& bookingShipmentService) noexcept;

    BookingMenu(const BookingMenu&) = delete;
    BookingMenu& operator=(const BookingMenu&) = delete;
    BookingMenu(BookingMenu&&) = delete;
    BookingMenu& operator=(BookingMenu&&) = delete;

    // Vòng lặp menu tương tác cho phân hệ Booking & Shipment.
    void run(const std::string& rawRoleCode,
             std::istream& input = std::cin,
             std::ostream& output = std::cout);

    // Các hàm hiển thị chỉ đọc để tái sử dụng từ MainMenu và kiểm thử đơn vị.
    void showBooking(const Booking& booking, std::ostream& output) const;
    void showShipment(const Shipment& shipment, std::ostream& output) const;
    void showContainer(const Container& container, std::ostream& output) const;
    void showBookingShipmentResult(const BookingShipmentResult& result,
                                   std::ostream& output) const;
    void showBookingListResult(const BookingListResult& result, std::ostream& output) const;
    void showShipmentListResult(const ShipmentListResult& result, std::ostream& output) const;
    void showContainerListResult(const ContainerListResult& result, std::ostream& output) const;

private:
    void handleCreateBookingAndShipment(const std::string& rawRoleCode,
                                        std::istream& input,
                                        std::ostream& output);
    void handleAssignContainer(const std::string& rawRoleCode,
                               std::istream& input,
                               std::ostream& output);
    void handleAdvanceShipmentStatus(const std::string& rawRoleCode,
                                     std::istream& input,
                                     std::ostream& output);
    void handleCancelBookingAndShipment(const std::string& rawRoleCode,
                                        std::istream& input,
                                        std::ostream& output);
    void handleRecordSurcharge(const std::string& rawRoleCode,
                               std::istream& input,
                               std::ostream& output);
    void handleFindBookingAndShipment(const std::string& rawRoleCode,
                                      std::istream& input,
                                      std::ostream& output) const;
    void handleListBookings(const std::string& rawRoleCode,
                            std::istream& input,
                            std::ostream& output) const;
    void handleListShipments(const std::string& rawRoleCode,
                             std::istream& input,
                             std::ostream& output) const;
    void handleListContainers(const std::string& rawRoleCode,
                              std::istream& input,
                              std::ostream& output) const;

    std::string nextDefaultCorrelationId(const char* prefix) const;

    BookingShipmentService& bookingShipmentService_;
    mutable std::uint64_t correlationSequence_ = 0;
};

} // namespace logistics
