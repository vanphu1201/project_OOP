#include <exception>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace logistics {
void testMoney();
void testDemDetTier();
void testTariff();
void testFreightFeeCalculator();
void testDemDetFeeCalculator();
void testTariffCodec(const std::filesystem::path&);
void testTariffQueryService();
void testCSVReader(const std::filesystem::path&);
void testFakeCsvReader();
void testImportReport();
void testImportValidator();
void testImportService();
void testImportMenu();
}

namespace {
class TestFolder {
public:
    TestFolder() {
        for (int i = 0; i < 1000; ++i) {
            auto candidate = std::filesystem::temp_directory_path() /
                ("logistics_vy_test_" + std::to_string(i));
            if (std::filesystem::create_directory(candidate)) {
                path = candidate;
                return;
            }
        }
        throw std::runtime_error("Cannot create test folder");
    }
    ~TestFolder() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
    std::filesystem::path path;
};
}

int main() {
    using namespace logistics;
    TestFolder folder;
    int failures = 0;
    auto run = [&](const char* name, auto test) {
        try {
            test();
            std::cout << "PASS " << name << '\n';
        } catch (const std::exception& ex) {
            std::cerr << "FAIL " << name << ": " << ex.what() << '\n';
            ++failures;
        }
    };
    run("MoneyTest", testMoney);
    run("DemDetTierTest", testDemDetTier);
    run("TariffTest", testTariff);
    run("FreightFeeCalculatorTest", testFreightFeeCalculator);
    run("DemDetFeeCalculatorTest", testDemDetFeeCalculator);
    run("TariffCodecTest", [&] { testTariffCodec(folder.path); });
    run("TariffQueryServiceTest", testTariffQueryService);
    run("CSVReaderTest", [&] { testCSVReader(folder.path); });
    run("FakeCsvReaderTest", testFakeCsvReader);
    run("ImportReportTest", testImportReport);
    run("ImportValidatorTest", testImportValidator);
    run("ImportServiceTest", testImportService);
    run("ImportMenuTest", testImportMenu);
    return failures ? 1 : 0;
}
