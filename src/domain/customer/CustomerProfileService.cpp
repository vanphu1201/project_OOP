#include "domain/customer/CustomerProfileService.h"

#include "domain/audit/AuditLogEntry.h"
#include "domain/common/Role.h"
#include "domain/common/StringUtils.h"

#include <algorithm>
#include <exception>
#include <stdexcept>
#include <utility>

namespace logistics {

namespace {

constexpr const char* kOpCreateCustomer = "CREATE_CUSTOMER";
constexpr const char* kOpUpdateCustomer = "UPDATE_CUSTOMER";
constexpr const char* kOpFindCustomer = "FIND_CUSTOMER";
constexpr const char* kOpListCustomers = "LIST_CUSTOMERS";

std::string safeAuditObjectId(const std::string& candidate) {
    const std::string trimmed = text::trimAscii(candidate);
    return trimmed.empty() ? "UNKNOWN" : trimmed;
}

std::optional<std::string> tryNormalizeIdentifier(const std::string& value) {
    const std::string trimmed = text::trimAscii(value);
    if (trimmed.empty()) {
        return std::nullopt;
    }
    for (char ch : trimmed) {
        if (text::isAsciiWhitespace(ch)) {
            return std::nullopt;
        }
    }
    return trimmed;
}

std::string snapshotCustomer(const Customer& customer) {
    return "customerId=" + customer.getCustomerId()
         + ";fullName=" + customer.getFullName()
         + ";phoneNumber=" + customer.getPhoneNumber();
}

CustomerProfileResult rejectProfileWithAudit(AuditLog& auditLog,
                                             const std::string& rawRoleCode,
                                             const std::string& operationType,
                                             const std::string& correlationId,
                                             CustomerProfileStatus status,
                                             std::vector<AffectedObjectChange> affectedObjects,
                                             const std::string& reason,
                                             std::optional<Customer> customer = std::nullopt) {
    bool logged = false;
    try {
        logged = auditLog.recordFailure(
            rawRoleCode,
            operationType,
            correlationId,
            std::move(affectedObjects),
            reason);
    } catch (...) {
        logged = false;
    }
    const std::string finalMessage = logged
        ? reason
        : reason + " (audit logging failed - EC-17)";
    return CustomerProfileResult::failure(status, logged, std::move(customer), finalMessage);
}

} // namespace

// --- CustomerProfileResult ---

CustomerProfileResult::CustomerProfileResult(CustomerProfileStatus status,
                                             bool auditLogged,
                                             std::optional<Customer> customer,
                                             std::string message)
    : status_(status),
      auditLogged_(auditLogged),
      customer_(std::move(customer)),
      message_(std::move(message)) {}

CustomerProfileResult CustomerProfileResult::success(Customer customer,
                                                     bool auditLogged,
                                                     std::string message) {
    std::string validatedMessage = text::requireNonBlank(message, "message");
    return CustomerProfileResult(CustomerProfileStatus::Succeeded,
                                 auditLogged,
                                 std::move(customer),
                                 std::move(validatedMessage));
}

CustomerProfileResult CustomerProfileResult::failure(CustomerProfileStatus status,
                                                     bool auditLogged,
                                                     std::optional<Customer> customer,
                                                     std::string message) {
    if (status == CustomerProfileStatus::Succeeded) {
        throw std::invalid_argument("CustomerProfileResult::failure cannot use Succeeded status.");
    }
    std::string validatedMessage = text::requireNonBlank(message, "message");
    return CustomerProfileResult(status,
                                 auditLogged,
                                 std::move(customer),
                                 std::move(validatedMessage));
}

bool CustomerProfileResult::succeeded() const noexcept {
    return status_ == CustomerProfileStatus::Succeeded;
}

CustomerProfileStatus CustomerProfileResult::status() const noexcept {
    return status_;
}

bool CustomerProfileResult::auditLogged() const noexcept {
    return auditLogged_;
}

const std::optional<Customer>& CustomerProfileResult::customer() const noexcept {
    return customer_;
}

const std::string& CustomerProfileResult::message() const noexcept {
    return message_;
}

// --- CustomerListResult ---

CustomerListResult::CustomerListResult(CustomerProfileStatus status,
                                       std::vector<Customer> customers,
                                       std::string message)
    : status_(status),
      customers_(std::move(customers)),
      message_(std::move(message)) {}

CustomerListResult CustomerListResult::success(std::vector<Customer> customers,
                                               std::string message) {
    std::string validatedMessage = text::requireNonBlank(message, "message");
    return CustomerListResult(CustomerProfileStatus::Succeeded,
                              std::move(customers),
                              std::move(validatedMessage));
}

CustomerListResult CustomerListResult::failure(CustomerProfileStatus status,
                                               std::string message) {
    if (status == CustomerProfileStatus::Succeeded) {
        throw std::invalid_argument("CustomerListResult::failure cannot use Succeeded status.");
    }
    std::string validatedMessage = text::requireNonBlank(message, "message");
    return CustomerListResult(status, {}, std::move(validatedMessage));
}

bool CustomerListResult::succeeded() const noexcept {
    return status_ == CustomerProfileStatus::Succeeded;
}

CustomerProfileStatus CustomerListResult::status() const noexcept {
    return status_;
}

const std::vector<Customer>& CustomerListResult::customers() const noexcept {
    return customers_;
}

const std::string& CustomerListResult::message() const noexcept {
    return message_;
}

// --- CustomerProfileService ---

CustomerProfileService::CustomerProfileService(IDataRepository& repository,
                                               AuditLog& auditLog) noexcept
    : repository_(repository),
      auditLog_(auditLog) {}

CustomerProfileResult CustomerProfileService::createCustomer(
    const std::string& rawRoleCode,
    const std::string& customerId,
    const std::string& fullName,
    const std::string& phoneNumber,
    const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Kiểm tra quyền: chỉ NVDH được tạo khách hàng (C1-25, EC1-19).
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectProfileWithAudit(
            auditLog_,
            rawRoleCode,
            kOpCreateCustomer,
            cleanCorrelationId,
            CustomerProfileStatus::Unauthorized,
            {AffectedObjectChange("Customer", safeAuditObjectId(customerId), "", "")},
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVDH) {
        return rejectProfileWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpCreateCustomer,
            cleanCorrelationId,
            CustomerProfileStatus::Unauthorized,
            {AffectedObjectChange("Customer", safeAuditObjectId(customerId), "", "")},
            "Only NVDH is authorized to create a customer profile.");
    }

