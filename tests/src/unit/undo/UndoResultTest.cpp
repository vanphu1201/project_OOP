#include "domain/undo/IUndoableCommand.h"
#include "domain/undo/UndoResult.h"

#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using logistics::AffectedObjectChange;
using logistics::IUndoableCommand;
using logistics::Role;
using logistics::UndoResult;
using logistics::UndoableOperationType;

int g_passed = 0;
int g_failed = 0;

void expectTrue(bool condition, const std::string& label) {
    if (condition) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << label << '\n';
    }
}

template <typename T>
void expectEqual(const T& actual, const T& expected, const std::string& label) {
    if (actual == expected) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << label << '\n';
    }
}

template <typename Fn>
void expectThrowsInvalidArgument(Fn&& fn, const std::string& label) {
    try {
        fn();
        ++g_failed;
        std::cerr << "[FAIL] " << label << " (expected std::invalid_argument)\n";
    } catch (const std::invalid_argument&) {
        ++g_passed;
    } catch (...) {
        ++g_failed;
        std::cerr << "[FAIL] " << label << " (unexpected exception type)\n";
    }
}

// Stub Command cục bộ để kiểm chứng virtual dispatch và destructor ảo qua std::unique_ptr<IUndoableCommand>.
class StubUndoCommand final : public IUndoableCommand {
public:
    StubUndoCommand(Role role,
                    UndoableOperationType opType,
                    std::string desc,
                    int& destroyCount)
        : role_(role),
          opType_(opType),
          desc_(std::move(desc)),
          destroyCount_(destroyCount) {}

    ~StubUndoCommand() override {
        ++destroyCount_;
    }

    Role allowedRole() const noexcept override {
        return role_;
    }

    UndoableOperationType operationType() const noexcept override {
        return opType_;
    }

    std::string description() const override {
        return desc_;
    }

    UndoResult undo() override {
        return UndoResult::success(
            "STUB_UNDO",
            {AffectedObjectChange("Container", "CONT-01", "IN_USE", "READY")}
        );
    }

private:
    Role role_;
    UndoableOperationType opType_;
    std::string desc_;
    int& destroyCount_;
};

// Nhóm 1: Trường hợp hợp lệ & đa hình qua std::unique_ptr<IUndoableCommand>
void testUndoResultAndCommandValid() {
    const UndoResult ok = UndoResult::success(
        "UNDO_RECORD_SURCHARGE",
        {AffectedObjectChange("Shipment", "SH-01", "surcharge=500", "surcharge=0")}
    );
    expectTrue(ok.succeeded(), "success succeeded() is true");
    expectEqual(ok.operationType(), std::string("UNDO_RECORD_SURCHARGE"), "success operationType");
    expectEqual(ok.affectedObjects().size(), std::size_t{1}, "success affectedObjects size");
    expectEqual(ok.rejectionReason(), std::string(""), "success rejectionReason is empty");

    const UndoResult fail = UndoResult::failure(
        "UNDO_ALLOCATE_CONTAINER",
        {AffectedObjectChange("Container", "CONT-01", "IN_USE", "IN_USE")},
        "Shipment already departed"
    );
    expectTrue(!fail.succeeded(), "failure succeeded() is false");
    expectEqual(fail.rejectionReason(), std::string("Shipment already departed"), "failure rejectionReason");

    // Rule of Zero copy & so sánh giá trị
    const UndoResult okCopy = ok;
    expectTrue(okCopy == ok, "copy equals original");
    expectTrue(okCopy != fail, "success != failure");

    // Kiểm chứng virtual dispatch & destructor ảo qua std::unique_ptr<IUndoableCommand>
    int destroyed = 0;
    {
        std::unique_ptr<IUndoableCommand> cmd = std::make_unique<StubUndoCommand>(
            Role::NVDH,
            UndoableOperationType::AllocateContainer,
            "Undo allocate CONT-01",
            destroyed
        );
        expectTrue(cmd->allowedRole() == Role::NVDH, "command allowedRole");
        expectTrue(cmd->operationType() == UndoableOperationType::AllocateContainer, "command operationType");
        expectEqual(cmd->description(), std::string("Undo allocate CONT-01"), "command description");
        const UndoResult res = cmd->undo();
        expectTrue(res.succeeded(), "command undo() returns success");
        expectEqual(destroyed, 0, "command still alive inside scope");
    }
    expectEqual(destroyed, 1, "virtual destructor invoked exactly once when unique_ptr destroyed");

    std::cout << "[GROUP] UndoResult & IUndoableCommand valid: done\n";
}

