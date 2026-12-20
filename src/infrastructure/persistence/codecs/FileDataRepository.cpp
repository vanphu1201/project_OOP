#include "infrastructure/persistence/codecs/FileDataRepository.h"

#include "domain/booking/Booking.h"
#include "domain/booking/Shipment.h"
#include "domain/customer/Customer.h"
#include "domain/customer/CustomerOperation.h"
#include "domain/documents/DebitNote.h"
#include "domain/fees/Tariff.h"
#include "domain/transport/Container.h"
#include "domain/transport/ShippingLine.h"
#include "domain/transport/ShippingRoute.h"
#include "infrastructure/persistence/codecs/BookingCodec.h"
#include "infrastructure/persistence/codecs/ContainerCodec.h"
#include "infrastructure/persistence/codecs/CustomerCodec.h"
#include "infrastructure/persistence/codecs/CustomerOperationCodec.h"
#include "infrastructure/persistence/codecs/DebitNoteCodec.h"
#include "infrastructure/persistence/codecs/ShipmentCodec.h"
#include "infrastructure/persistence/codecs/ShippingLineCodec.h"
#include "infrastructure/persistence/codecs/ShippingRouteCodec.h"
#include "infrastructure/persistence/codecs/TariffCodec.h"

#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <vector>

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

struct FileDataRepository::Snapshot {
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

FileDataRepository::FileDataRepository(std::filesystem::path dataDirectory)
    : dataDirectory_(std::move(dataDirectory)) {
    std::filesystem::create_directories(dataDirectory_);
}

FileDataRepository::~FileDataRepository() = default;

const std::filesystem::path& FileDataRepository::getDataDirectory() const noexcept {
    return dataDirectory_;
}

void FileDataRepository::loadAll() {
    std::filesystem::create_directories(dataDirectory_);

    auto loadedCustomers = CustomerCodec::loadFromFile(dataDirectory_ / "customers.txt");
    auto loadedBookings = BookingCodec::loadFromFile(dataDirectory_ / "bookings.txt");
    auto loadedShipments = ShipmentCodec::loadFromFile(dataDirectory_ / "shipments.txt");
    auto loadedCustomerOps =
        CustomerOperationCodec::loadFromFile(dataDirectory_ / "customer_operations.txt");
    auto loadedContainers = ContainerCodec::loadFromFile(dataDirectory_ / "containers.txt");
    auto loadedShippingLines =
        ShippingLineCodec::loadFromFile(dataDirectory_ / "shipping_lines.txt");
    auto loadedShippingRoutes =
        ShippingRouteCodec::loadFromFile(dataDirectory_ / "shipping_routes.txt");
    auto loadedTariffs = TariffCodec::loadFromFile(dataDirectory_ / "tariffs.txt");
    auto loadedDebitNotes = DebitNoteCodec::loadFromFile(dataDirectory_ / "debit_notes.txt");

    customers_.clear();
    for (auto& item : loadedCustomers) {
        const std::string id = item.getCustomerId();
        customers_[id] = std::make_unique<Customer>(std::move(item));
    }

    bookings_.clear();
    for (auto& item : loadedBookings) {
        const std::string id = item.getBookingId();
        bookings_[id] = std::make_unique<Booking>(std::move(item));
    }

    shipments_.clear();
    for (auto& item : loadedShipments) {
        const std::string id = item.getShipmentId();
        shipments_[id] = std::make_unique<Shipment>(std::move(item));
    }

    customerOperations_.clear();
    for (auto& item : loadedCustomerOps) {
        const std::string id = item.getBookingId();
        customerOperations_[id] = std::make_unique<CustomerOperation>(std::move(item));
    }

    containers_.clear();
    for (auto& item : loadedContainers) {
        const std::string id = item.getContainerId();
        containers_[id] = std::make_unique<Container>(std::move(item));
    }

    shippingLines_.clear();
    for (auto& item : loadedShippingLines) {
        const std::string id = item.getShippingLineId();
        shippingLines_[id] = std::make_unique<ShippingLine>(std::move(item));
    }

    shippingRoutes_.clear();
    for (auto& item : loadedShippingRoutes) {
        const std::string id = item.getShippingRouteId();
        shippingRoutes_[id] = std::make_unique<ShippingRoute>(std::move(item));
    }

    tariffs_.clear();
    for (auto& item : loadedTariffs) {
        const std::string key = makeTariffKey(item);
        tariffs_[key] = std::make_unique<Tariff>(std::move(item));
    }

    debitNotes_.clear();
    for (auto& ptr : loadedDebitNotes) {
        if (ptr) {
            const std::string id = ptr->debitNoteId();
            debitNotes_.emplace(id, std::move(ptr));
        }
    }
}

void FileDataRepository::persistAll() const {
    std::filesystem::create_directories(dataDirectory_);

    CustomerCodec::saveToFile(dataDirectory_ / "customers.txt", collectAll(customers_));
    BookingCodec::saveToFile(dataDirectory_ / "bookings.txt", collectAll(bookings_));
    ShipmentCodec::saveToFile(dataDirectory_ / "shipments.txt", collectAll(shipments_));
    CustomerOperationCodec::saveToFile(
        dataDirectory_ / "customer_operations.txt", collectAll(customerOperations_));
    ContainerCodec::saveToFile(dataDirectory_ / "containers.txt", collectAll(containers_));
    ShippingLineCodec::saveToFile(
        dataDirectory_ / "shipping_lines.txt", collectAll(shippingLines_));
    ShippingRouteCodec::saveToFile(
        dataDirectory_ / "shipping_routes.txt", collectAll(shippingRoutes_));
    TariffCodec::saveToFile(dataDirectory_ / "tariffs.txt", collectAll(tariffs_));
    DebitNoteCodec::saveToFile(dataDirectory_ / "debit_notes.txt", collectAll(debitNotes_));
}

// 1. Quản lý giao dịch

void FileDataRepository::beginTransaction() {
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

void FileDataRepository::commit() {
    if (!inTransaction_) {
        throw std::logic_error("Khong co giao dich nao dang hoat dong de xac nhan (commit)");
    }
    // Ghi xuống đĩa trước; nếu persistAll() ném lỗi, inTransaction_ vẫn là true để TransactionScope rollback()
    persistAll();
    clearTransactionState();
}

void FileDataRepository::rollback() {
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

    for (const auto& id : snapshot_->addedDebitNoteIds) {
        debitNotes_.erase(id);
    }
    for (auto& [id, note] : snapshot_->removedDraftDebitNotes) {
        debitNotes_[id] = std::move(note);
    }
    // P0-04: khôi phục nguyên trạng các DebitNote nháp bị sửa in-place
    for (const auto& [id, serialized] : snapshot_->existingDraftDebitNoteLines) {
        debitNotes_[id] = DebitNoteCodec::deserializeLine(serialized);
    }

    clearTransactionState();
}

bool FileDataRepository::isInTransaction() const noexcept {
    return inTransaction_;
}

void FileDataRepository::clearTransactionState() noexcept {
    snapshot_.reset();
    inTransaction_ = false;
}

// 2. Các Entity nghiệp vụ cấp gốc

Customer* FileDataRepository::findCustomerById(const std::string& id) {
    return findPtr(customers_, id);
}
const Customer* FileDataRepository::findCustomerById(const std::string& id) const {
    return findConstPtr(customers_, id);
}
bool FileDataRepository::existsCustomer(const std::string& id) const {
    return customers_.find(id) != customers_.end();
}
std::vector<const Customer*> FileDataRepository::getAllCustomers() const {
    return collectAll(customers_);
}
void FileDataRepository::saveCustomer(const Customer& customer) {
    customers_[customer.getCustomerId()] = std::make_unique<Customer>(customer);
}

Booking* FileDataRepository::findBookingById(const std::string& id) {
    return findPtr(bookings_, id);
}
const Booking* FileDataRepository::findBookingById(const std::string& id) const {
    return findConstPtr(bookings_, id);
}
bool FileDataRepository::existsBooking(const std::string& id) const {
    return bookings_.find(id) != bookings_.end();
}
std::vector<const Booking*> FileDataRepository::getAllBookings() const {
    return collectAll(bookings_);
}
void FileDataRepository::saveBooking(const Booking& booking) {
    bookings_[booking.getBookingId()] = std::make_unique<Booking>(booking);
}

Shipment* FileDataRepository::findShipmentById(const std::string& id) {
    return findPtr(shipments_, id);
}
const Shipment* FileDataRepository::findShipmentById(const std::string& id) const {
    return findConstPtr(shipments_, id);
}
bool FileDataRepository::existsShipment(const std::string& id) const {
    return shipments_.find(id) != shipments_.end();
}
std::vector<const Shipment*> FileDataRepository::getAllShipments() const {
    return collectAll(shipments_);
}
void FileDataRepository::saveShipment(const Shipment& shipment) {
    shipments_[shipment.getShipmentId()] = std::make_unique<Shipment>(shipment);
}

CustomerOperation* FileDataRepository::findCustomerOperationById(const std::string& id) {
    return findPtr(customerOperations_, id);
}
const CustomerOperation* FileDataRepository::findCustomerOperationById(
    const std::string& id) const {
    return findConstPtr(customerOperations_, id);
}
bool FileDataRepository::existsCustomerOperation(const std::string& id) const {
    return customerOperations_.find(id) != customerOperations_.end();
}
std::vector<const CustomerOperation*> FileDataRepository::getAllCustomerOperations() const {
    return collectAll(customerOperations_);
}
void FileDataRepository::saveCustomerOperation(const CustomerOperation& operation) {
    customerOperations_[operation.getBookingId()] = std::make_unique<CustomerOperation>(operation);
}

Container* FileDataRepository::findContainerById(const std::string& id) {
    return findPtr(containers_, id);
}
const Container* FileDataRepository::findContainerById(const std::string& id) const {
    return findConstPtr(containers_, id);
}
bool FileDataRepository::existsContainer(const std::string& id) const {
    return containers_.find(id) != containers_.end();
}
std::vector<const Container*> FileDataRepository::getAllContainers() const {
    return collectAll(containers_);
}
void FileDataRepository::saveContainer(const Container& container) {
    containers_[container.getContainerId()] = std::make_unique<Container>(container);
}

DebitNote* FileDataRepository::findDebitNoteById(const std::string& id) {
    return findPtr(debitNotes_, id);
}
const DebitNote* FileDataRepository::findDebitNoteById(const std::string& id) const {
    return findConstPtr(debitNotes_, id);
}
bool FileDataRepository::existsDebitNote(const std::string& id) const {
    return debitNotes_.find(id) != debitNotes_.end();
}
std::vector<const DebitNote*> FileDataRepository::getAllDebitNotes() const {
    return collectAll(debitNotes_);
}
void FileDataRepository::addDebitNote(std::unique_ptr<DebitNote> debitNote) {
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
bool FileDataRepository::removeDraftDebitNote(const std::string& debitNoteId) {
    auto it = debitNotes_.find(debitNoteId);
    if (it == debitNotes_.end() || !it->second) {
        return false;
    }
    if (!it->second->isDraft()) {
        throw std::logic_error("Chi duoc xoa DebitNote o trang thai nhap: " + debitNoteId);
    }
    if (inTransaction_ && snapshot_) {
        if (snapshot_->addedDebitNoteIds.erase(debitNoteId) == 0) {
            snapshot_->removedDraftDebitNotes[debitNoteId] = std::move(it->second);
        }
    }
    debitNotes_.erase(it);
    return true;
}

// 3. Danh mục vận tải và biểu phí

ShippingLine* FileDataRepository::findShippingLineById(const std::string& id) {
    return findPtr(shippingLines_, id);
}
const ShippingLine* FileDataRepository::findShippingLineById(const std::string& id) const {
    return findConstPtr(shippingLines_, id);
}
bool FileDataRepository::existsShippingLine(const std::string& id) const {
    return shippingLines_.find(id) != shippingLines_.end();
}
std::vector<const ShippingLine*> FileDataRepository::getAllShippingLines() const {
    return collectAll(shippingLines_);
}
void FileDataRepository::saveShippingLine(const ShippingLine& shippingLine) {
    shippingLines_[shippingLine.getShippingLineId()] = std::make_unique<ShippingLine>(shippingLine);
}

ShippingRoute* FileDataRepository::findShippingRouteById(const std::string& id) {
    return findPtr(shippingRoutes_, id);
}
const ShippingRoute* FileDataRepository::findShippingRouteById(const std::string& id) const {
    return findConstPtr(shippingRoutes_, id);
}
bool FileDataRepository::existsShippingRoute(const std::string& id) const {
    return shippingRoutes_.find(id) != shippingRoutes_.end();
}
std::vector<const ShippingRoute*> FileDataRepository::getAllShippingRoutes() const {
    return collectAll(shippingRoutes_);
}
void FileDataRepository::saveShippingRoute(const ShippingRoute& shippingRoute) {
    shippingRoutes_[shippingRoute.getShippingRouteId()] =
        std::make_unique<ShippingRoute>(shippingRoute);
}

Tariff* FileDataRepository::findTariffById(const std::string& id) {
    return findPtr(tariffs_, id);
}
const Tariff* FileDataRepository::findTariffById(const std::string& id) const {
    return findConstPtr(tariffs_, id);
}
bool FileDataRepository::existsTariff(const std::string& id) const {
    return tariffs_.find(id) != tariffs_.end();
}
std::vector<const Tariff*> FileDataRepository::getAllTariffs() const {
    return collectAll(tariffs_);
}
void FileDataRepository::saveTariff(const Tariff& tariff) {
    tariffs_[makeTariffKey(tariff)] = std::make_unique<Tariff>(tariff);
}

} // namespace logistics
