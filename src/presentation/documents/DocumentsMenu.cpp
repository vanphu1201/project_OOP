#include "presentation/documents/DocumentsMenu.h"

#include "domain/common/StringUtils.h"
#include "domain/documents/AdjustmentNote.h"
#include "domain/documents/DemDetAlertItem.h"
#include "domain/documents/DemDetStatus.h"
#include "domain/documents/MissingTariffAlertItem.h"

#include <cctype>
#include <cstdint>
#include <exception>
#include <limits>
#include <string>
#include <vector>

namespace logistics {

namespace {

// Đọc một dòng từ stream, bỏ ký tự '\r' cuối dòng (tương thích CRLF/LF); trả false khi gặp EOF.
bool readLine(std::istream& input, std::string& out) {
    if (!std::getline(input, out)) {
        return false;
    }
    if (!out.empty() && out.back() == '\r') {
        out.pop_back();
    }
    return true;
}

// Chuyển đổi chuỗi sang số nguyên 64-bit chặt chẽ (không khoảng trắng đầu/cuối, không ký tự dư).
bool parseStrictInt64(const std::string& rawText, std::int64_t& value) noexcept {
    if (rawText.empty()) {
        return false;
    }
    if (std::isspace(static_cast<unsigned char>(rawText.front())) != 0 ||
        std::isspace(static_cast<unsigned char>(rawText.back())) != 0) {
        return false;
    }
    try {
        std::size_t processed = 0;
        const long long parsed = std::stoll(rawText, &processed, 10);
        if (processed != rawText.size()) {
            return false;
        }
        value = static_cast<std::int64_t>(parsed);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

bool parseStrictInt(const std::string& rawText, int& value) noexcept {
    std::int64_t parsed = 0;
    if (!parseStrictInt64(rawText, parsed)) {
        return false;
    }
    if (parsed < std::numeric_limits<int>::min() || parsed > std::numeric_limits<int>::max()) {
        return false;
    }
    value = static_cast<int>(parsed);
    return true;
}

std::string formatSignedAmount(std::int64_t amount) {
    if (amount > 0) {
        return "+" + std::to_string(amount);
    }
    return std::to_string(amount);
}

std::string formatFeeAlertState(DemDetStatus status, int remainingDays, int overdueDays) {
    std::string text = demDetStatusToString(status) + " (" + demDetStatusToDisplayLabel(status) + ")";
    if (status == DemDetStatus::Overdue) {
        text += ", qua han " + std::to_string(overdueDays) + " ngay";
    } else {
        text += ", con lai " + std::to_string(remainingDays) + " ngay";
    }
    return text;
}

} // namespace

DocumentsMenu::DocumentsMenu(DebitNoteService& debitNoteService,
                             const DemDetAlertService& demDetAlertService) noexcept
    : debitNoteService_(debitNoteService),
      demDetAlertService_(demDetAlertService),
      correlationSequence_(0) {}

void DocumentsMenu::run(const std::string& rawRoleCode,
                        std::istream& input,
                        std::ostream& output) {
    while (true) {
        output << "\n=== YCTC4 & YC4: CHUNG TU DEBIT NOTE & CANH BAO DEM/DET ===\n"
               << "Vai tro hien tai: " << (rawRoleCode.empty() ? "(trong)" : rawRoleCode) << '\n'
               << "1. Quet canh bao DEM/DET (YC4 - NVDH)\n"
               << "2. Lap Debit Note nhap (NVCT)\n"
               << "3. Them phieu dieu chinh (AdjustmentNote) vao Debit Note nhap (NVCT)\n"
               << "4. Phat hanh Debit Note bat bien (NVCT)\n"
               << "5. Tra cuu Debit Note theo ma chung tu\n"
               << "6. Tra cuu Debit Note theo ma lo hang (Shipment)\n"
               << "0. Quay lai\n"
               << "Chon chuc nang: ";

        std::string choiceLine;
        if (!readLine(input, choiceLine)) {
            output << "\nKet thuc nhap lieu. Thoat menu chung tu.\n";
            return;
        }

        const std::string choice = text::trimAscii(choiceLine);
        if (choice == "0") {
            output << "Da thoat menu chung tu.\n";
            return;
        }
        if (choice == "1") {
            handleScanDemDetAlerts(rawRoleCode, input, output);
        } else if (choice == "2") {
            handleCreateDraftDebitNote(rawRoleCode, input, output);
        } else if (choice == "3") {
            handleAddAdjustment(rawRoleCode, input, output);
        } else if (choice == "4") {
            handleIssueDebitNote(rawRoleCode, input, output);
        } else if (choice == "5") {
            handleLookupByDebitNoteId(rawRoleCode, input, output);
        } else if (choice == "6") {
            handleLookupByShipmentId(rawRoleCode, input, output);
        } else {
            output << "[LOI] Lua chon khong hop le: " << choice << ". Vui long chon tu 0 den 6.\n";
        }
    }
}

void DocumentsMenu::showDebitNoteDetail(const DebitNote& debitNote, std::ostream& output) const {
    output << "\n--- CHI TIET DEBIT NOTE ---\n"
           << "Ma chung tu      : " << debitNote.debitNoteId() << '\n'
           << "Ma lo hang       : " << debitNote.shipmentId() << '\n'
           << "Trang thai       : " << debitNoteStatusToString(debitNote.status())
           << " (" << debitNoteStatusToDisplayLabel(debitNote.status()) << ")\n"
           << "Thoi diem lap    : " << debitNote.createdAt().toString() << '\n';

    if (debitNote.issuedAt().has_value()) {
        output << "Thoi diem phat   : " << debitNote.issuedAt()->toString() << '\n';
    }
    if (debitNote.sourceDraftId().has_value()) {
        output << "Nguon ban nhap   : " << *debitNote.sourceDraftId() << '\n';
    }

    output << "Khoan phi goc (" << debitNote.feeItems().size() << "):\n";
    for (const DebitNoteFeeItem& item : debitNote.feeItems()) {
        output << "  - [" << item.feeItemId() << "] " << item.label()
               << ": " << item.amount().getValue() << " VND\n";
    }
    output << "Tong goc         : " << debitNote.calculateInitialTotal().getValue() << " VND\n";

    const std::vector<AdjustmentNote>& adjustments = debitNote.adjustments();
    if (adjustments.empty()) {
        output << "Phieu dieu chinh : (khong co)\n";
    } else {
        output << "Phieu dieu chinh (" << adjustments.size() << "):\n";
        for (const AdjustmentNote& adj : adjustments) {
            output << "  - [" << adj.adjustmentId() << "] fee=" << adj.feeItemId()
                   << " | delta=" << formatSignedAmount(adj.adjustmentAmount()) << " VND"
                   << " | ly do=" << adj.reason()
                   << " | luc=" << adj.createdAt().toString() << '\n';
        }
    }

    output << "Tong sau dieu ch : " << debitNote.calculateAdjustedTotal().getValue() << " VND\n";
}

void DocumentsMenu::showDemDetAlertReport(const DemDetAlertReport& report,
                                          std::ostream& output) const {
    output << "\n--- BAO CAO CANH BAO DEM/DET ---\n"
           << "Thoi diem quet   : " << report.scannedAt().toString() << '\n';

    if (report.isRejected()) {
        output << "Ket qua          : BI TU CHOI\n"
               << "Ly do            : " << report.message() << '\n';
        return;
    }

    output << "Ket qua          : THANH CONG\n"
           << "Nguong canh bao  : " << report.warningThresholdDays() << " ngay\n"
           << "Tong lo cap cang : " << report.totalArrivedShipments() << '\n'
           << "So lo qua han    : " << report.overdueCount() << '\n'
           << "So lo sap het han: " << report.expiringSoonCount() << '\n'
           << "Thieu bieu phi   : " << report.missingTariffItems().size() << '\n';

    if (!report.message().empty()) {
        output << "Thong bao        : " << report.message() << '\n';
    }

    if (!report.alertItems().empty()) {
        output << "\nDanh sach canh bao (" << report.alertItems().size() << "):\n";
        for (std::size_t i = 0; i < report.alertItems().size(); ++i) {
            const DemDetAlertItem& item = report.alertItems()[i];
            output << "  " << (i + 1) << ". [" << demDetStatusToString(item.getAlertGroup())
                   << "] Shipment=" << item.shipmentId()
                   << " | Booking=" << item.bookingId()
                   << " | Customer=" << item.customerId()
                   << " | Container=" << item.containerId()
                   << " | Line=" << item.shippingLineId()
                   << " | Route=" << item.routeId() << '\n'
                   << "     Cap cang: " << item.arrivedAt().toString() << '\n'
                   << "     DEM     : han=" << item.demFreeDeadline().toString()
                   << " | " << formatFeeAlertState(
                                   item.demStatus(),
                                   item.demRemainingDays(),
                                   item.demOverdueDays()) << '\n'
                   << "     DET     : han=" << item.detFreeDeadline().toString()
                   << " | " << formatFeeAlertState(
                                   item.detStatus(),
                                   item.detRemainingDays(),
                                   item.detOverdueDays()) << '\n';
        }
    }

    if (!report.missingTariffItems().empty()) {
        output << "\nLo hang thieu cau hinh bieu phi (" << report.missingTariffItems().size() << "):\n";
        for (std::size_t i = 0; i < report.missingTariffItems().size(); ++i) {
            const MissingTariffAlertItem& item = report.missingTariffItems()[i];
            output << "  " << (i + 1) << ". Shipment=" << item.shipmentId()
                   << " | Booking=" << item.bookingId()
                   << " | Customer=" << item.customerId()
                   << " | Container=" << item.containerId()
                   << " | Line=" << item.shippingLineId()
                   << " | Route=" << item.routeId()
                   << " | Cap cang=" << item.arrivedAt().toString() << '\n'
                   << "     Chi tiet: " << item.missingTariffDetail() << '\n';
        }
    }
}

void DocumentsMenu::showOperationResult(const DebitNoteOperationResult& result,
                                        std::ostream& output) const {
    output << "\n--- KET QUA THAO TAC CHUNG TU ---\n"
           << "Thao tac         : " << result.operationType() << '\n'
           << "Ket qua          : " << (result.succeeded() ? "THANH CONG" : "THAT BAI") << '\n';
    if (result.debitNoteId().has_value()) {
        output << "Ma Debit Note    : " << *result.debitNoteId() << '\n';
    }
    if (result.adjustmentId().has_value()) {
        output << "Ma Adjustment    : " << *result.adjustmentId() << '\n';
    }
    output << "Ghi Audit Log    : " << (result.auditLogged() ? "DA GHI" : "THAT BAI (EC-17)") << '\n'
           << "Thong bao        : " << result.message() << '\n';
}

void DocumentsMenu::handleScanDemDetAlerts(const std::string& rawRoleCode,
                                           std::istream& input,
                                           std::ostream& output) const {
    output << "Nhap nguong canh bao (so ngay, Enter de dung mac dinh "
           << DemDetAlertService::kDefaultWarningThresholdDays << "): ";
    std::string thresholdLine;
    if (!readLine(input, thresholdLine)) {
        output << "\nDa huy quet canh bao (het du lieu nhap).\n";
        return;
    }

    int thresholdDays = DemDetAlertService::kDefaultWarningThresholdDays;
    const std::string trimmed = text::trimAscii(thresholdLine);
    if (!trimmed.empty()) {
        if (!parseStrictInt(trimmed, thresholdDays)) {
            output << "[LOI] Nguong canh bao phai la so nguyen hop le.\n";
            return;
        }
    }

    const DemDetAlertReport report = demDetAlertService_.scanAlerts(rawRoleCode, thresholdDays);
    showDemDetAlertReport(report, output);
}

void DocumentsMenu::handleCreateDraftDebitNote(const std::string& rawRoleCode,
                                               std::istream& input,
                                               std::ostream& output) {
    std::string debitNoteId;
    std::string shipmentId;
    std::string correlationInput;

    output << "Nhap ma Debit Note nhap: ";
    if (!readLine(input, debitNoteId)) {
        output << "\nDa huy thao tac (het du lieu nhap).\n";
        return;
    }
    output << "Nhap ma lo hang (Shipment ID): ";
    if (!readLine(input, shipmentId)) {
        output << "\nDa huy thao tac (het du lieu nhap).\n";
        return;
    }
    output << "Nhap ma truy vet (Correlation ID, Enter de tu dong sinh): ";
    if (!readLine(input, correlationInput)) {
        output << "\nDa huy thao tac (het du lieu nhap).\n";
        return;
    }

    const std::string correlationId = resolveCorrelationId(correlationInput);
    const DebitNoteOperationResult result = debitNoteService_.createDraftDebitNote(
        rawRoleCode, debitNoteId, shipmentId, correlationId);
    showOperationResult(result, output);
}

void DocumentsMenu::handleAddAdjustment(const std::string& rawRoleCode,
                                        std::istream& input,
                                        std::ostream& output) {
    std::string debitNoteId;
    std::string adjustmentId;
    std::string feeItemId;
    std::string amountLine;
    std::string reason;
    std::string correlationInput;

    output << "Nhap ma Debit Note nhap: ";
    if (!readLine(input, debitNoteId)) {
        output << "\nDa huy thao tac (het du lieu nhap).\n";
        return;
    }
    output << "Nhap ma phieu dieu chinh (Adjustment ID): ";
    if (!readLine(input, adjustmentId)) {
        output << "\nDa huy thao tac (het du lieu nhap).\n";
        return;
    }
    output << "Nhap ma khoan phi can dieu chinh (VD: FREIGHT, DEM, DET, SURCHARGE_THC): ";
    if (!readLine(input, feeItemId)) {
        output << "\nDa huy thao tac (het du lieu nhap).\n";
        return;
    }
    output << "Nhap so tien dieu chinh (VND, co the am hoac duong): ";
    if (!readLine(input, amountLine)) {
        output << "\nDa huy thao tac (het du lieu nhap).\n";
        return;
    }

    std::int64_t adjustmentAmount = 0;
    if (!parseStrictInt64(text::trimAscii(amountLine), adjustmentAmount)) {
        output << "[LOI] So tien dieu chinh phai la so nguyen 64-bit hop le.\n";
        return;
    }

    output << "Nhap ly do dieu chinh: ";
    if (!readLine(input, reason)) {
        output << "\nDa huy thao tac (het du lieu nhap).\n";
        return;
    }
    output << "Nhap ma truy vet (Correlation ID, Enter de tu dong sinh): ";
    if (!readLine(input, correlationInput)) {
        output << "\nDa huy thao tac (het du lieu nhap).\n";
        return;
    }

    const std::string correlationId = resolveCorrelationId(correlationInput);
    const DebitNoteOperationResult result = debitNoteService_.addAdjustment(
        rawRoleCode,
        debitNoteId,
        adjustmentId,
        feeItemId,
        adjustmentAmount,
        reason,
        correlationId);
    showOperationResult(result, output);
}

void DocumentsMenu::handleIssueDebitNote(const std::string& rawRoleCode,
                                         std::istream& input,
                                         std::ostream& output) {
    std::string draftId;
    std::string issuedId;
    std::string correlationInput;

    output << "Nhap ma Debit Note nhap can phat hanh: ";
    if (!readLine(input, draftId)) {
        output << "\nDa huy thao tac (het du lieu nhap).\n";
        return;
    }
    output << "Nhap ma Debit Note phat hanh moi: ";
    if (!readLine(input, issuedId)) {
        output << "\nDa huy thao tac (het du lieu nhap).\n";
        return;
    }
    output << "Nhap ma truy vet (Correlation ID, Enter de tu dong sinh): ";
    if (!readLine(input, correlationInput)) {
        output << "\nDa huy thao tac (het du lieu nhap).\n";
        return;
    }

    const std::string correlationId = resolveCorrelationId(correlationInput);
    const DebitNoteOperationResult result = debitNoteService_.issueDebitNote(
        rawRoleCode, draftId, issuedId, correlationId);
    showOperationResult(result, output);
}

void DocumentsMenu::handleLookupByDebitNoteId(const std::string& rawRoleCode,
                                              std::istream& input,
                                              std::ostream& output) {
    output << "Nhap ma Debit Note can tra cuu: ";
    std::string debitNoteId;
    if (!readLine(input, debitNoteId)) {
        output << "\nDa huy tra cuu (het du lieu nhap).\n";
        return;
    }

    std::string errorMsg;
    const std::string correlationId = resolveCorrelationId("");
    const DebitNote* dn = debitNoteService_.findDebitNoteById(
        rawRoleCode, debitNoteId, correlationId, &errorMsg);
    if (!errorMsg.empty()) {
        output << "[TU CHOI] " << errorMsg << '\n';
        return;
    }
    if (dn == nullptr) {
        output << "[THONG BAO] Khong tim thay Debit Note voi ma: "
               << text::trimAscii(debitNoteId) << '\n';
        return;
    }
    showDebitNoteDetail(*dn, output);
}

void DocumentsMenu::handleLookupByShipmentId(const std::string& rawRoleCode,
                                             std::istream& input,
                                             std::ostream& output) {
    output << "Nhap ma lo hang (Shipment ID) can tra cuu: ";
    std::string shipmentId;
    if (!readLine(input, shipmentId)) {
        output << "\nDa huy tra cuu (het du lieu nhap).\n";
        return;
    }

    std::string errorMsg;
    const std::string correlationId = resolveCorrelationId("");
    const std::vector<const DebitNote*> notes =
        debitNoteService_.findDebitNotesByShipmentId(
            rawRoleCode, shipmentId, correlationId, &errorMsg);
    if (!errorMsg.empty()) {
        output << "[TU CHOI] " << errorMsg << '\n';
        return;
    }
    if (notes.empty()) {
        output << "[THONG BAO] Khong co Debit Note nao cho lo hang: "
               << text::trimAscii(shipmentId) << '\n';
        return;
    }

    output << "\nTim thay " << notes.size() << " Debit Note cho lo hang "
           << text::trimAscii(shipmentId) << ":\n";
    for (const DebitNote* dn : notes) {
        if (dn != nullptr) {
            showDebitNoteDetail(*dn, output);
        }
    }
}

std::string DocumentsMenu::resolveCorrelationId(const std::string& rawInput) {
    const std::string trimmed = text::trimAscii(rawInput);
    if (!trimmed.empty()) {
        return trimmed;
    }
    ++correlationSequence_;
    return "DOC-UI-" + std::to_string(correlationSequence_);
}

} // namespace logistics
