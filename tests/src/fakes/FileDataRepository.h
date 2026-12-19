#pragma once

#include "domain/interfaces/IDataRepository.h"

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace logistics {

// FileDataRepository: Hiện thực IDataRepository lưu trữ ra thư mục dữ liệu (data/runtime/ hoặc demo/).
// Invariants:
// - Lưu giữ in-memory cache để truy vấn nhanh; đồng bộ ra tệp khi commit().
// - Không xử lý logic nghiệp vụ; chỉ chịu trách nhiệm lưu trữ và giao dịch nguyên tử.
// - Codec đọc/ghi từng Entity sẽ được cắm vào loadAll() / persistAll() khi các tác giả chốt schema.
class FileDataRepository : public IDataRepository {
public:
    explicit FileDataRepository(std::filesystem::path dataDirectory);
    ~FileDataRepository() override = default;

    const std::filesystem::path& getDataDirectory() const noexcept;

    // Nạp / ghi toàn bộ dữ liệu từ/ra đĩa
    void loadAll();
    void persistAll() const;

    //  1. Quản lý giao dịch nguyên tử (Transaction)
    void beginTransaction() override;
    void commit() override;
    void rollback() override;
    bool isInTransaction() const noexcept override;

    //  2. Các Entity nghiệp vụ cấp gốc 
    Customer* findCustomerById(const std::string& id) override;
    const Customer* findCustomerById(const std::string& id) const override;
    bool existsCustomer(const std::string& id) const override;
    std::vector<const Customer*> getAllCustomers() const override;
    void saveCustomer(const Customer& customer) override;

    Booking* findBookingById(const std::string& id) override;
    const Booking* findBookingById(const std::string& id) const override;
    bool existsBooking(const std::string& id) const override;
    std::vector<const Booking*> getAllBookings() const override;
    void saveBooking(const Booking& booking) override;

    Shipment* findShipmentById(const std::string& id) override;
    const Shipment* findShipmentById(const std::string& id) const override;
    bool existsShipment(const std::string& id) const override;
    std::vector<const Shipment*> getAllShipments() const override;
    void saveShipment(const Shipment& shipment) override;

    CustomerOperation* findCustomerOperationById(const std::string& id) override;
    const CustomerOperation* findCustomerOperationById(const std::string& id) const override;
    bool existsCustomerOperation(const std::string& id) const override;
    std::vector<const CustomerOperation*> getAllCustomerOperations() const override;
    void saveCustomerOperation(const CustomerOperation& operation) override;

    Container* findContainerById(const std::string& id) override;
    const Container* findContainerById(const std::string& id) const override;
    bool existsContainer(const std::string& id) const override;
    std::vector<const Container*> getAllContainers() const override;
    void saveContainer(const Container& container) override;

    DebitNote* findDebitNoteById(const std::string& id) override;
    const DebitNote* findDebitNoteById(const std::string& id) const override;
    bool existsDebitNote(const std::string& id) const override;
    std::vector<const DebitNote*> getAllDebitNotes() const override;
    void addDebitNote(std::unique_ptr<DebitNote> debitNote) override;
    bool removeDraftDebitNote(const std::string& debitNoteId) override;

    //  3. Danh mục vận tải và biểu phí
    ShippingLine* findShippingLineById(const std::string& id) override;
    const ShippingLine* findShippingLineById(const std::string& id) const override;
    bool existsShippingLine(const std::string& id) const override;
    std::vector<const ShippingLine*> getAllShippingLines() const override;
    void saveShippingLine(const ShippingLine& shippingLine) override;

    ShippingRoute* findShippingRouteById(const std::string& id) override;
    const ShippingRoute* findShippingRouteById(const std::string& id) const override;
    bool existsShippingRoute(const std::string& id) const override;
    std::vector<const ShippingRoute*> getAllShippingRoutes() const override;
    void saveShippingRoute(const ShippingRoute& shippingRoute) override;

    Tariff* findTariffById(const std::string& id) override;
    const Tariff* findTariffById(const std::string& id) const override;
    bool existsTariff(const std::string& id) const override;
    std::vector<const Tariff*> getAllTariffs() const override;
    void saveTariff(const Tariff& tariff) override;

private:
    std::filesystem::path dataDirectory_;
    bool inTransaction_ = false;

    std::unordered_map<std::string, std::unique_ptr<Customer>> customers_;
    std::unordered_map<std::string, std::unique_ptr<Booking>> bookings_;
    std::unordered_map<std::string, std::unique_ptr<Shipment>> shipments_;
    std::unordered_map<std::string, std::unique_ptr<CustomerOperation>> customerOperations_;
    std::unordered_map<std::string, std::unique_ptr<Container>> containers_;
    std::unordered_map<std::string, std::unique_ptr<DebitNote>> debitNotes_;
    std::unordered_map<std::string, std::unique_ptr<ShippingLine>> shippingLines_;
    std::unordered_map<std::string, std::unique_ptr<ShippingRoute>> shippingRoutes_;
    std::unordered_map<std::string, std::unique_ptr<Tariff>> tariffs_;

    struct Snapshot {
        std::unordered_map<std::string, Customer> customers;
        std::unordered_map<std::string, Booking> bookings;
        std::unordered_map<std::string, Shipment> shipments;
        std::unordered_map<std::string, CustomerOperation> customerOperations;
        std::unordered_map<std::string, Container> containers;
        std::unordered_map<std::string, ShippingLine> shippingLines;
        std::unordered_map<std::string, ShippingRoute> shippingRoutes;
        std::unordered_map<std::string, Tariff> tariffs;

        std::unordered_set<std::string> addedDebitNoteIds;
        std::unordered_map<std::string, std::unique_ptr<DebitNote>> removedDraftDebitNotes;
    };

    std::unique_ptr<Snapshot> snapshot_;

    void clearTransactionState() noexcept;
};

} // namespace logistics