// Nhóm 2: Trường hợp biên (nhiều đối tượng bị tác động, đối tượng không tồn tại C-46)
void testUndoResultBoundaries() {
    const UndoResult multiOk = UndoResult::success(
        "UNDO_ALLOCATE_CONTAINER",
        {
            AffectedObjectChange("Shipment", "SH-01", "container=CONT-01", "container="),
            AffectedObjectChange("Container", "CONT-01", "status=IN_USE,route=R1", "status=READY,route=")
        }
    );
    expectEqual(multiOk.affectedObjects().size(), std::size_t{2}, "multi-object success size 2");

    const UndoResult notFoundFail = UndoResult::failure(
        "UNDO_CREATE_DRAFT_DEBIT_NOTE",
        {AffectedObjectChange("DebitNote", "DN-404", "", "")},
        "DebitNote not found"
    );
    expectEqual(notFoundFail.affectedObjects()[0].objectId(), std::string("DN-404"), "not-found id preserved");
    expectEqual(notFoundFail.affectedObjects()[0].beforeValue(), std::string(""), "not-found before empty");
    expectEqual(notFoundFail.affectedObjects()[0].afterValue(), std::string(""), "not-found after empty");

    std::cout << "[GROUP] UndoResult boundaries: done\n";
}

// Nhóm 3: Cố tình vi phạm bất biến UndoResult
void testUndoResultViolations() {
    const AffectedObjectChange validChange("Container", "CONT-01", "IN_USE", "READY");
    const AffectedObjectChange unchanged("Container", "CONT-01", "IN_USE", "IN_USE");

    expectThrowsInvalidArgument(
        [&]() { (void)UndoResult::success("", {validChange}); },
        "success blank operationType"
    );
    expectThrowsInvalidArgument(
        [&]() { (void)UndoResult::success("   ", {validChange}); },
        "success whitespace operationType"
    );
    expectThrowsInvalidArgument(
        []() { (void)UndoResult::success("UNDO_OP", {}); },
        "success empty affectedObjects"
    );
    expectThrowsInvalidArgument(
        [&]() { (void)UndoResult::failure("", {unchanged}, "Reason"); },
        "failure blank operationType"
    );
    expectThrowsInvalidArgument(
        []() { (void)UndoResult::failure("UNDO_OP", {}, "Reason"); },
        "failure empty affectedObjects"
    );
    expectThrowsInvalidArgument(
        [&]() { (void)UndoResult::failure("UNDO_OP", {unchanged}, ""); },
        "failure empty rejectionReason"
    );
    expectThrowsInvalidArgument(
        [&]() { (void)UndoResult::failure("UNDO_OP", {unchanged}, "  \t "); },
        "failure whitespace rejectionReason"
    );
    expectThrowsInvalidArgument(
        [&]() { (void)UndoResult::failure("UNDO_OP", {validChange}, "Rejected"); },
        "failure with mutated before/after values (C-46)"
    );

    std::cout << "[GROUP] UndoResult violations: done\n";
}

} // namespace

int main() {
    std::cout << "=== Running UndoResultTest ===\n";
    testUndoResultAndCommandValid();
    testUndoResultBoundaries();
    testUndoResultViolations();
    std::cout << "=== SUMMARY: " << g_passed << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
