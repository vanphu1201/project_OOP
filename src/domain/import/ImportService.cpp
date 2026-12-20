#include "domain/import/ImportService.h"
#include "domain/transport/ContainerService.h"
#include "domain/booking/BookingShipmentService.h"
#include "domain/audit/AuditLog.h"
#include <exception>
#include <utility>
#include <vector>
#include <string>

namespace logistics {
ImportService::ImportService(const ICsvReader& reader, const ImportValidator& validator,
                             ContainerService& containers, BookingShipmentService& bookings, AuditLog& audit)
    : reader_(reader), validator_(validator), containers_(containers), bookings_(bookings), audit_(audit) {}
bool ImportService::record(const std::string& role, const std::string& action,
                           const std::string& id, bool result, const std::string& reason) noexcept {
    try {
        const auto objectId = id.find_first_not_of(" \t\r\n") == std::string::npos
            ? std::string("Import") : id;
        const auto correlationId = action + ":" + objectId;
        // Nhật ký lượt nhập, không thay thế nhật ký nghiệp vụ của Service gốc.
        std::vector<AffectedObjectChange> changes;
        changes.emplace_back("Import", objectId, "",
                             result ? (action == "ImportRow" ? "Imported" : "Completed") : "");
        if (result) {
            const auto parsedRole = parseRole(role);
            if (!parsedRole) return false;
            return audit_.recordSuccess(*parsedRole, action, correlationId,
                                        AuditActionKind::Update, std::move(changes));
        }
        return audit_.recordFailure(role, action, correlationId, std::move(changes), reason);
    } catch (...) { return false; }
}
ImportReport ImportService::reject(const std::string& role, const std::string& reason) {
    const bool logged = record(role, "Import", "", false, reason);
    return {logged ? ImportStatus::Rejected : ImportStatus::AuditFailed, {},
            logged ? reason : reason + "; khong ghi duoc audit"};
}
ImportReport ImportService::previewImport(const std::string& roleCode, ImportKind kind, const std::string& path) {
    pendingRows_.clear();
    pendingKind_.reset();
    if (roleCode != "NVDH") return reject(roleCode, "Khong du quyen");
    try {
        auto rows = validator_.validate(reader_.read(path), kind);
        ImportReport report(ImportStatus::Preview, rows, "Cho xac nhan");
        pendingRows_ = std::move(rows);
        pendingKind_ = kind;
        return report;
    } catch (const std::exception& ex) { return reject(roleCode, ex.what()); }
}
ImportReport ImportService::confirmImport(const std::string& roleCode, bool confirmed) {
    if (roleCode != "NVDH") {
        pendingRows_.clear();
        pendingKind_.reset();
        return reject(roleCode, "Khong du quyen");
    }
    if (!pendingKind_) return reject(roleCode, "Khong co lan nhap cho xac nhan");
    const auto kind = *pendingKind_;
    pendingKind_.reset();
    auto rows = std::move(pendingRows_);
    pendingRows_.clear();
    if (!confirmed) {
        const bool logged = record(roleCode, "CancelImport", "", false, "Nguoi dung huy");
        return {logged ? ImportStatus::Cancelled : ImportStatus::AuditFailed, std::move(rows),
                logged ? "Da huy nhap" : "Da huy nhap; khong ghi duoc audit"};
    }
    // Các Service gốc sở hữu giao dịch từng bản ghi; không mở giao dịch lồng nhau.
    bool auditOk = true;
    for (auto& row : rows) {
        auto rejectRow = [&](const std::string& reason) {
            row.status = ImportRowStatus::Invalid;
            row.errors.push_back({row.row.line, "import", row.objectId, reason});
        };
        if (row.status == ImportRowStatus::Valid) {
            try {
                auto checked = validator_.validateRow(row.row, kind);
                if (checked.status == ImportRowStatus::Invalid) row = std::move(checked);
                else if (kind == ImportKind::Container) {
                    containers_.registerContainer(row.objectId, row.row.fields[1] == "OutOfService");
                    row.status = ImportRowStatus::Imported;
                } else {
                    const auto request = ImportValidator::parseBooking(row.row);
                    const auto result = bookings_.createBookingAndShipment(
                        roleCode, request.customerId, request.shippingLineId, request.routeId,
                        request.cutOffTime, request.cargoItems);
                    if (result.succeeded()) {
                        row.status = ImportRowStatus::Imported;
                        row.objectId = result.bookingId().value();
                    } else if (result.status() == BookingShipmentStatus::AuditLogFailed &&
                               result.bookingId() && result.booking() && result.shipment()) {
                        // Service của Phúc đã commit Booking và Shipment, nhưng audit thất bại.
                        row.status = ImportRowStatus::Imported;
                        row.objectId = *result.bookingId();
                        auditOk = false;
                        break;
                    } else {
                        rejectRow(result.message());
                        if (!result.auditLogged()) {
                            auditOk = false;
                            break;
                        }
                    }
                }
            } catch (const std::exception& ex) { rejectRow(ex.what()); }
        }
        const bool imported = row.status == ImportRowStatus::Imported;
        const std::string reason = imported ? "" : row.errors.front().reason;
        // Ghi nhật ký lượt nhập sau khi Service gốc trả kết quả.
        if (!record(roleCode, "ImportRow", row.objectId, imported, reason)) {
            auditOk = false;
            break;
        }
    }
    if (!record(roleCode, "ImportComplete", "", auditOk, "Loi ghi nhat ky import")) auditOk = false;
    return {auditOk ? ImportStatus::Completed : ImportStatus::AuditFailed, std::move(rows),
            auditOk ? "Ket thuc nhap" : "Loi audit; kiem tra cac dong da luu, khong tu dong thu lai"};
}
}
