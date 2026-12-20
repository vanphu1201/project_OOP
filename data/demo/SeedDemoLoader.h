#pragma once
// Bộ nạp tạm cho demo độc lập, không phải codec persistence chính thức.
#include "domain/interfaces/IDataRepository.h"
#include "domain/transport/Container.h"
#include "domain/transport/ShippingLine.h"
#include "domain/transport/ShippingRoute.h"
#include "infrastructure/persistence/codecs/BookingCodec.h"
#include "infrastructure/persistence/codecs/CustomerCodec.h"
#include "infrastructure/persistence/codecs/CustomerOperationCodec.h"
#include "infrastructure/persistence/codecs/DebitNoteCodec.h"
#include "infrastructure/persistence/codecs/ShipmentCodec.h"
#include "infrastructure/persistence/codecs/TariffCodec.h"
#include "infrastructure/persistence/codecs/BookingCustomerCodecUtils.h"
#include <filesystem>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace logistics::seed_demo {
inline void require(bool valid, const std::string& message) {
    if (!valid) throw std::runtime_error("Seed: " + message);
}
inline std::vector<std::vector<std::string>> rows(const std::filesystem::path& path, size_t count) {
    auto lines = codec_utils::readLinesFromCodecFile(path);
    require(lines.has_value() && !lines->empty(), "missing or empty " + path.string());
    std::vector<std::vector<std::string>> result;
    for (const auto& line : *lines) {
        auto fields = codec_utils::splitEscapedCodecFields(line, '|');
        require(fields.size() == count, "wrong field count " + path.string());
        result.push_back(std::move(fields));
    }
    return result;
}
inline std::vector<std::string> list(const std::string& value) {
    if (value.empty()) return {};
    return codec_utils::splitEscapedCodecFields(value, ';');
}
inline ContainerStatus status(const std::string& value) {
    if (value == "Available") return ContainerStatus::Available;
    if (value == "InUse") return ContainerStatus::InUse;
    if (value == "OutOfService") return ContainerStatus::OutOfService;
    throw std::runtime_error("Seed: invalid container status");
}

