#include "presentation/transport/TransportMenu.h"

#include <limits>
#include <string>
#include <vector>

namespace logistics::presentation::transport {

namespace {
void clearLine(std::istream& in) {
    in.clear();
    in.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
}

const char* severityLabel(DelaySeverity s) {
    switch (s) {
        case DelaySeverity::OnTime:
            return "OnTime";
        case DelaySeverity::MinorDelay:
            return "MinorDelay";
        case DelaySeverity::ModerateDelay:
            return "ModerateDelay";
        case DelaySeverity::SevereDelay:
            return "SevereDelay";
    }
    return "Unknown";
}
} // namespace

void runTransportMenu(ContainerService& containerService,
                      const ShipmentScheduleMonitor& monitor,
                      std::istream& in,
                      std::ostream& out) {
    std::vector<ShipmentScheduleSnapshot> snapshots;

    while (true) {
        out << "\n=== YCTC3: VAN TAI, CONTAINER & CANH BAO ===\n"
            << "1. Dang ky hang van chuyen\n"
            << "2. Dang ky tuyen van chuyen\n"
            << "3. Dang ky vo container\n"
            << "4. Phan bo container cho shipment\n"
            << "5. Thu hoi container\n"
            << "6. Them snapshot & xem bao cao cham lich\n"
            << "0. Thoat\n"
            << "Chon: ";

        int choice = -1;
        if (!(in >> choice)) {
            clearLine(in);
            continue;
        }
        clearLine(in);

        if (choice == 0) {
            break;
        }

        try {
            if (choice == 1) {
                std::string id, name, routeId;
                out << "Ma hang: ";
                std::getline(in, id);
                out << "Ten hang: ";
                std::getline(in, name);
                out << "Tuyen khai thac dau tien (co the de trong): ";
                std::getline(in, routeId);
                std::vector<std::string> routes;
                if (!routeId.empty()) {
                    routes.push_back(routeId);
                }
                containerService.registerShippingLine(id, name, routes);
                out << "OK.\n";
            } else if (choice == 2) {
                std::string id, name, lineId;
                int dist = 0;
                out << "Ma tuyen: ";
                std::getline(in, id);
                out << "Ten tuyen: ";
                std::getline(in, name);
                out << "Khoang cach (km): ";
                in >> dist;
                clearLine(in);
                out << "Ma hang khai thac: ";
                std::getline(in, lineId);
                containerService.registerShippingRoute(id, name, dist, {lineId});
                out << "OK.\n";
            } else if (choice == 3) {
                std::string id;
                int oos = 0;
                out << "Ma container: ";
                std::getline(in, id);
                out << "OutOfService? (0/1): ";
                in >> oos;
                clearLine(in);
                containerService.registerContainer(id, oos != 0);
                out << "OK.\n";
            } else if (choice == 4) {
                std::string cId, rId, sId;
                out << "Ma container: ";
                std::getline(in, cId);
                out << "Ma tuyen: ";
                std::getline(in, rId);
                out << "Ma shipment: ";
                std::getline(in, sId);
                containerService.allocateContainer(cId, rId, sId);
                out << "Da phan bo.\n";
            } else if (choice == 5) {
                std::string cId, expectedShip;
                out << "Ma container: ";
                std::getline(in, cId);
                out << "Expected shipmentId (co the de trong): ";
                std::getline(in, expectedShip);
                containerService.releaseContainer(cId, expectedShip);
                out << "Da thu hoi.\n";
            } else if (choice == 6) {
                ShipmentScheduleSnapshot snap;
                out << "Shipment ID: ";
                std::getline(in, snap.shipmentId);
                out << "Container ID: ";
                std::getline(in, snap.containerId);
                out << "Route ID: ";
                std::getline(in, snap.shippingRouteId);
                out << "Planned hours: ";
                in >> snap.plannedDurationHours;
                out << "Actual/Elapsed hours: ";
                in >> snap.actualOrElapsedHours;
                clearLine(in);
                snapshots.push_back(snap);

                DelaySummaryReport report = monitor.buildSummary(snapshots);
                out << "Tong: " << report.totalMonitored
                    << " | Tre: " << report.delayedCount
                    << " | Max tre (h): " << report.maxDelayHours
                    << " | TB tre (h): " << report.averageDelayHoursAmongDelayed << "\n";
                for (const auto& w : report.warnings) {
                    out << " - " << w.shipmentId << ": delay=" << w.delayHours
                        << "h (" << severityLabel(w.severity) << ")\n";
                }
            }
        } catch (const std::exception& ex) {
            out << "Loi: " << ex.what() << "\n";
        }
    }
}

} // namespace logistics::presentation::transport