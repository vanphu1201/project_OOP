#include "domain/fees/TariffQueryService.h"
#include "presentation/fees/TariffMenu.h"
#include "domain/audit/AuditLog.h"
#include "domain/booking/Booking.h"
#include "domain/booking/Shipment.h"
#include "domain/customer/Customer.h"
#include "domain/customer/CustomerOperation.h"
#include "domain/documents/DebitNote.h"
#include "domain/transport/Container.h"
#include "domain/transport/ShippingLine.h"
#include "domain/transport/ShippingRoute.h"
#include "fakes/FakeDataRepository.h"
#include "fakes/FakeClock.h"
#include "fakes/FakeAuditLogger.h"
#include <sstream>
#include <stdexcept>

namespace logistics {
void testTariffQueryService() {
    FakeDataRepository repository;
    FakeClock clock(DateTime(2026, 12, 1));
    FakeAuditLogger logger;
    AuditLog audit(clock, logger);
    repository.saveTariff(Tariff("L", "R", clock.now(), clock.now().addDays(1),
                                 Money(100), 0, 0, {}, {}, {}, {}));
    TariffQueryService service(repository, audit);
    if (service.listTariffs("NVDH").size() != 1 || service.listTariffs("NVCT").size() != 1)
        throw std::runtime_error("Tariff query rejected valid role");
    bool rejected = false;
    try { (void)service.listTariffs(" "); }
    catch (const std::runtime_error&) { rejected = true; }
    if (!rejected || logger.entryCount() != 1)
        throw std::runtime_error("Tariff query invalid role not audited");
    TariffMenu menu;
    std::ostringstream out;
    menu.run("NVDH", service, out);
    if (out.str().find("100") == std::string::npos) throw std::runtime_error("TariffMenu failed");
}
}
