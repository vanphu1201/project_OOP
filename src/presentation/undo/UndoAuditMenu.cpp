#include "presentation/undo/UndoAuditMenu.h"

#include "domain/common/DateTime.h"
#include "domain/common/Role.h"

#include <cctype>
#include <cstdint>
#include <exception>
#include <string>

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
bool parseStrictInt64(const std::string& text, std::int64_t& value) noexcept {
    if (text.empty()) {
        return false;
    }
    if (std::isspace(static_cast<unsigned char>(text.front())) ||
        std::isspace(static_cast<unsigned char>(text.back()))) {
        return false;
    }
    try {
        std::size_t processed = 0;
        const long long parsed = std::stoll(text, &processed, 10);
        if (processed != text.size()) {
            return false;
        }
        value = static_cast<std::int64_t>(parsed);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

const char* actionKindToString(AuditActionKind kind) noexcept {
    switch (kind) {
        case AuditActionKind::Create:
            return "Create";
        case AuditActionKind::Update:
            return "Update";
        case AuditActionKind::Delete:
            return "Delete";
        case AuditActionKind::Replace:
            return "Replace";
        case AuditActionKind::Reject:
            return "Reject";
    }
    return "Unknown";
}

} // namespace

UndoAuditMenu::UndoAuditMenu(UndoService& undoService,
                             AuditLog& auditLog,
                             const IClock& clock,
                             SimulatedClock* simulatedClock) noexcept
    : undoService_(undoService),
      auditLog_(auditLog),
      clock_(clock),
      simulatedClock_(simulatedClock) {}

void UndoAuditMenu::run(const std::string& rawRoleCode,
                        std::istream& input,
                        std::ostream& output) {
    while (true) {
        const std::string clockMode =
            (simulatedClock_ != nullptr) ? "Demo (SimulatedClock)" : "Thuc thi (SystemClock)";
        output << "\n=== YCTC5: HOAN TAC, NHAT KY & DONG HO ===\n"
               << "Vai tro hien tai: " << (rawRoleCode.empty() ? "(trong)" : rawRoleCode) << '\n'
               << "Che do dong ho  : " << clockMode << '\n'
               << "Thoi gian       : " << clock_.now().toString() << '\n'
               << "Cho hoan tac    : NVDH=" << undoService_.pendingCount(Role::NVDH)
               << " | NVCT=" << undoService_.pendingCount(Role::NVCT) << '\n'
               << "1. Xem trang thai ngan xep hoan tac\n"
               << "2. Hoan tac thao tac gan nhat (Undo LIFO)\n"
               << "3. Xem toan bo nhat ky nghiep vu (Audit Log)\n"
               << "4. Tra cuu nhat ky theo correlationId\n"
               << "5. Tra cuu nhat ky theo objectId\n"
               << "6. Xem thong tin dong ho hien tai\n"
               << "7. Dieu khien dong ho mo phong (chi che do Demo)\n"
               << "0. Quay lai\n"
               << "Chon: ";

        std::string choice;
        if (!readLine(input, choice)) {
            output << '\n';
            break;
        }

        if (choice == "0") {
            break;
        } else if (choice == "1") {
            showUndoStatus(rawRoleCode, output);
        } else if (choice == "2") {
            handleUndo(rawRoleCode, input, output);
        } else if (choice == "3") {
            try {
                showAuditEntries(auditLog_.getAllEntries(), output);
            } catch (const std::exception& ex) {
                output << "Loi doc nhat ky: " << ex.what() << '\n';
            }
        } else if (choice == "4") {
            output << "Nhap correlationId: ";
            std::string correlationId;
            if (!readLine(input, correlationId)) {
                output << '\n';
                break;
            }
            try {
                showAuditEntries(auditLog_.findByCorrelationId(correlationId), output);
            } catch (const std::exception& ex) {
                output << "Loi doc nhat ky: " << ex.what() << '\n';
            }
        } else if (choice == "5") {
            output << "Nhap objectId: ";
            std::string objectId;
            if (!readLine(input, objectId)) {
                output << '\n';
                break;
            }
            try {
                showAuditEntries(auditLog_.findByObjectId(objectId), output);
            } catch (const std::exception& ex) {
                output << "Loi doc nhat ky: " << ex.what() << '\n';
            }
        } else if (choice == "6") {
            showClockStatus(output);
        } else if (choice == "7") {
            handleClockControl(input, output);
        } else {
            output << "Lua chon khong hop le.\n";
        }
    }
}

void UndoAuditMenu::showUndoStatus(const std::string& rawRoleCode, std::ostream& output) const {
    output << "--- Trang thai ngan xep hoan tac ---\n"
           << "Vai tro phien: " << (rawRoleCode.empty() ? "(trong)" : rawRoleCode) << '\n'
           << "NVDH: " << undoService_.pendingCount(Role::NVDH)
           << (undoService_.canUndo(Role::NVDH) ? " (co the Undo)" : " (trong)") << '\n'
           << "NVCT: " << undoService_.pendingCount(Role::NVCT)
           << (undoService_.canUndo(Role::NVCT) ? " (co the Undo)" : " (trong)") << '\n';
}

void UndoAuditMenu::showAuditEntries(const std::vector<AuditLogEntry>& entries,
                                     std::ostream& output) const {
    if (entries.empty()) {
        output << "Khong co ban ghi nhat ky nao.\n";
        return;
    }
    output << "--- Nhat ky nghiep vu (" << entries.size() << " ban ghi) ---\n";
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const AuditLogEntry& entry = entries[i];
        output << '[' << (i + 1) << "] " << entry.timestamp().toString()
               << " | role=" << (entry.roleCode().empty() ? "(trong)" : entry.roleCode())
               << " | op=" << entry.operationType()
               << " | action=" << actionKindToString(entry.actionKind())
               << " | corr=" << entry.correlationId()
               << " | status=" << (entry.succeeded() ? "THANH CONG" : "BI TU CHOI");
        if (!entry.succeeded()) {
            output << " | reason=" << entry.rejectionReason();
        }
        output << '\n';
        for (const auto& obj : entry.affectedObjects()) {
            output << "    - " << obj.objectType() << ':' << obj.objectId()
                   << " | before=\"" << obj.beforeValue()
                   << "\" | after=\"" << obj.afterValue() << "\"\n";
        }
    }
}

