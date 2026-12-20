#include "fakes/FakeDataRepository.h"

#include "domain/booking/Booking.h"
#include "domain/booking/Shipment.h"
#include "domain/customer/Customer.h"
#include "domain/customer/CustomerOperation.h"
#include "domain/documents/DebitNote.h"
#include "domain/fees/Tariff.h"
#include "domain/transport/Container.h"
#include "domain/transport/ShippingLine.h"
#include "domain/transport/ShippingRoute.h"
#include "infrastructure/persistence/codecs/DebitNoteCodec.h"

#include <stdexcept>

namespace logistics {

namespace {

template <typename T>
std::unordered_map<std::string, T> cloneValues(
    const std::unordered_map<std::string, std::unique_ptr<T>>& source) {
    std::unordered_map<std::string, T> result;
    result.reserve(source.size());
    for (const auto& [id, ptr] : source) {
        if (ptr) {
            result.emplace(id, *ptr);
        }
    }
    return result;
}

template <typename T>
void restoreValues(
    std::unordered_map<std::string, std::unique_ptr<T>>& target,
    const std::unordered_map<std::string, T>& snapshot) {
    std::unordered_map<std::string, std::unique_ptr<T>> temp;
    temp.reserve(snapshot.size());
    for (const auto& [id, value] : snapshot) {
        temp.emplace(id, std::make_unique<T>(value));
    }
    // Chỉ hoán đổi sau khi toàn bộ bản sao đã cấp phát thành công
    target.swap(temp);
}

template <typename T>
T* findPtr(std::unordered_map<std::string, std::unique_ptr<T>>& map, const std::string& id) {
    auto it = map.find(id);
    return it != map.end() ? it->second.get() : nullptr;
}

template <typename T>
const T* findConstPtr(const std::unordered_map<std::string, std::unique_ptr<T>>& map,
                      const std::string& id) {
    auto it = map.find(id);
    return it != map.end() ? it->second.get() : nullptr;
}

template <typename T>
std::vector<const T*> collectAll(const std::unordered_map<std::string, std::unique_ptr<T>>& map) {
    std::vector<const T*> result;
    result.reserve(map.size());
    for (const auto& [id, ptr] : map) {
        (void)id;
        if (ptr) {
            result.push_back(ptr.get());
        }
    }
    return result;
}

std::string makeTariffKey(const Tariff& tariff) {
    return tariff.getShippingLineId() + "|" + tariff.getRouteId() + "|" +
           tariff.getEffectiveFrom().toString() + "|" +
           tariff.getEffectiveTo().toString();
}

} // namespace

struct FakeDataRepository::Snapshot {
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
    // P0-04: chụp trạng thái các DebitNote nháp tồn tại trước transaction để hoàn tác sửa đổi in-place
    std::unordered_map<std::string, std::string> existingDraftDebitNoteLines;
};

FakeDataRepository::FakeDataRepository() = default;
FakeDataRepository::~FakeDataRepository() = default;

// 1. Quản lý giao dịch

void FakeDataRepository::beginTransaction() {
    if (inTransaction_) {
        throw std::logic_error("Giao dich dang hoat dong, khong the mo chong");
    }

    auto snap = std::make_unique<Snapshot>();
    snap->customers = cloneValues(customers_);
    snap->bookings = cloneValues(bookings_);
    snap->shipments = cloneValues(shipments_);
    snap->customerOperations = cloneValues(customerOperations_);
    snap->containers = cloneValues(containers_);
    snap->shippingLines = cloneValues(shippingLines_);
    snap->shippingRoutes = cloneValues(shippingRoutes_);
    snap->tariffs = cloneValues(tariffs_);

    // P0-04: chụp lại toàn bộ DebitNote nháp hiện có trước transaction
    for (const auto& [id, ptr] : debitNotes_) {
        if (ptr && ptr->isDraft()) {
            snap->existingDraftDebitNoteLines.emplace(id, DebitNoteCodec::serializeLine(*ptr));
        }
    }

    snapshot_ = std::move(snap);
    inTransaction_ = true;
}

void FakeDataRepository::commit() {
    if (!inTransaction_) {
        throw std::logic_error("Khong co giao dich nao dang hoat dong de xac nhan (commit)");
    }
    if (failOnCommit_) {
        throw std::runtime_error("Loi mo phong khi commit trong FakeDataRepository");
    }
    clearTransactionState();
}

void FakeDataRepository::rollback() {
    if (!inTransaction_ || !snapshot_) {
        throw std::logic_error("Khong co giao dich nao dang hoat dong de hoan tac (rollback)");
    }

    restoreValues(customers_, snapshot_->customers);
    restoreValues(bookings_, snapshot_->bookings);
    restoreValues(shipments_, snapshot_->shipments);
    restoreValues(customerOperations_, snapshot_->customerOperations);
    restoreValues(containers_, snapshot_->containers);
    restoreValues(shippingLines_, snapshot_->shippingLines);
    restoreValues(shippingRoutes_, snapshot_->shippingRoutes);
    restoreValues(tariffs_, snapshot_->tariffs);

    // Hoàn tác các DebitNote thêm mới trong transaction
    for (const auto& id : snapshot_->addedDebitNoteIds) {
        debitNotes_.erase(id);
    }
    // Khôi phục các DebitNote nháp đã bị xóa trong transaction
    for (auto& [id, note] : snapshot_->removedDraftDebitNotes) {
        debitNotes_[id] = std::move(note);
    }
    // P0-04: khôi phục nguyên trạng các DebitNote nháp bị sửa in-place
    for (const auto& [id, serialized] : snapshot_->existingDraftDebitNoteLines) {
        debitNotes_[id] = DebitNoteCodec::deserializeLine(serialized);
    }

    clearTransactionState();
}

bool FakeDataRepository::isInTransaction() const noexcept {
    return inTransaction_;
}

void FakeDataRepository::setFailOnCommit(bool shouldFail) noexcept {
    failOnCommit_ = shouldFail;
}

void FakeDataRepository::clearTransactionState() noexcept {
    snapshot_.reset();
    inTransaction_ = false;
}

// 2. Các Entity nghiệp vụ cấp gốc

// Customer
Customer* FakeDataRepository::findCustomerById(const std::string& id) {
    return findPtr(customers_, id);
}
const Customer* FakeDataRepository::findCustomerById(const std::string& id) const {
    return findConstPtr(customers_, id);
}
bool FakeDataRepository::existsCustomer(const std::string& id) const {
    return customers_.find(id) != customers_.end();
}
std::vector<const Customer*> FakeDataRepository::getAllCustomers() const {
    return collectAll(customers_);
}
void FakeDataRepository::saveCustomer(const Customer& customer) {
    const std::string& id = customer.getCustomerId();
    customers_[id] = std::make_unique<Customer>(customer);
}

// Booking
Booking* FakeDataRepository::findBookingById(const std::string& id) {
    return findPtr(bookings_, id);
}
const Booking* FakeDataRepository::findBookingById(const std::string& id) const {
    return findConstPtr(bookings_, id);
}
bool FakeDataRepository::existsBooking(const std::string& id) const {
    return bookings_.find(id) != bookings_.end();
}
std::vector<const Booking*> FakeDataRepository::getAllBookings() const {
    return collectAll(bookings_);
}
void FakeDataRepository::saveBooking(const Booking& booking) {
    const std::string& id = booking.getBookingId();
    bookings_[id] = std::make_unique<Booking>(booking);
}

// Shipment
Shipment* FakeDataRepository::findShipmentById(const std::string& id) {
    return findPtr(shipments_, id);
}
const Shipment* FakeDataRepository::findShipmentById(const std::string& id) const {
    return findConstPtr(shipments_, id);
}
bool FakeDataRepository::existsShipment(const std::string& id) const {
    return shipments_.find(id) != shipments_.end();
}
std::vector<const Shipment*> FakeDataRepository::getAllShipments() const {
    return collectAll(shipments_);
}
void FakeDataRepository::saveShipment(const Shipment& shipment) {
    const std::string& id = shipment.getShipmentId();
    shipments_[id] = std::make_unique<Shipment>(shipment);
}

// CustomerOperation
CustomerOperation* FakeDataRepository::findCustomerOperationById(const std::string& id) {
    return findPtr(customerOperations_, id);
}
const CustomerOperation* FakeDataRepository::findCustomerOperationById(
    const std::string& id) const {
    return findConstPtr(customerOperations_, id);
}
bool FakeDataRepository::existsCustomerOperation(const std::string& id) const {
    return customerOperations_.find(id) != customerOperations_.end();
}
std::vector<const CustomerOperation*> FakeDataRepository::getAllCustomerOperations() const {
    return collectAll(customerOperations_);
}
void FakeDataRepository::saveCustomerOperation(const CustomerOperation& operation) {
    const std::string& id = operation.getBookingId();
    customerOperations_[id] = std::make_unique<CustomerOperation>(operation);
}

// Container
Container* FakeDataRepository::findContainerById(const std::string& id) {
    return findPtr(containers_, id);
}
const Container* FakeDataRepository::findContainerById(const std::string& id) const {
    return findConstPtr(containers_, id);
}
bool FakeDataRepository::existsContainer(const std::string& id) const {
    return containers_.find(id) != containers_.end();
}
std::vector<const Container*> FakeDataRepository::getAllContainers() const {
    return collectAll(containers_);
}
void FakeDataRepository::saveContainer(const Container& container) {
    const std::string& id = container.getContainerId();
    containers_[id] = std::make_unique<Container>(container);
}

// DebitNote
DebitNote* FakeDataRepository::findDebitNoteById(const std::string& id) {
    return findPtr(debitNotes_, id);
}
const DebitNote* FakeDataRepository::findDebitNoteById(const std::string& id) const {
    return findConstPtr(debitNotes_, id);
}
bool FakeDataRepository::existsDebitNote(const std::string& id) const {
    return debitNotes_.find(id) != debitNotes_.end();
}
std::vector<const DebitNote*> FakeDataRepository::getAllDebitNotes() const {
    return collectAll(debitNotes_);
}
void FakeDataRepository::addDebitNote(std::unique_ptr<DebitNote> debitNote) {
    if (!debitNote) {
        throw std::invalid_argument("Con tro DebitNote khong duoc rong (null)");
    }
    const std::string id = debitNote->debitNoteId();
    if (debitNotes_.find(id) != debitNotes_.end()) {
        throw std::invalid_argument("DebitNote da ton tai voi ma: " + id);
    }
    debitNotes_.emplace(id, std::move(debitNote));
    if (inTransaction_ && snapshot_) {
        snapshot_->addedDebitNoteIds.insert(id);
    }
}
bool FakeDataRepository::removeDraftDebitNote(const std::string& debitNoteId) {
    auto it = debitNotes_.find(debitNoteId);
    if (it == debitNotes_.end() || !it->second) {
        return false;
    }
    if (!it->second->isDraft()) {
        throw std::logic_error("Chi duoc xoa DebitNote o trang thai nhap: " + debitNoteId);
    }
    if (inTransaction_ && snapshot_) {
        // Nếu thêm mới trong cùng transaction thì chỉ cần bỏ khỏi addedDebitNoteIds
        if (snapshot_->addedDebitNoteIds.erase(debitNoteId) == 0) {
            snapshot_->removedDraftDebitNotes[debitNoteId] = std::move(it->second);
        }
    }
    debitNotes_.erase(it);
    return true;
}

// 3. Danh mục vận tải và biểu phí

// ShippingLine
ShippingLine* FakeDataRepository::findShippingLineById(const std::string& id) {
    return findPtr(shippingLines_, id);
}
const ShippingLine* FakeDataRepository::findShippingLineById(const std::string& id) const {
    return findConstPtr(shippingLines_, id);
}
bool FakeDataRepository::existsShippingLine(const std::string& id) const {
    return shippingLines_.find(id) != shippingLines_.end();
}
std::vector<const ShippingLine*> FakeDataRepository::getAllShippingLines() const {
    return collectAll(shippingLines_);
}
void FakeDataRepository::saveShippingLine(const ShippingLine& shippingLine) {
    const std::string& id = shippingLine.getShippingLineId();
    shippingLines_[id] = std::make_unique<ShippingLine>(shippingLine);
}

// ShippingRoute
ShippingRoute* FakeDataRepository::findShippingRouteById(const std::string& id) {
    return findPtr(shippingRoutes_, id);
}
const ShippingRoute* FakeDataRepository::findShippingRouteById(const std::string& id) const {
    return findConstPtr(shippingRoutes_, id);
}
bool FakeDataRepository::existsShippingRoute(const std::string& id) const {
    return shippingRoutes_.find(id) != shippingRoutes_.end();
}
std::vector<const ShippingRoute*> FakeDataRepository::getAllShippingRoutes() const {
    return collectAll(shippingRoutes_);
}
void FakeDataRepository::saveShippingRoute(const ShippingRoute& shippingRoute) {
    const std::string& id = shippingRoute.getShippingRouteId();
    shippingRoutes_[id] = std::make_unique<ShippingRoute>(shippingRoute);
}

// Tariff
Tariff* FakeDataRepository::findTariffById(const std::string& id) {
    return findPtr(tariffs_, id);
}
const Tariff* FakeDataRepository::findTariffById(const std::string& id) const {
    return findConstPtr(tariffs_, id);
}
bool FakeDataRepository::existsTariff(const std::string& id) const {
    return tariffs_.find(id) != tariffs_.end();
}
std::vector<const Tariff*> FakeDataRepository::getAllTariffs() const {
    return collectAll(tariffs_);
}
void FakeDataRepository::saveTariff(const Tariff& tariff) {
    tariffs_[makeTariffKey(tariff)] = std::make_unique<Tariff>(tariff);
}

} // namespace logistics