    // Tái sử dụng toàn bộ validation bất biến của Customer (gồm luật phoneNumber 10 chữ số, không trim).
    std::optional<Customer> candidate;
    try {
        candidate.emplace(customerId, fullName, phoneNumber);
    } catch (const std::invalid_argument& ex) {
        return rejectProfileWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCreateCustomer,
            cleanCorrelationId,
            CustomerProfileStatus::InvalidInput,
            {AffectedObjectChange("Customer", safeAuditObjectId(customerId), "", "")},
            ex.what());
    }

    // Bảo đảm customerId duy nhất (EC1-1).
    if (const Customer* existing = repository_.findCustomerById(candidate->getCustomerId());
        existing != nullptr) {
        const std::string existingSnap = snapshotCustomer(*existing);
        return rejectProfileWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCreateCustomer,
            cleanCorrelationId,
            CustomerProfileStatus::DuplicateCustomerId,
            {AffectedObjectChange("Customer", existing->getCustomerId(), existingSnap, existingSnap)},
            "Customer already exists with customerId: " + existing->getCustomerId());
    }

    const std::string afterSnap = snapshotCustomer(*candidate);
    try {
        TransactionScope scope(repository_);
        repository_.saveCustomer(*candidate);
        scope.commit();
    } catch (const std::exception& ex) {
        return rejectProfileWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpCreateCustomer,
            cleanCorrelationId,
            CustomerProfileStatus::PersistenceFailed,
            {AffectedObjectChange("Customer", candidate->getCustomerId(), "", "")},
            std::string("Failed to persist new customer: ") + ex.what());
    }

    bool logged = false;
    std::string postCommitError;
    try {
        std::vector<AffectedObjectChange> affectedObjects;
        affectedObjects.emplace_back("Customer", candidate->getCustomerId(), "", afterSnap);
        logged = auditLog_.recordSuccess(
            Role::NVDH,
            kOpCreateCustomer,
            cleanCorrelationId,
            AuditActionKind::Create,
            std::move(affectedObjects));
    } catch (const std::exception& ex) {
        logged = false;
        postCommitError = ex.what();
    } catch (...) {
        logged = false;
        postCommitError = "unknown post-commit exception";
    }
    if (!logged) {
        // EC-17: không báo thành công nếu ghi AuditLog thất bại.
        std::string message =
            "Customer persisted in repository, but audit logging failed (EC-17)";
        message += postCommitError.empty() ? "." : (": " + postCommitError);
        return CustomerProfileResult::failure(
            CustomerProfileStatus::AuditLogFailed,
            false,
            std::move(*candidate),
            std::move(message));
    }

    return CustomerProfileResult::success(
        *candidate,
        true,
        "Customer created successfully.");
}

