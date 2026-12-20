#include "presentation/customer/CustomerMenu.h"

#include "domain/booking/ShipmentStatus.h"
#include "domain/common/StringUtils.h"
#include "domain/customer/CustomerOperationQueryStatus.h"
#include "domain/customer/CustomerOperationStatus.h"

#include <exception>
#include <optional>
#include <string>
#include <string_view>

namespace logistics {

namespace {

// Đọc một dòng từ stream, bỏ '\r' cuối dòng (tương thích CRLF/LF); trả false khi gặp EOF.
bool readLine(std::istream& input, std::string& out) {
    if (!std::getline(input, out)) {
        return false;
    }
    if (!out.empty() && out.back() == '\r') {
        out.pop_back();
    }
    return true;
}

const char* profileStatusToString(CustomerProfileStatus status) noexcept {
    switch (status) {
        case CustomerProfileStatus::Succeeded:
            return "Succeeded";
        case CustomerProfileStatus::Unauthorized:
            return "Unauthorized";
        case CustomerProfileStatus::InvalidInput:
            return "InvalidInput";
        case CustomerProfileStatus::DuplicateCustomerId:
            return "DuplicateCustomerId";
        case CustomerProfileStatus::CustomerNotFound:
            return "CustomerNotFound";
        case CustomerProfileStatus::PersistenceFailed:
            return "PersistenceFailed";
        case CustomerProfileStatus::AuditLogFailed:
            return "AuditLogFailed";
    }
    return "Unknown";
}

// Đọc lựa chọn y/n; trả std::nullopt nếu gặp EOF hoặc chuỗi không hợp lệ.
std::optional<bool> readYesNo(std::istream& input,
                              std::ostream& output,
                              const char* prompt) {
    output << prompt;
    std::string raw;
    if (!readLine(input, raw)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return std::nullopt;
    }
    if (raw == "y" || raw == "Y") {
        return true;
    }
    if (raw == "n" || raw == "N") {
        return false;
    }
    output << "Loi nhap lieu: Vui long nhap 'y' hoac 'n'.\n";
    return std::nullopt;
}

bool readCorrelationIdOrDefault(std::istream& input,
                                std::ostream& output,
                                const std::string& defaultValue,
                                std::string& outCorrelationId) {
    output << "Nhap correlationId (de trong = " << defaultValue << "): ";
    std::string raw;
    if (!readLine(input, raw)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return false;
    }
    if (raw.empty()) {
        outCorrelationId = defaultValue;
    } else {
        const std::string trimmed = text::trimAscii(raw);
        outCorrelationId = trimmed.empty() ? raw : trimmed;
    }
    return true;
}

} // namespace

CustomerMenu::CustomerMenu(CustomerProfileService& profileService,
                           CustomerOperationQueryService& operationQueryService) noexcept
    : profileService_(profileService),
      operationQueryService_(operationQueryService) {}

std::string CustomerMenu::nextDefaultCorrelationId(const char* prefix) const {
    ++correlationSequence_;
    return std::string(prefix) + "-" + std::to_string(correlationSequence_);
}

void CustomerMenu::run(const std::string& rawRoleCode,
                       std::istream& input,
                       std::ostream& output) {
    while (true) {
        output << "\n=== YCTC1: QUAN LY KHACH HANG & TRA CUU HOAT DONG ===\n"
               << "Vai tro hien tai: " << (rawRoleCode.empty() ? "(trong)" : rawRoleCode) << '\n'
               << "1. Tao moi ho so khach hang\n"
               << "2. Cap nhat ho so khach hang\n"
               << "3. Tra cuu ho so khach hang theo ma\n"
               << "4. Liet ke toan bo ho so khach hang\n"
               << "5. Tra cuu hoat dong cua khach hang\n"
               << "0. Quay lai\n"
               << "Chon: ";

        std::string choice;
        if (!readLine(input, choice)) {
            output << '\n';
            break;
        }
        choice = text::trimAscii(choice);

        if (choice == "0") {
            break;
        } else if (choice == "1") {
            handleCreateCustomer(rawRoleCode, input, output);
        } else if (choice == "2") {
            handleUpdateCustomer(rawRoleCode, input, output);
        } else if (choice == "3") {
            handleFindCustomer(rawRoleCode, input, output);
        } else if (choice == "4") {
            handleListCustomers(rawRoleCode, input, output);
        } else if (choice == "5") {
            handleQueryOperations(rawRoleCode, input, output);
        } else {
            output << "Lua chon khong hop le.\n";
        }
    }
}

void CustomerMenu::showCustomer(const Customer& customer, std::ostream& output) const {
    output << "  - Ma KH: " << customer.getCustomerId()
           << " | Ho ten: " << customer.getFullName()
           << " | SDT: " << customer.getPhoneNumber() << '\n';
}

void CustomerMenu::showProfileResult(const CustomerProfileResult& result,
                                     std::ostream& output) const {
    if (result.succeeded()) {
        output << "THANH CONG [" << profileStatusToString(result.status()) << "]: "
               << result.message() << '\n';
    } else {
        output << "BI TU CHOI [" << profileStatusToString(result.status()) << "]: "
               << result.message() << '\n';
    }
    if (result.customer().has_value()) {
        showCustomer(*result.customer(), output);
    }
}

void CustomerMenu::showCustomerListResult(const CustomerListResult& result,
                                          std::ostream& output) const {
    if (!result.succeeded()) {
        output << "BI TU CHOI [" << profileStatusToString(result.status()) << "]: "
               << result.message() << '\n';
        return;
    }

    const auto& customers = result.customers();
    output << "--- Danh sach khach hang (" << customers.size() << " ho so) ---\n";
    if (customers.empty()) {
        output << "Khong co ho so khach hang nao.\n";
        return;
    }
    for (const Customer& customer : customers) {
        showCustomer(customer, output);
    }
}

void CustomerMenu::showOperationQueryResult(const CustomerOperationQueryResult& result,
                                            std::ostream& output) const {
    const CustomerOperationQueryStatus status = result.getStatus();
    output << "--- Ket qua tra cuu hoat dong khach hang [" << toString(status) << "] ---\n";

    if (result.getCustomerProfile().has_value()) {
        showCustomer(*result.getCustomerProfile(), output);
    }
    if (result.getMessage().has_value()) {
        output << "Thong bao: " << *result.getMessage() << '\n';
    }

    const auto& operations = result.getOperations();
    if (status == CustomerOperationQueryStatus::Found) {
        output << "So hoat dong: " << operations.size() << '\n';
        for (std::size_t i = 0; i < operations.size(); ++i) {
            const CustomerOperationView& op = operations[i];
            output << "  [" << (i + 1) << "] Booking=" << op.getBookingId()
                   << " | Ngay=" << op.getBookingDate().toString()
                   << " | Shipment=" << toString(op.getShipmentStatus())
                   << " | Operation=" << toString(op.getOperationStatus())
                   << " | DebitNote="
                   << op.getIssuedDebitNoteId().value_or("(chua phat hanh)") << '\n';
            for (const CargoItem& item : op.getCargoItems()) {
                output << "      * Hang hoa: " << item.getProductName()
                       << " | Gia tri: " << item.getAmount().getValue() << '\n';
            }
        }
    }
}

void CustomerMenu::handleCreateCustomer(const std::string& rawRoleCode,
                                        std::istream& input,
                                        std::ostream& output) {
    std::string customerId;
    std::string fullName;
    std::string phoneNumber;
    std::string correlationId;

    output << "Nhap ma khach hang (customerId): ";
    if (!readLine(input, customerId)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    output << "Nhap ho ten khach hang: ";
    if (!readLine(input, fullName)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    output << "Nhap so dien thoai (dung 10 chu so): ";
    if (!readLine(input, phoneNumber)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    if (!readCorrelationIdOrDefault(
            input, output, nextDefaultCorrelationId("CREATE_CUSTOMER"), correlationId)) {
        return;
    }

    try {
        const CustomerProfileResult result = profileService_.createCustomer(
            rawRoleCode, customerId, fullName, phoneNumber, correlationId);
        showProfileResult(result, output);
    } catch (const std::exception& ex) {
        output << "Loi tao khach hang: " << ex.what() << '\n';
    }
}

void CustomerMenu::handleUpdateCustomer(const std::string& rawRoleCode,
                                        std::istream& input,
                                        std::ostream& output) {
    std::string customerId;
    output << "Nhap ma khach hang can cap nhat: ";
    if (!readLine(input, customerId)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }

    const std::optional<bool> updateName =
        readYesNo(input, output, "Cap nhat ho ten? (y/n): ");
    if (!updateName.has_value()) {
        return;
    }

    std::optional<std::string> newFullName;
    if (*updateName) {
        std::string rawName;
        output << "Nhap ho ten moi: ";
        if (!readLine(input, rawName)) {
            output << "\nDa huy thao tac do ket thuc luong nhap.\n";
            return;
        }
        newFullName = std::move(rawName);
    }

    const std::optional<bool> updatePhone =
        readYesNo(input, output, "Cap nhat so dien thoai? (y/n): ");
    if (!updatePhone.has_value()) {
        return;
    }

    std::optional<std::string> newPhoneNumber;
    if (*updatePhone) {
        std::string rawPhone;
        output << "Nhap so dien thoai moi (dung 10 chu so): ";
        if (!readLine(input, rawPhone)) {
            output << "\nDa huy thao tac do ket thuc luong nhap.\n";
            return;
        }
        newPhoneNumber = std::move(rawPhone);
    }

    std::string correlationId;
    if (!readCorrelationIdOrDefault(
            input, output, nextDefaultCorrelationId("UPDATE_CUSTOMER"), correlationId)) {
        return;
    }

    try {
        const CustomerProfileResult result = profileService_.updateCustomer(
            rawRoleCode, customerId, newFullName, newPhoneNumber, correlationId);
        showProfileResult(result, output);
    } catch (const std::exception& ex) {
        output << "Loi cap nhat khach hang: " << ex.what() << '\n';
    }
}

void CustomerMenu::handleFindCustomer(const std::string& rawRoleCode,
                                      std::istream& input,
                                      std::ostream& output) const {
    std::string customerId;
    std::string correlationId;

    output << "Nhap ma khach hang can tra cuu: ";
    if (!readLine(input, customerId)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    if (!readCorrelationIdOrDefault(
            input, output, nextDefaultCorrelationId("FIND_CUSTOMER"), correlationId)) {
        return;
    }

    try {
        const CustomerProfileResult result =
            profileService_.findCustomer(rawRoleCode, customerId, correlationId);
        showProfileResult(result, output);
    } catch (const std::exception& ex) {
        output << "Loi tra cuu khach hang: " << ex.what() << '\n';
    }
}

void CustomerMenu::handleListCustomers(const std::string& rawRoleCode,
                                       std::istream& input,
                                       std::ostream& output) const {
    std::string correlationId;
    if (!readCorrelationIdOrDefault(
            input, output, nextDefaultCorrelationId("LIST_CUSTOMERS"), correlationId)) {
        return;
    }

    try {
        const CustomerListResult result =
            profileService_.listCustomers(rawRoleCode, correlationId);
        showCustomerListResult(result, output);
    } catch (const std::exception& ex) {
        output << "Loi liet ke khach hang: " << ex.what() << '\n';
    }
}

void CustomerMenu::handleQueryOperations(const std::string& rawRoleCode,
                                         std::istream& input,
                                         std::ostream& output) const {
    std::string customerId;
    std::string rawStatusFilter;
    std::string correlationId;

    output << "Nhap ma khach hang can tra cuu hoat dong: ";
    if (!readLine(input, customerId)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    output << "Loc theo trang thai (de trong = tat ca; "
              "InProgress/Completed/CancelledPendingDebitNote/Cancelled): ";
    if (!readLine(input, rawStatusFilter)) {
        output << "\nDa huy thao tac do ket thuc luong nhap.\n";
        return;
    }
    if (!readCorrelationIdOrDefault(
            input, output, nextDefaultCorrelationId("QUERY_CUSTOMER_OPERATIONS"), correlationId)) {
        return;
    }

    try {
        // Truyền nguyên rawStatusFilter xuống Domain Core khi không rỗng để kiểm tra chặt EC1-13 và ghi AuditLog.
        const CustomerOperationQueryResult result =
            rawStatusFilter.empty()
                ? operationQueryService_.queryByCustomerId(
                      rawRoleCode, customerId, std::nullopt, correlationId)
                : operationQueryService_.queryByCustomerId(
                      rawRoleCode,
                      customerId,
                      std::string_view(rawStatusFilter),
                      correlationId);
        showOperationQueryResult(result, output);
    } catch (const std::exception& ex) {
        output << "Loi tra cuu hoat dong khach hang: " << ex.what() << '\n';
    }
}

} // namespace logistics
