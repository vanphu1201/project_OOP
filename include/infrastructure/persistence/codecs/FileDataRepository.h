#pragma once

#include "domain/interfaces/IDataRepository.h"

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace logistics {

// FileDataRepository: Hiện thực IDataRepository lưu trữ bền vững trên đĩa.
// Header tự khép kín (out-of-line destructor & struct Snapshot trong .cpp)
// để tránh lỗi incomplete type khi include riêng lẻ.
class FileDataRepository : public IDataRepository {
public:
    explicit FileDataRepository(std::filesystem::path dataDirectory);
    ~FileDataRepository() override;

    // 1. Đường dẫn dữ liệu & đồng bộ file
    const std::filesystem::path& getDataDirectory() const noexcept;
    void loadAll();
    void persistAll() const;

    // 2. Quản lý giao dịch nguyên tử (Transaction)
    void beginTransaction() override;
    void commit() override;
    void rollback() override;
    bool isInTransaction() const noexcept override;

    // 3. Các Entity nghiệp vụ cấp gốc
    // Customer
    Customer* findCustomerById(const std::string& id) override;
    const Customer* findCustomerById(const std::string& id) const override;
    bool existsCustomer(const std::string& id) const override;
    std::vector<const Customer*> getAllCustomers() const override;
    void saveCustomer(const Customer& customer) override;

    // Booking
    Booking* findBookingById(const std::string& id) override;
    const Booking* findBookingById(const std::string& id) const override;
    bool existsBooking(const std::string& id) const override;
    std::vector<const Booking*> getAllBookings() const override;
    void saveBooking(const Booking& booking) override;

    // Shipment
    Shipment* findShipmentById(const std::string& id) override;
    const Shipment* findShipmentById(const std::string& id) const override;
    bool existsShipment(const std::string& id) const override;
    std::vector<const Shipment*> getAllShipments() const override;
    void saveShipment(const Shipment& shipment) override;

    // CustomerOperation
    CustomerOperation* findCustomerOperationById(const std::string& id) override;
    const CustomerOperation* findCustomerOperationById(const std::string& id) const override;
    bool existsCustomerOperation(const std::string& id) const override;
    std::vector<const CustomerOperation*> getAllCustomerOperations() const override;
    void saveCustomerOperation(const CustomerOperation& operation) override;

    // Container
    Container* findContainerById(const std::string& id) override;
    const Container* findContainerById(const std::string& id) const override;
    bool existsContainer(const std::string& id) const override;
    std::vector<const Container*> getAllContainers() const override;
    void saveContainer(const Container& container) override;

    // DebitNote
    DebitNote* findDebitNoteById(const std::string& id) override;
    const DebitNote* findDebitNoteById(const std::string& id) const override;
    bool existsDebitNote(const std::string& id) const override;
    std::vector<const DebitNote*> getAllDebitNotes() const override;
    void addDebitNote(std::unique_ptr<DebitNote> debitNote) override;
    bool removeDraftDebitNote(const std::string& debitNoteId) override;

    // 4. Danh mục vận tải và biểu phí
    // ShippingLine
    ShippingLine* findShippingLineById(const std::string& id) override;
    const ShippingLine* findShippingLineById(const std::string& id) const override;
    bool existsShippingLine(const std::string& id) const override;
    std::vector<const ShippingLine*> getAllShippingLines() const override;
    void saveShippingLine(const ShippingLine& shippingLine) override;

    // ShippingRoute
    ShippingRoute* findShippingRouteById(const std::string& id) override;
    const ShippingRoute* findShippingRouteById(const std::string& id) const override;
    bool existsShippingRoute(const std::string& id) const override;
    std::vector<const ShippingRoute*> getAllShippingRoutes() const override;
    void saveShippingRoute(const ShippingRoute& shippingRoute) override;

    // Tariff
    Tariff* findTariffById(const std::string& id) override;
    const Tariff* findTariffById(const std::string& id) const override;
    bool existsTariff(const std::string& id) const override;
    std::vector<const Tariff*> getAllTariffs() const override;
    void saveTariff(const Tariff& tariff) override;

private:
    std::filesystem::path dataDirectory_;
    bool inTransaction_ = false;

    // Dữ liệu hiện hành
    std::unordered_map<std::string, std::unique_ptr<Customer>> customers_;
    std::unordered_map<std::string, std::unique_ptr<Booking>> bookings_;
    std::unordered_map<std::string, std::unique_ptr<Shipment>> shipments_;
    std::unordered_map<std::string, std::unique_ptr<CustomerOperation>> customerOperations_;
    std::unordered_map<std::string, std::unique_ptr<Container>> containers_;
    std::unordered_map<std::string, std::unique_ptr<DebitNote>> debitNotes_;
    std::unordered_map<std::string, std::unique_ptr<ShippingLine>> shippingLines_;
    std::unordered_map<std::string, std::unique_ptr<ShippingRoute>> shippingRoutes_;
    std::unordered_map<std::string, std::unique_ptr<Tariff>> tariffs_;

    // Khai báo trước, định nghĩa đầy đủ trong FileDataRepository.cpp
    struct Snapshot;
    std::unique_ptr<Snapshot> snapshot_;

    void clearTransactionState() noexcept;
};

} // namespace logistics
