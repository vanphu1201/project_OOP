#pragma once

#include "domain/interfaces/IDataRepository.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace logistics {

// FakeDataRepository: Hiện thực IDataRepository trong bộ nhớ phục vụ Unit/Integration Test.
// Invariants:
// - Sở hữu toàn bộ Entity đang lưu trữ (Customer, Booking, Shipment, ... và DebitNote qua unique_ptr).
// - Hỗ trợ giao dịch nguyên tử (beginTransaction / commit / rollback) KHÔNG cần copy DebitNote:
//   + Các Entity copy được lưu snapshot trước transaction.
//   + DebitNote theo dõi ID được thêm mới và bản nháp bị xóa để rollback chính xác.
class FakeDataRepository : public IDataRepository {
public:
    FakeDataRepository() = default;
    ~FakeDataRepository() override = default;

    //  1. Quản lý giao dịch nguyên tử (Transaction) 
    void beginTransaction() override;
    void commit() override;
    void rollback() override;
    bool isInTransaction() const noexcept override;

    //  Helper cho test: ép lỗi khi commit để kiểm thử rollback 
    void setFailOnCommit(bool shouldFail) noexcept;

    //  2. Các Entity nghiệp vụ cấp gốc 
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

    // 3. Danh mục vận tải và biểu phí 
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
    bool inTransaction_ = false;
    bool failOnCommit_ = false;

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

    // Snapshot & journal cho transaction (không copy DebitNote)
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