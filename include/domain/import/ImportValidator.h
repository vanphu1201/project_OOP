#pragma once
#include "domain/import/ImportReport.h"
#include "domain/common/DateTime.h"
#include "domain/booking/CargoItem.h"

namespace logistics {
class IDataRepository;
class IClock;
enum class ImportKind { Container, Booking };
using ValidationResult = std::vector<ImportRowResult>;

struct BookingImportRequest {
    std::string requestId, customerId, shippingLineId, routeId;
    DateTime cutOffTime;
    std::vector<CargoItem> cargoItems;
};

class ImportValidator {
public:
    ImportValidator(const IDataRepository& repository, const IClock& clock);
    ValidationResult validate(const CsvRows& rows, ImportKind kind) const;
    ImportRowResult validateRow(const CsvRow& row, ImportKind kind) const;
    static BookingImportRequest parseBooking(const CsvRow& row);
private:
    const IDataRepository& repository_;
    const IClock& clock_;
};
}
