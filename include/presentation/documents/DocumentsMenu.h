#pragma once

#include "domain/documents/DebitNote.h"
#include "domain/documents/DebitNoteService.h"
#include "domain/documents/DemDetAlertReport.h"
#include "domain/documents/DemDetAlertService.h"

#include <cstdint>
#include <iostream>
#include <string>

namespace logistics {

// Presentation: DocumentsMenu (Tác giả: Lâm Thanh Trúc — YCTC4 & YC4)
// Invariants:
// - Chỉ chịu trách nhiệm nhập/xuất (I/O) qua std::istream / std::ostream và định dạng hiển thị.
// - Không chứa quy tắc nghiệp vụ hay tự kiểm tra phân quyền: truyền nguyên rawRoleCode sang
//   DebitNoteService và DemDetAlertService để Domain Core xử lý và bảo toàn truy vết AuditLog.
// - Không sở hữu dịch vụ cộng tác; bên khởi tạo (main() hoặc test) phải bảo đảm vòng đời của
//   debitNoteService_ và demDetAlertService_ dài hơn DocumentsMenu.
// - Vô hiệu hóa Copy/Move (= delete) để giữ ổn định các tham chiếu dịch vụ.
class DocumentsMenu {
public:
    DocumentsMenu(DebitNoteService& debitNoteService,
                  const DemDetAlertService& demDetAlertService) noexcept;

    DocumentsMenu(const DocumentsMenu&) = delete;
    DocumentsMenu& operator=(const DocumentsMenu&) = delete;
    DocumentsMenu(DocumentsMenu&&) = delete;
    DocumentsMenu& operator=(DocumentsMenu&&) = delete;

    // Vòng lặp menu tương tác cho quản lý chứng từ DebitNote và cảnh báo DEM/DET.
    void run(const std::string& rawRoleCode,
             std::istream& input = std::cin,
             std::ostream& output = std::cout);

    // Hiển thị chi tiết một chứng từ DebitNote (nháp hoặc đã phát hành) cùng các phiếu điều chỉnh.
    void showDebitNoteDetail(const DebitNote& debitNote, std::ostream& output) const;

    // Hiển thị báo cáo cảnh báo DEM/DET (YC4), tách rõ danh sách cảnh báo và thiếu biểu phí.
    void showDemDetAlertReport(const DemDetAlertReport& report, std::ostream& output) const;

    // Hiển thị kết quả một thao tác nghiệp vụ chứng từ (thành công/từ chối và trạng thái Audit).
    void showOperationResult(const DebitNoteOperationResult& result, std::ostream& output) const;

private:
    void handleScanDemDetAlerts(const std::string& rawRoleCode,
                                std::istream& input,
                                std::ostream& output) const;
    void handleCreateDraftDebitNote(const std::string& rawRoleCode,
                                    std::istream& input,
                                    std::ostream& output);
    void handleAddAdjustment(const std::string& rawRoleCode,
                             std::istream& input,
                             std::ostream& output);
    void handleIssueDebitNote(const std::string& rawRoleCode,
                              std::istream& input,
                              std::ostream& output);
    void handleLookupByDebitNoteId(const std::string& rawRoleCode,
                                   std::istream& input,
                                   std::ostream& output);
    void handleLookupByShipmentId(const std::string& rawRoleCode,
                                  std::istream& input,
                                  std::ostream& output);

    std::string resolveCorrelationId(const std::string& rawInput);

    DebitNoteService& debitNoteService_;
    const DemDetAlertService& demDetAlertService_;
    std::uint64_t correlationSequence_;
};

} // namespace logistics