void UndoAuditMenu::showClockStatus(std::ostream& output) const {
    output << "--- Thong tin dong ho ---\n"
           << "Che do: "
           << ((simulatedClock_ != nullptr) ? "Demo (SimulatedClock)" : "Thuc thi (SystemClock)")
           << '\n'
           << "Thoi gian hien tai: " << clock_.now().toString() << '\n';
}

void UndoAuditMenu::handleUndo(const std::string& rawRoleCode,
                               std::istream& input,
                               std::ostream& output) {
    output << "Nhap correlationId cho luot hoan tac: ";
    std::string correlationId;
    if (!readLine(input, correlationId)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    try {
        const UndoResult result = undoService_.undoLast(rawRoleCode, correlationId);
        printUndoResult(result, output);
    } catch (const std::exception& ex) {
        output << "Loi hoan tac: " << ex.what() << '\n';
    }
}

void UndoAuditMenu::handleClockControl(std::istream& input, std::ostream& output) {
    if (simulatedClock_ == nullptr) {
        output << "Che do thuc thi dung SystemClock, khong cho phep tua dong ho.\n";
        return;
    }

    output << "\n--- Dieu khien dong ho mo phong (SimulatedClock) ---\n"
           << "Thoi gian hien tai: " << clock_.now().toString() << '\n'
           << "1. Tien them so ngay\n"
           << "2. Tien them so gio\n"
           << "3. Tien them so phut\n"
           << "4. Nhay toi moc thoi gian (YYYY-MM-DD HH:MM:SS)\n"
           << "0. Quay lai\n"
           << "Chon: ";

    std::string choice;
    if (!readLine(input, choice)) {
        output << '\n';
        return;
    }
    if (choice == "0") {
        return;
    }

    try {
        if (choice == "1" || choice == "2" || choice == "3") {
            const char* label = (choice == "1") ? "ngay" : (choice == "2") ? "gio" : "phut";
            output << "Nhap so " << label << " muon tien (>= 0): ";
            std::string rawDelta;
            if (!readLine(input, rawDelta)) {
                output << "\nDa huy thao tac do ket thuc luong nhap.\n";
                return;
            }
            std::int64_t delta = 0;
            if (!parseStrictInt64(rawDelta, delta)) {
                output << "Loi: Gia tri so nguyen khong hop le.\n";
                return;
            }
            if (choice == "1") {
                simulatedClock_->advanceDays(delta);
            } else if (choice == "2") {
                simulatedClock_->advanceHours(delta);
            } else {
                simulatedClock_->advanceMinutes(delta);
            }
            output << "Da cap nhat thoi gian: " << clock_.now().toString() << '\n';
        } else if (choice == "4") {
            output << "Nhap moc thoi gian dich (YYYY-MM-DD HH:MM:SS hoac YYYY-MM-DD): ";
            std::string rawTarget;
            if (!readLine(input, rawTarget)) {
                output << "\nDa huy thao tac do ket thuc luong nhap.\n";
                return;
            }
            const DateTime target = DateTime::parse(rawTarget);
            simulatedClock_->advanceTo(target);
            output << "Da cap nhat thoi gian: " << clock_.now().toString() << '\n';
        } else {
            output << "Lua chon khong hop le.\n";
        }
    } catch (const std::exception& ex) {
        output << "Loi dieu khien dong ho: " << ex.what() << '\n';
    }
}

void UndoAuditMenu::printUndoResult(const UndoResult& result, std::ostream& output) const {
    if (result.succeeded()) {
        output << "HOAN TAC THANH CONG [" << result.operationType() << "]\n";
    } else {
        output << "BI TU CHOI [" << result.operationType() << "]: "
               << result.rejectionReason() << '\n';
    }
    for (const auto& obj : result.affectedObjects()) {
        output << "  - " << obj.objectType() << ':' << obj.objectId()
               << " | before=\"" << obj.beforeValue()
               << "\" | after=\"" << obj.afterValue() << "\"\n";
    }
}

} // namespace logistics
