#pragma once

#include <string>

namespace logistics {

enum class ContainerStatus {
    Available,
    InUse,
    OutOfService
};

// Biểu diễn một vỏ container trong bãi/đang khai thác.
// Invariant (theo D2 C-14, C-15, C-16, C-17):
// - containerId_ không rỗng sau khi trim.
// - Khi status_ == Available hoặc OutOfService: shippingRouteId_ và shipmentId_ phải rỗng.
// - Khi status_ == InUse: shippingRouteId_ và shipmentId_ phải khác rỗng.
// - Không có thao tác chuyển Container vào/ra khỏi trạng thái OutOfService.
class Container {
public:
    // Khởi tạo container sẵn sàng hoặc ngừng khai thác.
    Container(std::string containerId,
              ContainerStatus status = ContainerStatus::Available);

    // Khởi tạo đầy đủ (dùng khi nạp từ persistence/codec).
    Container(std::string containerId,
              ContainerStatus status,
              std::string shippingRouteId,
              std::string shipmentId);

    const std::string& getContainerId() const noexcept;
    ContainerStatus getStatus() const noexcept;
    const std::string& getShippingRouteId() const noexcept;
    const std::string& getShipmentId() const noexcept;

    bool isAvailable() const noexcept;
    bool isInUse() const noexcept;
    bool isOutOfService() const noexcept;

    // Phân bổ container cho một lô hàng trên tuyến tương ứng.
    // Ném std::logic_error nếu container không ở trạng thái Available.
    // Ném std::invalid_argument nếu shippingRouteId hoặc shipmentId rỗng.
    void allocate(const std::string& shippingRouteId, const std::string& shipmentId);

    // Thu hồi container về bãi (Available) và xóa liên kết tuyến/lô hàng.
    // Ném std::logic_error nếu container không ở trạng thái InUse.
    void release();

private:
    std::string containerId_;
    ContainerStatus status_;
    std::string shippingRouteId_;
    std::string shipmentId_;
};

} // namespace logistics