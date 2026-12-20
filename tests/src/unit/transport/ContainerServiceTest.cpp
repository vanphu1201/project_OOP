#include "domain/transport/ContainerService.h"
#include "fakes/FakeDataRepository.h"

#include <cassert>
#include <stdexcept>

namespace {

using namespace logistics;

void testAllocateAndRelease() {
    FakeDataRepository repo;
    ContainerService service(repo);

    service.registerShippingLine("L1", "Line One", {"R1"});
    service.registerShippingRoute("R1", "Route One", 1200, {"L1"});
    service.registerContainer("C1", false);
    service.registerContainer("C_OOS", true);

    bool threwOutOfService = false;
    try {
        service.allocateContainer("C_OOS", "R1", "S0");
    } catch (const std::logic_error&) {
        threwOutOfService = true;
    }
    assert(threwOutOfService);

    bool threwReleaseIdle = false;
    try {
        service.releaseContainer("C1", "");
    } catch (const std::logic_error&) {
        threwReleaseIdle = true;
    }
    assert(threwReleaseIdle);

    service.allocateContainer("C1", "R1", "S1");

    bool threwDuplicate = false;
    try {
        service.allocateContainer("C1", "R1", "S2");
    } catch (const std::logic_error&) {
        threwDuplicate = true;
    }
    assert(threwDuplicate);

    bool threwMismatch = false;
    try {
        service.releaseContainer("C1", "S_WRONG");
    } catch (const std::logic_error&) {
        threwMismatch = true;
    }
    assert(threwMismatch);

    service.releaseContainer("C1", "S1");
    // Chỉ có 1 container khả dụng là C1 (C_OOS đang OutOfService)
    assert(service.listAvailableContainerIds().size() == 1);
}

} // namespace

int main() {
    testAllocateAndRelease();
    return 0;
}
