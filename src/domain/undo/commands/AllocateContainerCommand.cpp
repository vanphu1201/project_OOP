#include "domain/undo/commands/AllocateContainerCommand.h"

#include "domain/booking/Shipment.h"
#include "domain/transport/Container.h"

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

std::string containerStatusToString(ContainerStatus status) noexcept {
    switch (status) {
        case ContainerStatus::Available:    return "Available";
        case ContainerStatus::InUse:        return "InUse";
        case ContainerStatus::OutOfService: return "OutOfService";
    }
    return "Unknown";
}

std::string snapshotShipmentLink(const Shipment& shipment) {
    return "status=" + std::string(toString(shipment.getStatus()))
         + ";containerId=" + shipment.getContainerId().value_or("");
}

std::string snapshotContainer(const Container& container) {
    return "status=" + containerStatusToString(container.getStatus())
         + ";routeId=" + container.getShippingRouteId()
         + ";shipmentId=" + container.getShipmentId();
}

} // namespace

AllocateContainerCommand::AllocateContainerCommand(IDataRepository& repository,
                                                   std::string shipmentId,
                                                   std::string containerId)
    : repository_(repository),
      shipmentId_(std::move(shipmentId)),
      containerId_(std::move(containerId)) {
    if (isBlank(shipmentId_)) {
        throw std::invalid_argument("AllocateContainerCommand shipmentId must not be blank");
    }
    if (isBlank(containerId_)) {
        throw std::invalid_argument("AllocateContainerCommand containerId must not be blank");
    }
}

Role AllocateContainerCommand::allowedRole() const noexcept {
    return Role::NVDH;
}

UndoableOperationType AllocateContainerCommand::operationType() const noexcept {
    return UndoableOperationType::AllocateContainer;
}

std::string AllocateContainerCommand::description() const {
    return "Undo allocate Container " + containerId_ + " to Shipment " + shipmentId_;
}

UndoResult AllocateContainerCommand::undo() {
    static const std::string kOpName = "UNDO_ALLOCATE_CONTAINER";

    Shipment* shipment = repository_.findShipmentById(shipmentId_);
    Container* container = repository_.findContainerById(containerId_);

    if (shipment == nullptr || container == nullptr) {
        const std::string shSnap = (shipment != nullptr) ? snapshotShipmentLink(*shipment) : "";
        const std::string ctSnap = (container != nullptr) ? snapshotContainer(*container) : "";
        const std::string reason = (shipment == nullptr && container == nullptr)
            ? "Shipment and Container not found"
            : (shipment == nullptr ? "Shipment not found" : "Container not found");
        return UndoResult::failure(
            kOpName,
            {
                AffectedObjectChange("Shipment", shipmentId_, shSnap, shSnap),
                AffectedObjectChange("Container", containerId_, ctSnap, ctSnap)
            },
            reason
        );
    }

    const std::string shBefore = snapshotShipmentLink(*shipment);
    const std::string ctBefore = snapshotContainer(*container);

    if (shipment->getStatus() != ShipmentStatus::BookingIssued) {
        return UndoResult::failure(
            kOpName,
            {
                AffectedObjectChange("Shipment", shipmentId_, shBefore, shBefore),
                AffectedObjectChange("Container", containerId_, ctBefore, ctBefore)
            },
            "Cannot undo container allocation after Shipment left BookingIssued state"
        );
    }

    const auto& linkedContainer = shipment->getContainerId();
    if (!linkedContainer.has_value() || *linkedContainer != containerId_) {
        return UndoResult::failure(
            kOpName,
            {
                AffectedObjectChange("Shipment", shipmentId_, shBefore, shBefore),
                AffectedObjectChange("Container", containerId_, ctBefore, ctBefore)
            },
            "Shipment is no longer linked to the original Container"
        );
    }

    if (!container->isInUse() || container->getShipmentId() != shipmentId_) {
        return UndoResult::failure(
            kOpName,
            {
                AffectedObjectChange("Shipment", shipmentId_, shBefore, shBefore),
                AffectedObjectChange("Container", containerId_, ctBefore, ctBefore)
            },
            "Container is no longer allocated to the original Shipment"
        );
    }

    // Hoàn tác nguyên tử hai chiều theo C-17, C-19 và YCTC5 (nằm trong TransactionScope của UndoService).
    // Chụp snapshot TRƯỚC khi gọi save* vì Repository dùng unique_ptr có thể thay thế và giải phóng đối tượng cũ.
    shipment->detachContainer();
    container->release();
    const std::string shAfter = snapshotShipmentLink(*shipment);
    const std::string ctAfter = snapshotContainer(*container);
    repository_.saveShipment(*shipment);
    repository_.saveContainer(*container);

    return UndoResult::success(
        kOpName,
        {
            AffectedObjectChange("Shipment", shipmentId_, shBefore, shAfter),
            AffectedObjectChange("Container", containerId_, ctBefore, ctAfter)
        }
    );
}

} // namespace logistics
