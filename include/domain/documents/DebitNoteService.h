#pragma once

#include "domain/audit/AuditLog.h"
#include "domain/documents/DebitNote.h"
#include "domain/fees/IFeeCalculator.h"
#include "domain/interfaces/IClock.h"
#include "domain/interfaces/IDataRepository.h"
#include "domain/undo/UndoService.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace logistics {

class CustomerOperationService;

// Value Object: DebitNoteOperationResult
// Đóng gói kết quả thực thi thao tác chứng từ DebitNote (thành công/từ chối và trạng thái ghi Audit).
class DebitNoteOperationResult {
public:
    static DebitNoteOperationResult success(std::string operationType,
                                            std::string debitNoteId,
                                            std::optional<std::string> adjustmentId,
                                            bool auditLogged,
                                            std::string message);

    static DebitNoteOperationResult failure(std::string operationType,
                                            std::optional<std::string> debitNoteId,
                                            std::optional<std::string> adjustmentId,
                                            bool auditLogged,
                                            std::string message);

    bool succeeded() const noexcept;
    bool auditLogged() const noexcept;
    const std::string& operationType() const noexcept;
    const std::optional<std::string>& debitNoteId() const noexcept;
    const std::optional<std::string>& adjustmentId() const noexcept;
    const std::string& message() const noexcept;

private:
    DebitNoteOperationResult(bool succeeded,
                             bool auditLogged,
                             std::string operationType,
                             std::optional<std::string> debitNoteId,
                             std::optional<std::string> adjustmentId,
                             std::string message);

    bool succeeded_;
    bool auditLogged_;
    std::string operationType_;
    std::optional<std::string> debitNoteId_;
    std::optional<std::string> adjustmentId_;
    std::string message_;
};

// Service: DebitNoteService (NVCT — C-22..C-49, YCTC5)
// Trách nhiệm:
// - Điều phối lập DebitNote nháp (từ Shipment Completed/Cancelled), thêm AdjustmentNote
//   và phát hành DebitNote bất biến cho vai trò NVCT.
// - Bảo đảm tính nguyên tử qua TransactionScope, đăng ký Command hoàn tác cho các thao tác
//   nháp qua UndoService, và ghi nhận mọi kết quả vào AuditLog qua IClock.
// - Không cho phép sao chép hoặc di chuyển để bảo vệ tham chiếu dịch vụ.
class DebitNoteService {
public:
    DebitNoteService(IDataRepository& repository,
                     const IClock& clock,
                     AuditLog& auditLog,
                     UndoService& undoService,
                     const IFeeCalculator& freightCalculator,
                     const IFeeCalculator& demCalculator,
                     const IFeeCalculator& detCalculator,
                     CustomerOperationService* customerOperationService = nullptr);

    DebitNoteService(const DebitNoteService&) = delete;
    DebitNoteService& operator=(const DebitNoteService&) = delete;
    DebitNoteService(DebitNoteService&&) = delete;
    DebitNoteService& operator=(DebitNoteService&&) = delete;

    // Lập DebitNote nháp cho Shipment đã Completed hoặc Cancelled (NVCT, có hỗ trợ Undo).
    DebitNoteOperationResult createDraftDebitNote(const std::string& rawRoleCode,
                                                  const std::string& debitNoteId,
                                                  const std::string& shipmentId,
                                                  const std::string& correlationId);

    // Tạo và gắn AdjustmentNote vào DebitNote đang ở trạng thái Draft (NVCT, có hỗ trợ Undo).
    DebitNoteOperationResult addAdjustment(const std::string& rawRoleCode,
                                           const std::string& debitNoteId,
                                           const std::string& adjustmentId,
                                           const std::string& feeItemId,
                                           std::int64_t adjustmentAmount,
                                           const std::string& reason,
                                           const std::string& correlationId);

    // Phát hành DebitNote nháp sang bản sao Issued bất biến và thay thế bản nháp (NVCT, không Undo).
    DebitNoteOperationResult issueDebitNote(const std::string& rawRoleCode,
                                            const std::string& draftDebitNoteId,
                                            const std::string& issuedDebitNoteId,
                                            const std::string& correlationId);

    // Tra cứu chỉ đọc chứng từ theo mã hoặc theo lô hàng.
    const DebitNote* findDebitNoteById(const std::string& debitNoteId) const;
    std::vector<const DebitNote*> findDebitNotesByShipmentId(const std::string& shipmentId) const;

    // Tra cứu có kiểm tra phân quyền và ghi AuditLog khi bị từ chối (dùng cho tầng Presentation).
    const DebitNote* findDebitNoteById(const std::string& rawRoleCode,
                                       const std::string& debitNoteId,
                                       const std::string& correlationId,
                                       std::string* errorOut = nullptr);
    std::vector<const DebitNote*> findDebitNotesByShipmentId(
        const std::string& rawRoleCode,
        const std::string& shipmentId,
        const std::string& correlationId,
        std::string* errorOut = nullptr);

private:
    IDataRepository& repository_;
    const IClock& clock_;
    AuditLog& auditLog_;
    UndoService& undoService_;
    const IFeeCalculator& freightCalculator_;
    const IFeeCalculator& demCalculator_;
    const IFeeCalculator& detCalculator_;
    CustomerOperationService* customerOperationService_;
};

} // namespace logistics