inline void load(IDataRepository& repository, const std::filesystem::path& seed) {
    require(repository.getAllCustomers().empty() && repository.getAllBookings().empty() &&
            repository.getAllShipments().empty() && repository.getAllCustomerOperations().empty() &&
            repository.getAllContainers().empty() && repository.getAllShippingLines().empty() &&
            repository.getAllShippingRoutes().empty() && repository.getAllTariffs().empty() &&
            repository.getAllDebitNotes().empty(), "repository must be empty");
    // Sáu loại dùng đúng codec của nhóm. Ba loại vận tải dùng schema tạm của bộ demo.
    const auto customers = CustomerCodec::loadFromFile(seed / "customers.txt");
    const auto bookings = BookingCodec::loadFromFile(seed / "bookings.txt");
    const auto shipments = ShipmentCodec::loadFromFile(seed / "shipments.txt");
    const auto operations = CustomerOperationCodec::loadFromFile(seed / "customer_operations.txt");
    const auto tariffs = TariffCodec::loadFromFile(seed / "tariffs.txt");
    auto notes = DebitNoteCodec::loadFromFile(seed / "debit_notes.txt");
    require(customers.size()==8 && bookings.size()==12 && shipments.size()==12 &&
            operations.size()==12 && tariffs.size()==5 && notes.size()==3, "unexpected seed counts");
    for (const auto& r : rows(seed/"shipping_lines.txt", 3)) {
        require(!repository.existsShippingLine(r[0]), "duplicate shipping line");
        repository.saveShippingLine(ShippingLine(r[0], r[1], list(r[2])));
    }
    for (const auto& r : rows(seed/"shipping_routes.txt", 4)) {
        const auto km = codec_utils::parseStrictInt64(r[2]);
        require(km > 0 && km <= std::numeric_limits<int>::max(), "invalid distance");
        require(!repository.existsShippingRoute(r[0]), "duplicate shipping route");
        repository.saveShippingRoute(ShippingRoute(r[0], r[1], static_cast<int>(km), list(r[3])));
    }
    for (const auto* l : repository.getAllShippingLines())
        for (const auto& route : l->getOperatingShippingRouteIds()) {
            const auto* r = repository.findShippingRouteById(route);
            require(r && r->isOperatedBy(l->getShippingLineId()), "line/route link mismatch");
        }
    for (const auto* r : repository.getAllShippingRoutes())
        for (const auto& line : r->getOperatingShippingLineIds()) {
            const auto* l = repository.findShippingLineById(line);
            require(l && l->operatesShippingRoute(r->getShippingRouteId()), "route/line link mismatch");
        }
    for (const auto& c : customers) repository.saveCustomer(c);
    for (const auto& t : tariffs) {
        const auto* route = repository.findShippingRouteById(t.getRouteId());
        require(route && route->isOperatedBy(t.getShippingLineId()), "invalid tariff reference");
        repository.saveTariff(t);
    }
    for (const auto& b : bookings) {
        const auto* r = repository.findShippingRouteById(b.getRouteId());
        require(repository.existsCustomer(b.getCustomerId()) && r &&
                r->isOperatedBy(b.getShippingLineId()), "invalid booking reference");
        repository.saveBooking(b);
    }
    for (const auto& s : shipments) {
        const auto* b = repository.findBookingById(s.getShipmentId());
        require(b && b->getRouteId()==s.getRouteId() &&
                b->getShippingLineId()==s.getShippingLineId() &&
                b->getBookingDate()==s.getCreatedAt(), "shipment/booking mismatch");
        require((b->getStatus()==BookingStatus::Cancelled)==(s.getStatus()==ShipmentStatus::Cancelled),
                "shipment/booking status mismatch");
        repository.saveShipment(s);
    }
    for (const auto& r : rows(seed/"containers.txt", 4)) {
        require(!repository.existsContainer(r[0]), "duplicate container");
        Container c(r[0], status(r[1]), r[2], r[3]);
        if (c.isInUse()) {
            const auto* s = repository.findShipmentById(c.getShipmentId());
            require(s && s->getContainerId() && *s->getContainerId()==c.getContainerId() &&
                    s->getRouteId()==c.getShippingRouteId(), "invalid allocated container");
        }
        repository.saveContainer(c);
    }
    for (const auto& s : shipments) if (s.getContainerId()) {
        const auto* c=repository.findContainerById(*s.getContainerId());
        require(c && c->isInUse() && c->getShipmentId()==s.getShipmentId(), "shipment container mismatch");
    }
    for (auto& dn : notes) {
        const auto* s=repository.findShipmentById(dn->shipmentId());
        require(s && (s->getStatus()==ShipmentStatus::Completed ||
                      s->getStatus()==ShipmentStatus::Cancelled), "invalid debit note reference");
        repository.addDebitNote(std::move(dn));
    }
    for (const auto& op : operations) {
        const auto* b=repository.findBookingById(op.getBookingId());
        require(b && b->getCustomerId()==op.getCustomerId(), "invalid operation reference");
        if (op.getIssuedDebitNoteId()) {
            const auto* dn=repository.findDebitNoteById(*op.getIssuedDebitNoteId());
            require(dn && dn->status()==DebitNoteStatus::Issued &&
                    dn->shipmentId()==op.getBookingId(), "invalid issued debit note reference");
        }
        repository.saveCustomerOperation(op);
    }
    require(repository.getAllShippingLines().size()==3 && repository.getAllShippingRoutes().size()==4 &&
            repository.getAllContainers().size()==14 && repository.getAllTariffs().size()==5,
            "unexpected repository counts");
    std::cout << "SEED OK: Customers=8 Lines=3 Routes=4 Containers=14 Tariffs=5 "
                 "Bookings=12 Shipments=12 CustomerOperations=12 DebitNotes=3\n";
}
}
