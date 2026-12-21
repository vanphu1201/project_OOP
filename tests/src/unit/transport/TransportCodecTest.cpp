#include <cassert>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#include "domain/transport/Container.h"
#include "domain/transport/ShippingLine.h"
#include "domain/transport/ShippingRoute.h"
#include "infrastructure/persistence/codecs/ContainerCodec.h"
#include "infrastructure/persistence/codecs/FileDataRepository.h"
#include "infrastructure/persistence/codecs/ShippingLineCodec.h"
#include "infrastructure/persistence/codecs/ShippingRouteCodec.h"

namespace fs = std::filesystem;
using namespace logistics;

namespace {

void testRoundTripCodecs() {
    // 1. ShippingLine
    ShippingLine line("SL1", "Maersk; Line", {"R1", "R2"});
    std::string lineEncoded = ShippingLineCodec::serializeLine(line);
    ShippingLine lineDecoded = ShippingLineCodec::deserializeLine(lineEncoded);
    assert(lineDecoded.getShippingLineId() == line.getShippingLineId());
    assert(lineDecoded.getShippingLineName() == line.getShippingLineName());
    assert(lineDecoded.operatesShippingRoute("R1"));
    assert(lineDecoded.operatesShippingRoute("R2"));

    // 2. ShippingRoute
    ShippingRoute route("R1", "Ho Chi Minh - Los Angeles", 12500, {"SL1"});
    std::string routeEncoded = ShippingRouteCodec::serializeLine(route);
    ShippingRoute routeDecoded = ShippingRouteCodec::deserializeLine(routeEncoded);
    assert(routeDecoded.getShippingRouteId() == route.getShippingRouteId());
    assert(routeDecoded.getShippingRouteName() == route.getShippingRouteName());
    assert(routeDecoded.getDistanceKm() == route.getDistanceKm());
    assert(routeDecoded.isOperatedBy("SL1"));

    // 3. Container (Available)
    Container cAvail("C1", ContainerStatus::Available);
    std::string cAvailEnc = ContainerCodec::serializeLine(cAvail);
    Container cAvailDec = ContainerCodec::deserializeLine(cAvailEnc);
    assert(cAvailDec.getContainerId() == "C1");
    assert(cAvailDec.isAvailable());
    assert(cAvailDec.getShippingRouteId().empty());
    assert(cAvailDec.getShipmentId().empty());

    // 4. Container (InUse)
    Container cInUse("C2", ContainerStatus::InUse, "R1", "S1");
    std::string cInUseEnc = ContainerCodec::serializeLine(cInUse);
    Container cInUseDec = ContainerCodec::deserializeLine(cInUseEnc);
    assert(cInUseDec.getContainerId() == "C2");
    assert(cInUseDec.isInUse());
    assert(cInUseDec.getShippingRouteId() == "R1");
    assert(cInUseDec.getShipmentId() == "S1");
}

void testFileDataRepositoryPersistAndLoad() {
    const fs::path tempDir = fs::temp_directory_path() / "logistics_fcl_transport_test";
    fs::remove_all(tempDir);
    fs::create_directories(tempDir);

    {
        FileDataRepository repo(tempDir.string());
        repo.saveShippingLine(ShippingLine("SL1", "ONE", {"R1"}));
        repo.saveShippingRoute(ShippingRoute("R1", "VNSGN - SGSIN", 1100, {"SL1"}));
        repo.saveContainer(Container("C1", ContainerStatus::Available));
        repo.persistAll();
    }

    {
        FileDataRepository loaded(tempDir.string());
        loaded.loadAll();
        assert(loaded.findShippingLineById("SL1") != nullptr);
        assert(loaded.findShippingRouteById("R1") != nullptr);
        assert(loaded.findContainerById("C1") != nullptr);
    }

    fs::remove_all(tempDir);
}

} // namespace

int main() {
    testRoundTripCodecs();
    testFileDataRepositoryPersistAndLoad();
    std::cout << "[PASS] TransportCodecTest\n";
    return 0;
}
