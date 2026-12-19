#pragma once

#include "domain/documents/DemDetAlertReport.h"
#include "domain/interfaces/IClock.h"
#include "domain/interfaces/IDataRepository.h"

#include <string>

namespace logistics {

// Service: DemDetAlertService (YC4)
// Trách nhiệm:
// - Chỉ đọc dữ liệu qua const IDataRepository& và const IClock& (không sửa trạng thái lưu trữ).
// - Quét các Shipment ở trạng thái ArrivedAtPort, đánh giá độc lập DEM và DET theo biểu phí
//   hiệu lực tại mốc arrivedAt (C-21A, C-27, C-28, YC4 C1-C7).
// - Tách riêng các lô hàng thiếu cấu hình biểu phí DEM/DET sang MissingTariffAlertItem.
// - Không cho phép sao chép hoặc di chuyển để giữ ổn định các tham chiếu dịch vụ.
class DemDetAlertService {
public:
    static constexpr int kDefaultWarningThresholdDays = 3;

    DemDetAlertService(const IDataRepository& repository, const IClock& clock);

    DemDetAlertService(const DemDetAlertService&) = delete;
    DemDetAlertService& operator=(const DemDetAlertService&) = delete;
    DemDetAlertService(DemDetAlertService&&) = delete;
    DemDetAlertService& operator=(DemDetAlertService&&) = delete;

    // Quét danh sách cảnh báo DEM/DET cho vai trò NVDH với ngưỡng cảnh báo >= 1 ngày.
    DemDetAlertReport scanAlerts(const std::string& rawRoleCode,
                                 int warningThresholdDays = kDefaultWarningThresholdDays) const;

private:
    const IDataRepository& repository_;
    const IClock& clock_;
};

} // namespace logistics
