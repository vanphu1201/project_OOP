#include "domain/import/ImportService.h"
#include "domain/transport/ContainerService.h"
#include "domain/booking/BookingShipmentService.h"
#include "domain/audit/AuditLog.h"
#include "domain/common/Role.h"
#include "domain/common/StringUtils.h"
#include <atomic>
#include <cstdint>
#include <exception>
#include <utility>
#include <vector>
#include <string>

namespace logistics {
namespace {
std::string safeReason(const std::string& reason) {
    return text::trimAscii(reason).empty() ? "Loi nghiep vu khong co mo ta" : reason;
}
}

ImportService::ImportService(const ICsvReader& reader, const ImportValidator& validator,
                             ContainerService& containers, BookingShipmentService& bookings, AuditLog& audit)
    : reader_(reader), validator_(validator), containers_(containers), bookings_(bookings), audit_(audit) {}

std::string ImportService::nextCorrelationId() const {
    static std::atomic<std::uint64_t> sequence{0};
    // Kiểm tra lịch sử để không dùng lại mã đã ghi từ phiên chạy trước.
    for (;;) {
        const auto candidate = "IMPORT-" + std::to_string(++sequence);
        if (audit_.findByCorrelationId(candidate).empty()) return candidate;
    }
}

bool ImportService::record(const std::string& role, const std::string& action,
                           const std::string& id, bool result, const std::string& reason,
                           const std::string& correlationId) noexcept {
    try {
        const auto objectId = text::trimAscii(id).empty() ? std::string("Import") : id;
        std::vector<AffectedObjectChange> changes;
        changes.emplace_back("Import", objectId, "",
                             result ? (action == "ImportRow" ? "Imported" : "Completed") : "");
        if (result) {
            const auto parsedRole = parseRole(role);
            if (!parsedRole) return false;
            return audit_.recordSuccess(*parsedRole, action, correlationId,
                                        AuditActionKind::Update, std::move(changes));
        }
        return audit_.recordFailure(role, action, correlationId, std::move(changes), safeReason(reason));
    } catch (...) { return false; }
}

ImportReport ImportService::reject(const std::string& role, const std::string& reason,
                                  const std::string& correlationId) {
    const auto message = safeReason(reason);
    const bool logged = record(role, "Import", "", false, message, correlationId);
    return {logged ? ImportStatus::Rejected : ImportStatus::AuditFailed, {},
            logged ? message : message + "; khong ghi duoc audit"};
}

ImportPreview ImportService::previewImport(const std::string& roleCode, ImportKind kind, const std::string& path) {
    std::string correlationId;
    try {
        correlationId = nextCorrelationId();
    } catch (const std::exception&) {
        return ImportPreview(kind, ImportReport(ImportStatus::AuditFailed, {},
                             "Khong doc duoc nhat ky de tao ma luot nhap"), "");
    }
    if (parseRole(roleCode) != Role::NVDH)
        return ImportPreview(kind, reject(roleCode, "Khong du quyen", correlationId), correlationId);
    try {
        auto rows = validator_.validate(reader_.read(path), kind);
        return ImportPreview(kind, ImportReport(ImportStatus::Preview, std::move(rows), "Cho xac nhan"),
                             correlationId);
    } catch (const std::exception& ex) {
        return ImportPreview(kind, reject(roleCode, ex.what(), correlationId), correlationId);
    }
}

ImportReport ImportService::confirmImport(const std::string& roleCode, ImportPreview& preview, bool confirmed) {
    const auto& correlationId = preview.correlationId_;
    if (correlationId.empty())
        return {ImportStatus::AuditFailed, {}, "Khong co ma luot nhap hop le"};
    // Sai quyền không được làm mất hoặc đánh dấu preview hợp lệ đã dùng.
    if (parseRole(roleCode) != Role::NVDH)
        return reject(roleCode, "Khong du quyen", correlationId);
    if (preview.getReport().getStatus() != ImportStatus::Preview)
        return reject(roleCode, "Ket qua kiem tra khong hop le", correlationId);
    if (preview.consumed_) return reject(roleCode, "Luot nhap da duoc xu ly", correlationId);

    const auto kind = preview.kind_;
    auto rows = preview.getReport().getRows();
    preview.consumed_ = true;
    if (!confirmed) {
        const bool logged = record(roleCode, "CancelImport", "", false, "Nguoi dung huy", correlationId);
        return {logged ? ImportStatus::Cancelled : ImportStatus::AuditFailed, std::move(rows),
                logged ? "Da huy nhap" : "Da huy nhap; khong ghi duoc audit"};
    }

    bool auditOk = true;
    for (auto& row : rows) {
        auto rejectRow = [&](const std::string& reason) {
            row.errors.push_back({row.row.line, "import", row.objectId, safeReason(reason)});
            row.status = ImportRowStatus::Invalid;
        };
        bool committed = false;
        bool bookingCalled = false;

        if (row.status == ImportRowStatus::Valid) {
            try {
                auto checked = validator_.validateRow(row.row, kind);
                if (checked.status == ImportRowStatus::Invalid) row = std::move(checked);
                else if (kind == ImportKind::Container) {
                    containers_.registerContainer(row.objectId, row.row.fields[1] == "OutOfService");
                    committed = true;
                    row.status = ImportRowStatus::Imported;
                } else {
                    const auto request = ImportValidator::parseBooking(row.row);
                    bookingCalled = true;
                    const auto result = bookings_.createBookingAndShipment(
                        roleCode, request.customerId, request.shippingLineId, request.routeId,
                        request.cutOffTime, request.cargoItems, correlationId);
                    committed = result.succeeded() ||
                        (result.status() == BookingShipmentStatus::AuditLogFailed &&
                         result.bookingId() && result.booking() && result.shipment());
                    bookingCalled = false;

                    if (committed) {
                        // Đã commit: không chuyển sang Invalid nếu thao tác hậu commit gặp lỗi.
                        row.status = ImportRowStatus::Imported;
                        row.objectId = result.bookingId().value();
                        if (!result.succeeded() || !result.auditLogged()) {
                            auditOk = false;
                            break;
                        }
                    } else {
                        rejectRow(result.message());
                        if (!result.auditLogged()) {
                            auditOk = false;
                            break;
                        }
                    }
                }
            } catch (const std::exception& ex) {
                if (committed || bookingCalled) {
                    // Ngoại lệ từ API Booking có thể phát sinh sau commit; không tự nhập lại.
                    if (committed) row.status = ImportRowStatus::Imported;
                    auditOk = false;
                    break;
                }
                rejectRow(ex.what());
            }
        }
        const bool imported = row.status == ImportRowStatus::Imported;
        const std::string reason = imported ? "" : row.errors.front().reason;
        if (!record(roleCode, "ImportRow", row.objectId, imported, reason, correlationId)) {
            auditOk = false;
            break;
        }
    }
    if (!record(roleCode, "ImportComplete", "", auditOk,
                "Loi audit hoac ket qua luu chua xac dinh", correlationId)) auditOk = false;
    return {auditOk ? ImportStatus::Completed : ImportStatus::AuditFailed, std::move(rows),
            auditOk ? "Ket thuc nhap" : "Loi audit/ket qua luu; kiem tra du lieu da luu, khong tu dong thu lai"};
}
}