CustomerProfileResult CustomerProfileService::updateCustomer(
    const std::string& rawRoleCode,
    const std::string& customerId,
    const std::optional<std::string>& newFullName,
    const std::optional<std::string>& newPhoneNumber,
    const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Kiểm tra quyền: chỉ NVDH được cập nhật hồ sơ khách hàng (C1-25, EC1-19).
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectProfileWithAudit(
            auditLog_,
            rawRoleCode,
            kOpUpdateCustomer,
            cleanCorrelationId,
            CustomerProfileStatus::Unauthorized,
            {AffectedObjectChange("Customer", safeAuditObjectId(customerId), "", "")},
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVDH) {
        return rejectProfileWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpUpdateCustomer,
            cleanCorrelationId,
            CustomerProfileStatus::Unauthorized,
            {AffectedObjectChange("Customer", safeAuditObjectId(customerId), "", "")},
            "Only NVDH is authorized to update a customer profile.");
    }

    const std::optional<std::string> cleanId = tryNormalizeIdentifier(customerId);
    if (!cleanId.has_value()) {
        return rejectProfileWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpUpdateCustomer,
            cleanCorrelationId,
            CustomerProfileStatus::InvalidInput,
            {AffectedObjectChange("Customer", "UNKNOWN", "", "")},
            "customerId must not be empty or contain internal whitespace.");
    }

    const Customer* existing = repository_.findCustomerById(*cleanId);
    if (existing == nullptr) {
        return rejectProfileWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpUpdateCustomer,
            cleanCorrelationId,
            CustomerProfileStatus::CustomerNotFound,
            {AffectedObjectChange("Customer", *cleanId, "", "")},
            "Customer not found: " + *cleanId);
    }

    const std::string beforeSnap = snapshotCustomer(*existing);
    Customer updated = *existing;

    // Tái sử dụng updateProfile nguyên tử của Customer (EC1-2, EC1-3, EC1-19).
    try {
        updated.updateProfile(newFullName, newPhoneNumber);
    } catch (const std::invalid_argument& ex) {
        return rejectProfileWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpUpdateCustomer,
            cleanCorrelationId,
            CustomerProfileStatus::InvalidInput,
            {AffectedObjectChange("Customer", *cleanId, beforeSnap, beforeSnap)},
            ex.what());
    }

    const std::string afterSnap = snapshotCustomer(updated);
    try {
        TransactionScope scope(repository_);
        repository_.saveCustomer(updated);
        scope.commit();
    } catch (const std::exception& ex) {
        return rejectProfileWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpUpdateCustomer,
            cleanCorrelationId,
            CustomerProfileStatus::PersistenceFailed,
            {AffectedObjectChange("Customer", *cleanId, beforeSnap, beforeSnap)},
            std::string("Failed to persist updated customer: ") + ex.what());
    }

    bool logged = false;
    std::string postCommitError;
    try {
        std::vector<AffectedObjectChange> affectedObjects;
        affectedObjects.emplace_back("Customer", *cleanId, beforeSnap, afterSnap);
        logged = auditLog_.recordSuccess(
            Role::NVDH,
            kOpUpdateCustomer,
            cleanCorrelationId,
            AuditActionKind::Update,
            std::move(affectedObjects));
    } catch (const std::exception& ex) {
        logged = false;
        postCommitError = ex.what();
    } catch (...) {
        logged = false;
        postCommitError = "unknown post-commit exception";
    }
    if (!logged) {
        // EC-17: không báo thành công nếu ghi AuditLog thất bại.
        std::string message =
            "Customer updated in repository, but audit logging failed (EC-17)";
        message += postCommitError.empty() ? "." : (": " + postCommitError);
        return CustomerProfileResult::failure(
            CustomerProfileStatus::AuditLogFailed,
            false,
            std::move(updated),
            std::move(message));
    }

    return CustomerProfileResult::success(
        updated,
        true,
        "Customer updated successfully.");
}

