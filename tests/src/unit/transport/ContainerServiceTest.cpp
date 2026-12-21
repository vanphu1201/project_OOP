#include <cassert>
#include <iostream>
#include <stdexcept>
#include <string>

#include "domain/booking/Shipment.h"
#include "domain/transport/Container.h"
#include "domain/transport/ContainerService.h"
#include "fakes/FakeAuditLogger.h"
#include "fakes/FakeClock.h"
#include "fakes/FakeDataRepository.h"

namespace {

void expectThrows(const std::function<void()>& fn, const std::string& label) {
    bool threw = false;
    try {
        fn();
    } catch (const std::exception&) {
        threw = true;
    }
    if (!threw) {
        std::cerr << "[FAIL] Expected exception for: " << label << "\n";
        assert(false);
    }
}

void testAllocateAndReleaseTwoWayLink() {
    FakeDataRepository repo;
    FakeAuditLogger audit;
    FakeClock clock;
    ContainerService service(repo, audit, clock);

    // Tạo dữ liệu mẫu thật trong FakeDataRepository
    repo.saveContainer(Container("C1", "40HC", ContainerStatus::Available));
    repo.saveContainer(Container("C_OOS", "20GP", ContainerStatus::OutOfService));
    repo.saveShipment(Shipment("S1", "B1", "L1", "R1"));

    // 1. Phân bổ hợp lệ -> kiểm tra liên kết 2 chiều
    service.allocateContainer("C1", "R1", "S1", "NVDH");

    const Container* c1 = repo.findContainerById("C1");
    const Shipment* s1 = repo.findShipmentById("S1");
    assert(c1 != nullptr);
    assert(s1 != nullptr);
    assert(c1->getStatus() == ContainerStatus::InUse);
    assert(c1->getShipmentId() == "S1");
    assert(s1->getContainerId() == "C1");

    // 2. Phân bổ trùng container đang InUse -> phải ném lỗi
    repo.saveShipment(Shipment("S2", "B2", "L1", "R1"));
    expectThrows([&]() {
        service.allocateContainer("C1", "R1", "S2", "NVDH");
    }, "duplicate container allocation");

    // 3. Phân bổ cho shipmentId không tồn tại -> phải ném lỗi
    repo.saveContainer(Container("C2", "20GP", ContainerStatus::Available));
    expectThrows([&]() {
        service.allocateContainer("C2", "R1", "S_MISSING", "NVDH");
    }, "allocate to missing shipment");

    // 4. Phân bổ container OutOfService -> phải ném lỗi
    expectThrows([&]() {
        service.allocateContainer("C_OOS", "R1", "S2", "NVDH");
    }, "allocate OutOfService container");

    // 5. Kiểm tra số lượng container Available (không tính C1 đang InUse và C_OOS)
    assert(service.listAvailableContainerIds().size() == 1);

    // 6. Thu hồi container -> kiểm tra gỡ liên kết cả 2 chiều
    service.releaseContainer("C1", "NVDH");
    c1 = repo.findContainerById("C1");
    s1 = repo.findShipmentById("S1");
    assert(c1 != nullptr && c1->getStatus() == ContainerStatus::Available);
    assert(c1->getShipmentId().empty());
    assert(s1 != nullptr && s1->getContainerId().empty());

    // Sau khi thu hồi C1: còn C1 và C2 Available (không tính C_OOS)
    assert(service.listAvailableContainerIds().size() == 2);
}

void testRollbackOnCommitFailure() {
    FakeDataRepository repo;
    FakeAuditLogger audit;
    FakeClock clock;
    ContainerService service(repo, audit, clock);

    repo.saveContainer(Container("C1", "40HC", ContainerStatus::Available));
    repo.saveShipment(Shipment("S1", "B1", "L1", "R1"));

    repo.setFailOnCommit(true);
    expectThrows([&]() {
        service.allocateContainer("C1", "R1", "S1", "NVDH");
    }, "allocate rollback on commit failure");

    // Đảm bảo rollback sạch cả 2 chiều
    const Container* c1 = repo.findContainerById("C1");
    const Shipment* s1 = repo.findShipmentById("S1");
    assert(c1 != nullptr && c1->getStatus() == ContainerStatus::Available);
    assert(s1 != nullptr && s1->getContainerId().empty());
}

} // namespace

int main() {
    testAllocateAndReleaseTwoWayLink();
    testRollbackOnCommitFailure();
    std::cout << "[PASS] ContainerServiceTest\n";
    return 0;
}
