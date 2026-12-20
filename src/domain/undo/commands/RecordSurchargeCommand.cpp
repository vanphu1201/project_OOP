#include "domain/undo/commands/RecordSurchargeCommand.h"

#include "domain/booking/Shipment.h"
#include "domain/documents/DebitNote.h"

#include <cctype>
#include <stdexcept>
#include <utility>

namespace logistics {

namespace {

bool isBlank(const std::string& value) noexcept {
    if (value.empty()) {
        return true;
    }
    for (unsigned char ch : value) {
        if (!std::isspace(ch)) {
            return false;
        }
    }
    return true;
}

bool hasSurcharge(const Shipment& shipment, SurchargeType type) noexcept {
    for (const auto& record : shipment.getSurcharges()) {
        if (record.getSurchargeType() == type) {
            return true;
        }
    }
    return false;
}

bool hasAnyDebitNoteForShipment(const IDataRepository& repository, const std::string& shipmentId) {
    for (const DebitNote* dn : repository.getAllDebitNotes()) {
        if (dn != nullptr && dn->shipmentId() == shipmentId) {
            return true;
        }
    }
    return false;
}

std::string snapshotShipmentSurcharges(const Shipment& shipment) {
    std::string snap = "status=";
    snap.append(toString(shipment.getStatus()));
    snap += ";surcharges=[";
    const auto& records = shipment.getSurcharges();
    for (std::size_t i = 0; i < records.size(); ++i) {
        if (i > 0) {
            snap += ",";
        }
        snap.append(toString(records[i].getSurchargeType()));
    }
    snap += "]";
    return snap;
}

} // namespace

RecordSurchargeCommand::RecordSurchargeCommand(IDataRepository& repository,
                                               std::string shipmentId,
                                               SurchargeType surchargeType)
    : repository_(repository),
      shipmentId_(std::move(shipmentId)),
      surchargeType_(surchargeType) {
    if (isBlank(shipmentId_)) {
        throw std::invalid_argument("RecordSurchargeCommand shipmentId must not be blank");
    }
    if (!isValidSurchargeType(surchargeType_)) {
        throw std::invalid_argument("RecordSurchargeCommand surchargeType is invalid");
    }
}

Role RecordSurchargeCommand::allowedRole() const noexcept {
    return Role::NVDH;
}

UndoableOperationType RecordSurchargeCommand::operationType() const noexcept {
    return UndoableOperationType::RecordSurcharge;
}

std::string RecordSurchargeCommand::description() const {
    return "Undo record surcharge " + std::string(toString(surchargeType_)) + " on Shipment " + shipmentId_;
}

UndoResult RecordSurchargeCommand::undo() {
    static const std::string kOpName = "UNDO_RECORD_SURCHARGE";

    Shipment* shipment = repository_.findShipmentById(shipmentId_);
    if (shipment == nullptr) {
        return UndoResult::failure(
            kOpName,
            {AffectedObjectChange("Shipment", shipmentId_, "", "")},
            "Shipment not found"
        );
    }

    const std::string beforeSnap = snapshotShipmentSurcharges(*shipment);

    if (shipment->getStatus() == ShipmentStatus::Cancelled) {
        return UndoResult::failure(
            kOpName,
            {AffectedObjectChange("Shipment", shipmentId_, beforeSnap, beforeSnap)},
            "Cannot undo surcharge on a cancelled Shipment"
        );
    }

    if (hasAnyDebitNoteForShipment(repository_, shipmentId_)) {
        return UndoResult::failure(
            kOpName,
            {AffectedObjectChange("Shipment", shipmentId_, beforeSnap, beforeSnap)},
            "Cannot undo surcharge because a DebitNote already exists for this Shipment"
        );
    }

    if (!hasSurcharge(*shipment, surchargeType_)) {
        return UndoResult::failure(
            kOpName,
            {AffectedObjectChange("Shipment", shipmentId_, beforeSnap, beforeSnap)},
            "Original surcharge no longer exists on Shipment"
        );
    }

    // Chụp snapshot TRƯỚC khi gọi saveShipment vì Repository dùng unique_ptr có thể thay thế và giải phóng đối tượng cũ.
    shipment->removeSurcharge(surchargeType_);
    const std::string afterSnap = snapshotShipmentSurcharges(*shipment);
    repository_.saveShipment(*shipment);

    return UndoResult::success(
        kOpName,
        {AffectedObjectChange("Shipment", shipmentId_, beforeSnap, afterSnap)}
    );
}

} // namespace logistics