CustomerProfileResult CustomerProfileService::findCustomer(
    const std::string& rawRoleCode,
    const std::string& customerId,
    const std::string& correlationId) const {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Cả NVDH và NVCT được phép tra cứu hồ sơ khách hàng (C1-25, EC1-19).
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectProfileWithAudit(
            auditLog_,
            rawRoleCode,
            kOpFindCustomer,
            cleanCorrelationId,
            CustomerProfileStatus::Unauthorized,
            {AffectedObjectChange("Customer", safeAuditObjectId(customerId), "", "")},
            "Invalid or missing role code.");
    }

    const std::optional<std::string> cleanId = tryNormalizeIdentifier(customerId);
    if (!cleanId.has_value()) {
        return CustomerProfileResult::failure(
            CustomerProfileStatus::CustomerNotFound,
            false,
            std::nullopt,
            "Customer not found for blank or invalid customerId.");
    }

    const Customer* existing = repository_.findCustomerById(*cleanId);
    if (existing == nullptr) {
        return CustomerProfileResult::failure(
            CustomerProfileStatus::CustomerNotFound,
            false,
            std::nullopt,
            "Customer not found: " + *cleanId);
    }

    return CustomerProfileResult::success(
        *existing,
        false,
        "Customer found.");
}

CustomerListResult CustomerProfileService::listCustomers(
    const std::string& rawRoleCode,
    const std::string& correlationId) const {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        const std::string reason = "Invalid or missing role code.";
        bool logged = false;
        try {
            logged = auditLog_.recordFailure(
                rawRoleCode,
                kOpListCustomers,
                cleanCorrelationId,
                {AffectedObjectChange("Customer", "ALL", "", "")},
                reason);
        } catch (...) {
            logged = false;
        }
        return CustomerListResult::failure(
            CustomerProfileStatus::Unauthorized,
            logged ? reason : reason + " (audit logging failed - EC-17)");
    }

    std::vector<Customer> result;
    const std::vector<const Customer*> rawCustomers = repository_.getAllCustomers();
    result.reserve(rawCustomers.size());
    for (const Customer* item : rawCustomers) {
        if (item != nullptr) {
            result.push_back(*item);
        }
    }

    std::sort(result.begin(), result.end(), [](const Customer& lhs, const Customer& rhs) {
        return lhs.getCustomerId() < rhs.getCustomerId();
    });

    return CustomerListResult::success(std::move(result), "Customers retrieved successfully.");
}

} // namespace logistics
