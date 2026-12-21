#include "presentation/transport/TransportMenu.h"

#include <cstddef>
#include <exception>
#include <string>
#include <vector>

namespace logistics::presentation::transport {

namespace {

enum class ReadStatus {
    Ok,
    Invalid,
    Eof
};

bool readLine(std::istream& in, std::string& out) {
    if (!std::getline(in, out)) {
        return false;
    }
    if (!out.empty() && out.back() == '\r') {
        out.pop_back();
    }
    return true;
}

std::string trimAscii(const std::string& input) {
    const auto isSpace = [](unsigned char ch) {
        return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
    };
    std::size_t start = 0;
    while (start < input.size() && isSpace(static_cast<unsigned char>(input[start]))) {
        ++start;
    }
    std::size_t end = input.size();
    while (end > start && isSpace(static_cast<unsigned char>(input[end - 1]))) {
        --end;
    }
    return input.substr(start, end - start);
}

bool parseStrictInt(const std::string& raw, int& outValue) {
    const std::string trimmed = trimAscii(raw);
    if (trimmed.empty()) {
        return false;
    }
    try {
        std::size_t consumed = 0;
        const int parsed = std::stoi(trimmed, &consumed);
        if (consumed != trimmed.size()) {
            return false;
        }
        outValue = parsed;
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

ReadStatus readInt(std::istream& in, std::ostream& out, const char* prompt, int& value) {
    out << prompt;
    std::string line;
    if (!readLine(in, line)) {
        return ReadStatus::Eof;
    }
    if (!parseStrictInt(line, value)) {
        out << "Gia tri nhap khong hop le.\n";
        return ReadStatus::Invalid;
    }
    return ReadStatus::Ok;
}

const char* severityLabel(DelaySeverity s) {
    switch (s) {
        case DelaySeverity::OnTime:
            return "Dung han";
        case DelaySeverity::MinorDelay:
            return "Tre nhe";
        case DelaySeverity::ModerateDelay:
            return "Tre trung binh";
        case DelaySeverity::SevereDelay:
            return "Tre nghiem trong";
    }
    return "Khong xac dinh";
}

} // namespace

void runTransportMenu(ContainerService& containerService,
                      const ShipmentScheduleMonitor& monitor,
                      const std::string& rawRoleCode,
                      std::istream& in,
                      std::ostream& out) {
    std::vector<ShipmentScheduleSnapshot> snapshots;

    while (true) {
        out << "\nYCTC3: VAN TAI, CONTAINER & CANH BAO (Vai tro: "
            << (rawRoleCode.empty() ? "(trong)" : rawRoleCode) << ")\n"
            << "1. Dang ky hang van chuyen (NVDH)\n"
            << "2. Dang ky tuyen van chuyen (NVDH)\n"
            << "3. Dang ky vo container (NVDH)\n"
            << "4. Phan bo container cho lo hang (NVDH)\n"
            << "5. Thu hoi container (NVDH)\n"
            << "6. Them ban ghi tien do & xem bao cao cham lich (NVDH/NVCT)\n"
            << "0. Thoat\n"
            << "Chon: ";

        std::string rawChoice;
        if (!readLine(in, rawChoice)) {
            break;
        }
        const std::string choice = trimAscii(rawChoice);

        if (choice == "0") {
            break;
        }

        if (choice != "1" && choice != "2" && choice != "3" &&
            choice != "4" && choice != "5" && choice != "6") {
            out << "Lua chon khong hop le.\n";
            continue;
        }

        try {
            if (choice == "1") {
                std::string id, name, routeId;
                out << "Ma hang: ";
                if (!readLine(in, id)) {
                    break;
                }
                out << "Ten hang: ";
                if (!readLine(in, name)) {
                    break;
                }
                out << "Tuyen khai thac dau tien (co the de trong): ";
                if (!readLine(in, routeId)) {
                    break;
                }
                std::vector<std::string> routes;
                const std::string cleanRouteId = trimAscii(routeId);
                if (!cleanRouteId.empty()) {
                    routes.push_back(cleanRouteId);
                }
                containerService.registerShippingLine(id, name, routes, rawRoleCode);
                out << "Thanh cong.\n";
            } else if (choice == "2") {
                std::string id, name, lineId;
                int dist = 0;
                out << "Ma tuyen: ";
                if (!readLine(in, id)) {
                    break;
                }
                out << "Ten tuyen: ";
                if (!readLine(in, name)) {
                    break;
                }
                const ReadStatus distStatus = readInt(in, out, "Khoang cach (km): ", dist);
                if (distStatus == ReadStatus::Eof) {
                    break;
                }
                if (distStatus == ReadStatus::Invalid) {
                    continue;
                }
                out << "Ma hang khai thac: ";
                if (!readLine(in, lineId)) {
                    break;
                }
                std::vector<std::string> lines;
                const std::string cleanLineId = trimAscii(lineId);
                if (!cleanLineId.empty()) {
                    lines.push_back(cleanLineId);
                }
                containerService.registerShippingRoute(id, name, dist, lines, rawRoleCode);
                out << "Thanh cong.\n";
            } else if (choice == "3") {
                std::string id;
                int oos = 0;
                out << "Ma container: ";
                if (!readLine(in, id)) {
                    break;
                }
                const ReadStatus oosStatus =
                    readInt(in, out, "Ngung khai thac? (0=Khong, 1=Co): ", oos);
                if (oosStatus == ReadStatus::Eof) {
                    break;
                }
                if (oosStatus == ReadStatus::Invalid) {
                    continue;
                }
                if (oos != 0 && oos != 1) {
                    out << "Gia tri nhap khong hop le (chi nhap 0 hoac 1).\n";
                    continue;
                }
                containerService.registerContainer(id, oos == 1, rawRoleCode);
                out << "Thanh cong.\n";
            } else if (choice == "4") {
                std::string cId, rId, sId;
                out << "Ma container: ";
                if (!readLine(in, cId)) {
                    break;
                }
                out << "Ma tuyen: ";
                if (!readLine(in, rId)) {
                    break;
                }
                out << "Ma lo hang (shipment): ";
                if (!readLine(in, sId)) {
                    break;
                }
                containerService.allocateContainer(cId, rId, sId, rawRoleCode);
                out << "Da phan bo.\n";
            } else if (choice == "5") {
                std::string cId, expectedShip;
                out << "Ma container: ";
                if (!readLine(in, cId)) {
                    break;
                }
                out << "Ma lo hang mong doi (co the de trong): ";
                if (!readLine(in, expectedShip)) {
                    break;
                }
                containerService.releaseContainer(cId, expectedShip, rawRoleCode);
                out << "Da thu hoi.\n";
            } else if (choice == "6") {
                ShipmentScheduleSnapshot snap;
                out << "Ma lo hang (shipment): ";
                if (!readLine(in, snap.shipmentId)) {
                    break;
                }
                out << "Ma container: ";
                if (!readLine(in, snap.containerId)) {
                    break;
                }
                out << "Ma tuyen: ";
                if (!readLine(in, snap.shippingRouteId)) {
                    break;
                }
                const ReadStatus plannedStatus =
                    readInt(in, out, "Thoi gian du kien (gio): ", snap.plannedDurationHours);
                if (plannedStatus == ReadStatus::Eof) {
                    break;
                }
                if (plannedStatus == ReadStatus::Invalid) {
                    continue;
                }
                const ReadStatus elapsedStatus =
                    readInt(in, out, "Thoi gian thuc te/da troi qua (gio): ",
                            snap.actualOrElapsedHours);
                if (elapsedStatus == ReadStatus::Eof) {
                    break;
                }
                if (elapsedStatus == ReadStatus::Invalid) {
                    continue;
                }

                // Kiểm tra hợp lệ trước khi lưu vào danh sách snapshots
                (void)monitor.evaluate(snap);
                snapshots.push_back(snap);

                DelaySummaryReport report = monitor.buildSummary(snapshots);
                out << "Tong: " << report.totalMonitored
                    << " | Tre: " << report.delayedCount
                    << " | Tre toi da (gio): " << report.maxDelayHours
                    << " | Trung binh tre (gio): " << report.averageDelayHoursAmongDelayed << "\n";
                for (const auto& w : report.warnings) {
                    out << " - " << w.shipmentId << ": tre=" << w.delayHours
                        << "h (" << severityLabel(w.severity) << ")\n";
                }
            }
        } catch (const std::exception& ex) {
            out << "Loi: " << ex.what() << "\n";
        }
    }
}

} // namespace logistics::presentation::transport
