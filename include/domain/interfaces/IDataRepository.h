#pragma once

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace logistics {

// Khai báo chuyển tiếp (forward declarations) để giảm coupling giữa Domain Core
// và tránh vòng phụ thuộc #include với các Entity cấp gốc.
class Customer;
class Booking;
class Shipment;
class CustomerOperation;
class Container;
class DebitNote;
class ShippingLine;
class ShippingRoute;
class Tariff;

// Interface: IDataRepository (Domain Core)
// Hợp đồng (P1/P2/P3/P5 — D3):
// - Thống nhất hợp đồng truy cập dữ liệu và quản lý giao dịch nguyên tử.
// - Không phụ thuộc thư viện tệp (<fstream>) hay cơ chế lưu trữ cụ thể.
// - Repository sở hữu các Entity đang lưu trữ (DebitNote nhận qua std::unique_ptr
//   vì D3 vô hiệu hóa Copy trên DebitNote).
// - Các hàm find* / getAll* trả về con trỏ thô CHỈ ĐỂ QUAN SÁT (nullptr nếu không tồn tại),
//   bên gọi tuyệt đối không delete.
// - Repository không thay Entity ra quyết định nghiệp vụ.
// - Destructor ảo bắt buộc; vô hiệu hóa Copy/Move (= delete) để bảo vệ tham chiếu.
class IDataRepository {
public:
    virtual ~IDataRepository() = default;

    IDataRepository(const IDataRepository&) = delete;
    IDataRepository& operator=(const IDataRepository&) = delete;
    IDataRepository(IDataRepository&&) = delete;
    IDataRepository& operator=(IDataRepository&&) = delete;

    // --- 1. Quản lý giao dịch nguyên tử (Transaction) ---
    virtual void beginTransaction() = 0;
    virtual void commit() = 0;
    virtual void rollback() = 0;
    virtual bool isInTransaction() const noexcept = 0;

    // --- 2. Các Entity nghiệp vụ cấp gốc ---

    // Customer
    virtual Customer* findCustomerById(const std::string& id) = 0;
    virtual const Customer* findCustomerById(const std::string& id) const = 0;
    virtual bool existsCustomer(const std::string& id) const = 0;
    virtual std::vector<const Customer*> getAllCustomers() const = 0;
    virtual void saveCustomer(const Customer& customer) = 0;

    // Booking
    virtual Booking* findBookingById(const std::string& id) = 0;
    virtual const Booking* findBookingById(const std::string& id) const = 0;
    virtual bool existsBooking(const std::string& id) const = 0;
    virtual std::vector<const Booking*> getAllBookings() const = 0;
    virtual void saveBooking(const Booking& booking) = 0;

    // Shipment
    virtual Shipment* findShipmentById(const std::string& id) = 0;
    virtual const Shipment* findShipmentById(const std::string& id) const = 0;
    virtual bool existsShipment(const std::string& id) const = 0;
    virtual std::vector<const Shipment*> getAllShipments() const = 0;
    virtual void saveShipment(const Shipment& shipment) = 0;

    // CustomerOperation
    virtual CustomerOperation* findCustomerOperationById(const std::string& id) = 0;
    virtual const CustomerOperation* findCustomerOperationById(const std::string& id) const = 0;
    virtual bool existsCustomerOperation(const std::string& id) const = 0;
    virtual std::vector<const CustomerOperation*> getAllCustomerOperations() const = 0;
    virtual void saveCustomerOperation(const CustomerOperation& operation) = 0;

    // Container
    virtual Container* findContainerById(const std::string& id) = 0;
    virtual const Container* findContainerById(const std::string& id) const = 0;
    virtual bool existsContainer(const std::string& id) const = 0;
    virtual std::vector<const Container*> getAllContainers() const = 0;
    virtual void saveContainer(const Container& container) = 0;

    // DebitNote (chuyển quyền sở hữu qua std::unique_ptr vì không cho phép Copy theo D3)
    virtual DebitNote* findDebitNoteById(const std::string& id) = 0;
    virtual const DebitNote* findDebitNoteById(const std::string& id) const = 0;
    virtual bool existsDebitNote(const std::string& id) const = 0;
    virtual std::vector<const DebitNote*> getAllDebitNotes() const = 0;
    virtual void addDebitNote(std::unique_ptr<DebitNote> debitNote) = 0;
    // Chỉ loại bỏ Debit Note chưa phát hành theo C-31, C-40, YCTC5.
    virtual bool removeDraftDebitNote(const std::string& debitNoteId) = 0;

    // --- 3. Danh mục vận tải và biểu phí ---

    // ShippingLine
    virtual ShippingLine* findShippingLineById(const std::string& id) = 0;
    virtual const ShippingLine* findShippingLineById(const std::string& id) const = 0;
    virtual bool existsShippingLine(const std::string& id) const = 0;
    virtual std::vector<const ShippingLine*> getAllShippingLines() const = 0;
    virtual void saveShippingLine(const ShippingLine& shippingLine) = 0;

    // ShippingRoute
    virtual ShippingRoute* findShippingRouteById(const std::string& id) = 0;
    virtual const ShippingRoute* findShippingRouteById(const std::string& id) const = 0;
    virtual bool existsShippingRoute(const std::string& id) const = 0;
    virtual std::vector<const ShippingRoute*> getAllShippingRoutes() const = 0;
    virtual void saveShippingRoute(const ShippingRoute& shippingRoute) = 0;

    // Tariff
    virtual Tariff* findTariffById(const std::string& id) = 0;
    virtual const Tariff* findTariffById(const std::string& id) const = 0;
    virtual bool existsTariff(const std::string& id) const = 0;
    virtual std::vector<const Tariff*> getAllTariffs() const = 0;
    virtual void saveTariff(const Tariff& tariff) = 0;

protected:
    IDataRepository() = default;
};

// RAII Guard: TransactionScope
// Invariants (P1/P3 — PDF Mục 6.2 & D3 P3 Mục 6):
// - Constructor mở giao dịch bằng repository_.beginTransaction().
// - Destructor tự động rollback() nếu chưa commit() (kể cả khi thoát sớm hoặc ném ngoại lệ).
// - commit() chỉ được gọi tối đa một lần; gọi lần hai sẽ ném std::logic_error.
// - Nếu repository_.commit() ném ngoại lệ, committed_ vẫn là false để destructor rollback().
// - Vô hiệu hóa Copy/Move (= delete) để bảo đảm mỗi phạm vi giao dịch chỉ kết thúc một lần.
class TransactionScope {
public:
    explicit TransactionScope(IDataRepository& repository)
        : repository_(repository), committed_(false) {
        repository_.beginTransaction();
    }

    ~TransactionScope() noexcept {
        if (!committed_) {
            try {
                repository_.rollback();
            } catch (...) {
                // Không bao giờ để ngoại lệ thoát ra khỏi destructor.
            }
        }
    }

    TransactionScope(const TransactionScope&) = delete;
    TransactionScope& operator=(const TransactionScope&) = delete;
    TransactionScope(TransactionScope&&) = delete;
    TransactionScope& operator=(TransactionScope&&) = delete;

    void commit() {
        if (committed_) {
            throw std::logic_error("TransactionScope already committed");
        }
        repository_.commit();
        committed_ = true;
    }

    bool isCommitted() const noexcept {
        return committed_;
    }

private:
    IDataRepository& repository_;
    bool committed_;
};

} // namespace logistics
