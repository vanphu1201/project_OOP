#include "presentation/import/ImportMenu.h"
#include <istream>
#include <ostream>
#include <string>

namespace logistics {
namespace {
bool readLine(std::istream& input, std::string& value) {
    if (!std::getline(input, value)) return false;
    if (!value.empty() && value.back() == '\r') value.pop_back();
    return true;
}
}

ImportMenu::ImportMenu(ImportService& service) : service_(service) {}
void ImportMenu::run(const std::string& roleCode, std::istream& input, std::ostream& output) {
    auto show = [&](const ImportReport& report) {
        const auto c = report.getCounts();
        output << report.getMessage() << "\nDoc: " << c.totalRows << ", hop le: "
               << c.validRows << ", loi: " << c.invalidRows << ", da nhap: " << c.importedRows << '\n';
        for (const auto& row : report.getRows())
            output << "Dong " << row.row.line << ": " << row.objectId << " - "
                   << (row.status == ImportRowStatus::Invalid ? "loi" :
                       row.status == ImportRowStatus::Imported ? "da nhap" : "hop le") << '\n';
        for (const auto& e : report.getErrors())
            output << "Dong " << e.line << " [" << e.field << "]: " << e.reason << '\n';
    };
    output << "1. Container\n2. Booking\nLua chon: ";
    std::string choice, path, confirm;
    if (!readLine(input, choice) || (choice != "1" && choice != "2")) return;
    output << "Duong dan CSV: ";
    if (!readLine(input, path)) return;
    auto preview = service_.previewImport(roleCode,
        choice == "1" ? ImportKind::Container : ImportKind::Booking, path);
    show(preview.getReport());
    if (preview.getReport().getStatus() != ImportStatus::Preview) return;
    output << "Nhap y de xac nhan: ";
    const bool confirmed = readLine(input, confirm) && confirm == "y";
    show(service_.confirmImport(roleCode, preview, confirmed));
}
}
