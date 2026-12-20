#pragma once

#include "domain/booking/ShipmentStatus.h"
#include "domain/booking/SurchargeRecord.h"
#include "domain/booking/SurchargeType.h"
#include "domain/common/DateTime.h"
#include "domain/fees/Money.h"

#include <optional>
#include <string>
#include <vector>

namespace logistics {

// Entity: Shipment
// Invariants (D3 mục 4.1.2, P1):
// - shipmentId_, shippingLineId_, routeId_ khác rỗng sau trim, không chứa khoảng trắng bên trong
//   và bất biến sau khi khởi tạo (shipmentId == bookingId do Service bảo đảm theo C-02).
// - status_ khởi tạo là ShipmentStatus::BookingIssued; chỉ chuyển tuần tự một chiều (C-13, EC-2):
//   + BookingIssued -> InTransit (bắt buộc đã gắn containerId_) -> ArrivedAtPort -> Completed
//   + BookingIssued -> Cancelled (chỉ qua cancel())
//   + Từ chối nhảy bước, lùi bước, giữ nguyên trạng thái, truyền Cancelled vào advanceStatus(),
//     hoặc cập nhật khi đã Completed / Cancelled.
// - containerId_: tối đa 1 mã (C-15); assignContainer() chỉ cho phép khi BookingIssued và đang trống
//   (C-16, EC-6); detachContainer() chỉ cho phép khi đang có mã và trạng thái thuộc
//   {BookingIssued, Completed, Cancelled} (C-19, YC5).
// - Mốc thời gian đơn điệu không giảm (C-27, C-49, EC-3):
//   + createdAt_ <= departedAt_ <= arrivedAt_ <= completedAt_
//   + createdAt_ <= cancelledAt_
//   (Tính hợp lệ từng mốc DateTime được bảo đảm bởi bất biến của DateTime.)
// - surcharges_: Composition theo giá trị; không trùng SurchargeType; khóa thêm/gỡ khi Cancelled;
//   từ chối recordedAt < createdAt_; removeSurcharge() từ chối nếu không tồn tại (C-24, YC5).
// - cancellationFee_: rỗng khi chưa hủy, bắt buộc > Money(0) khi Cancelled (C-25, EC-8).
// - Đảm bảo strong exception safety: mọi thao tác vi phạm sẽ ném ngoại lệ và giữ nguyên trạng thái cũ.
class Shipment {
public:
    Shipment(std::string shipmentId,
             std::string shippingLineId,
             std::string routeId,
             DateTime createdAt);

    // Khôi phục Shipment từ tầng persistence/codec kèm kiểm tra đầy đủ 100% bất biến.
    // Ném std::invalid_argument nếu bất kỳ trường, mốc thời gian, trạng thái container,
    // phí hủy hoặc danh sách phụ phí nào vi phạm cam kết của Shipment.
    static Shipment rehydrate(std::string shipmentId,
                              std::string shippingLineId,
                              std::string routeId,
                              std::optional<std::string> containerId,
                              ShipmentStatus status,
                              DateTime createdAt,
                              std::optional<DateTime> departedAt,
                              std::optional<DateTime> arrivedAt,
                              std::optional<DateTime> completedAt,
                              std::optional<DateTime> cancelledAt,
                              std::vector<SurchargeRecord> surcharges,
                              std::optional<Money> cancellationFee);

    const std::string& getShipmentId() const noexcept;
    const std::string& getShippingLineId() const noexcept;
    const std::string& getRouteId() const noexcept;
    const std::optional<std::string>& getContainerId() const noexcept;
    ShipmentStatus getStatus() const noexcept;
    const DateTime& getCreatedAt() const noexcept;
    const std::optional<DateTime>& getDepartedAt() const noexcept;
    const std::optional<DateTime>& getArrivedAt() const noexcept;
    const std::optional<DateTime>& getCompletedAt() const noexcept;
    const std::optional<DateTime>& getCancelledAt() const noexcept;
    const std::vector<SurchargeRecord>& getSurcharges() const noexcept;
    const std::optional<Money>& getCancellationFee() const noexcept;

    // Chuyển trạng thái tuần tự một chiều đúng 3 bước (C-13, C-27, C-49, EC-2, EC-3).
    void advanceStatus(ShipmentStatus next, const DateTime& time);

    // Hủy lô hàng từ BookingIssued với phí hủy > Money(0) và thời điểm >= createdAt_ (C-13, C-25, EC-3, EC-4, EC-8).
    // Giữ nguyên containerId_ nếu đang có; việc thu hồi container do Service gọi detachContainer().
    void cancel(const Money& fee, const DateTime& time);

    // Gắn mã container khi BookingIssued và chưa có container (C-15, C-16, EC-6).
    void assignContainer(std::string containerId);

    // Gỡ mã container khi đang có mã và trạng thái thuộc {BookingIssued, Completed, Cancelled} (C-19, YC5).
    void detachContainer();

    // Thêm phụ phí phát sinh (C-24): từ chối khi Cancelled, trùng loại hoặc recordedAt < createdAt_.
    void addSurcharge(const SurchargeRecord& record);

    // Xóa đúng khoản phụ phí khớp loại (YC5): từ chối khi Cancelled, loại ngoài dải hoặc không tồn tại.
    void removeSurcharge(SurchargeType type);

    // So sánh định danh theo shipmentId_ (ngữ nghĩa Entity).
    bool operator==(const Shipment& other) const noexcept;
    bool operator!=(const Shipment& other) const noexcept;

private:
    std::string shipmentId_;
    std::string shippingLineId_;
    std::string routeId_;
    std::optional<std::string> containerId_;
    ShipmentStatus status_;
    DateTime createdAt_;
    std::optional<DateTime> departedAt_;
    std::optional<DateTime> arrivedAt_;
    std::optional<DateTime> completedAt_;
    std::optional<DateTime> cancelledAt_;
    std::vector<SurchargeRecord> surcharges_;
    std::optional<Money> cancellationFee_;
};

} // namespace logistics
