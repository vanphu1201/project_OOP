#include "domain/import/ImportReport.h"
#include <stdexcept>
#include <type_traits>
#include <utility>
namespace logistics {
void testImportReport() {
    // Getter trên đối tượng tạm phải trả về giá trị để không bị treo tham chiếu.
    static_assert(std::is_same_v<decltype(std::declval<const ImportReport&&>().getMessage()), std::string>);
    ImportReport report(ImportStatus::Completed, {
        {{2, {"C1"}}, "C1", ImportRowStatus::Imported, {}},
        {{3, {"C2"}}, "C2", ImportRowStatus::Invalid, {{3, "id", "C2", "loi"}}}
    }, "done");
    auto c = report.getCounts();
    if (c.totalRows != 2 || c.validRows != 1 || c.invalidRows != 1 ||
        c.importedRows != 1 || report.getErrors().size() != 1)
        throw std::runtime_error("ImportReportTest failed");
    const auto message = ImportReport(ImportStatus::Rejected, {}, "tu choi").getMessage();
    if (message != "tu choi") throw std::runtime_error("ImportReport message lifetime");
    bool rejected = false;
    try {
        (void)ImportReport(ImportStatus::Completed, {
            {{2, {"C1"}}, "C1", ImportRowStatus::Valid, {}}
        }, "done");
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    if (!rejected) throw std::runtime_error("ImportReport accepted unprocessed completed row");

}
}
