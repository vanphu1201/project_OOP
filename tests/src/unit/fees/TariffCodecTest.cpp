#include "infrastructure/persistence/codecs/TariffCodec.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace logistics {
void testTariffCodec(const std::filesystem::path& folder) {
    const DateTime from(2026, 12, 1), until(2026, 12, 31);
    const Tariff a("L|1", "R;2", from, until, Money(100), 0, std::nullopt,
                   {{1, 3, Money(15)}, {4, std::nullopt, Money(25)}}, {},
                   {{SurchargeType::THC, Money(99)}, {SurchargeType::SealFee, Money(8)}},
                   {{0, Money(999)}, {24, Money(500)}});
    const Tariff b("L|1", "R;2", until, until.addDays(1), std::nullopt,
                   std::nullopt, 0, {}, {}, {}, {});
    const auto encoded = TariffCodec::serializeLine(a);
    const auto decoded = TariffCodec::deserializeLine("\xef\xbb\xbf" + encoded + "\r");
    if (TariffCodec::serializeLine(decoded) != encoded ||
        decoded.getFreeDays(FeeType::DEM) != 0 || decoded.getFreeDays(FeeType::DET) ||
        decoded.lookupSurcharge(SurchargeType::THC, "L|1", "R;2", from) != Money(99))
        throw std::runtime_error("TariffCodec round trip failed");

    const auto path = folder / "tariffs_test.txt";
    std::filesystem::remove(path);
    if (!TariffCodec::loadFromFile(path).empty()) throw std::runtime_error("Missing file failed");
    TariffCodec::saveToFile(path, std::vector<Tariff>{a, b});
    auto loaded = TariffCodec::loadFromFile(path);
    if (loaded.size() != 2 || loaded[1].getFreightRate() ||
        loaded[1].getFreeDays(FeeType::DEM) || loaded[1].getFreeDays(FeeType::DET) != 0)
        throw std::runtime_error("TariffCodec lost optional values");
    TariffCodec::saveToFile(path, std::vector<Tariff>{b});
    loaded = TariffCodec::loadFromFile(path);
    if (loaded.size() != 1 || loaded[0].getEffectiveFrom() != until)
        throw std::runtime_error("TariffCodec overwrite failed");

    auto rejects = [](auto action) {
        try { action(); } catch (const std::exception&) { return; }
        throw std::runtime_error("TariffCodec accepted invalid data");
    };
    rejects([&]{ (void)TariffCodec::deserializeLine(encoded + "|extra"); });
    rejects([&]{ (void)TariffCodec::deserializeLine("L|R|2026-12-01 00:00:00|2026-12-31 00:00:00|9223372036854775808||||||"); });
    rejects([&]{ (void)TariffCodec::deserializeLine("L|R|2026-12-01 00:00:00|2026-12-31 00:00:00|1|0|0|||INVALID,1|"); });
    rejects([&]{ (void)TariffCodec::deserializeLine("L|R|2026-12-01 00:00:00|2026-12-31 00:00:00|1|0|0|||THC,1;THC,2|"); });
    rejects([&]{ std::istringstream in(encoded + "\n" + encoded); (void)TariffCodec::readAll(in); });
    rejects([&]{ TariffCodec::saveToFile(path, std::vector<Tariff>{a, a}); });
    if (TariffCodec::loadFromFile(path).size() != 1)
        throw std::runtime_error("Invalid save damaged existing file");
    std::filesystem::remove(path);
}
}
