#include "domain/common/DateTime.h"
#include "domain/documents/AdjustmentNote.h"
#include "domain/documents/DebitNote.h"
#include "domain/fees/Money.h"

#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using namespace logistics;

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool condition, const std::string& name) {
    if (condition) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << name << "\n";
    }
}

template <typename Ex, typename Fn>
void checkThrows(Fn&& fn, const std::string& name) {
    try {
        fn();
        ++g_failed;
        std::cerr << "[FAIL] Expected exception: " << name << "\n";
    } catch (const Ex&) {
        ++g_passed;
    } catch (...) {
        ++g_failed;
        std::cerr << "[FAIL] Unexpected exception type: " << name << "\n";
    }
}

std::vector<DebitNoteFeeItem> sampleCompletedFees() {
    return {
        DebitNoteFeeItem("CARGO_VALUE", "Tổng giá trị hàng hóa", Money(10000000)),
        DebitNoteFeeItem("FREIGHT", "Cước vận chuyển", Money(3000000)),
        DebitNoteFeeItem("DEM", "Phí lưu bãi DEM", Money(500000)),
        DebitNoteFeeItem("SURCHARGE_1", "Phụ phí nâng hạ", Money(250000))
    };
}

void testDebitNoteStatusAndFeeItem() {
    check(isValidDebitNoteStatus(DebitNoteStatus::Draft), "Draft valid");
    check(isValidDebitNoteStatus(DebitNoteStatus::Issued), "Issued valid");
    const auto badStatus = static_cast<DebitNoteStatus>(42);
    check(!isValidDebitNoteStatus(badStatus), "Invalid status rejected");
    check(debitNoteStatusToString(DebitNoteStatus::Draft) == "DRAFT", "Draft toString");
    check(debitNoteStatusToString(DebitNoteStatus::Issued) == "ISSUED", "Issued toString");
    check(debitNoteStatusToDisplayLabel(DebitNoteStatus::Draft) == "Chưa phát hành", "Draft label");
    check(debitNoteStatusToDisplayLabel(DebitNoteStatus::Issued) == "Đã phát hành", "Issued label");
    check(parseDebitNoteStatus("DRAFT") == DebitNoteStatus::Draft, "parse DRAFT");
    check(parseDebitNoteStatus("ISSUED") == DebitNoteStatus::Issued, "parse ISSUED");
    check(!parseDebitNoteStatus("draft").has_value(), "parse case-sensitive");
    checkThrows<std::invalid_argument>([&]() { (void)debitNoteStatusToString(badStatus); }, "toString bad enum");
    checkThrows<std::invalid_argument>([&]() { (void)debitNoteStatusToDisplayLabel(badStatus); }, "label bad enum");

    DebitNoteFeeItem fee(" FREIGHT ", " Cước vận chuyển ", Money(1500));
    check(fee.feeItemId() == "FREIGHT" && fee.label() == "Cước vận chuyển" && fee.amount() == Money(1500),
          "FeeItem trims fields and preserves Money");
    checkThrows<std::invalid_argument>([&]() {
        DebitNoteFeeItem("  ", "Label", Money(100));
    }, "FeeItem rejects blank id");
    checkThrows<std::invalid_argument>([&]() {
        DebitNoteFeeItem("ID", "  ", Money(100));
    }, "FeeItem rejects blank label");
}

void testDraftCreationAndInvariants() {
    static_assert(!std::is_copy_constructible_v<DebitNote>, "DebitNote copy ctor must be deleted");
    static_assert(!std::is_copy_assignable_v<DebitNote>, "DebitNote copy assign must be deleted");
    static_assert(std::is_move_constructible_v<DebitNote>, "DebitNote must be move constructible");
    static_assert(std::is_move_assignable_v<DebitNote>, "DebitNote must be move assignable");

    const DateTime t0(2026, 5, 10, 8, 0, 0);

    DebitNote draft(" DN-001 ", " SHP-001 ", t0, sampleCompletedFees());
    check(draft.debitNoteId() == "DN-001", "Trims debitNoteId");
    check(draft.shipmentId() == "SHP-001", "Trims shipmentId");
    check(draft.isDraft() && !draft.isIssued(), "Initial status is Draft");
    check(draft.status() == DebitNoteStatus::Draft, "Status enum Draft");
    check(!draft.issuedAt().has_value(), "Draft issuedAt is empty");
    check(!draft.sourceDraftId().has_value(), "Draft sourceDraftId is empty");
    check(draft.adjustments().empty(), "Draft adjustments start empty");
    check(draft.canRevokeDraft(), "Empty Draft can be revoked");
    check(draft.calculateInitialTotal() == Money(13750000), "Initial total == 13,750,000");
    check(draft.calculateAdjustedTotal() == Money(13750000), "Adjusted total equals initial when no adjustment");
    check(draft.hasFeeItem("FREIGHT") && !draft.hasFeeItem("UNKNOWN"), "hasFeeItem works");

    DebitNote cancelledDraft("DN-CAN-1", "SHP-CAN-1", t0, {
        DebitNoteFeeItem("CANCEL_FEE", "Phí hủy Booking", Money(1200000)),
        DebitNoteFeeItem("SURCHARGE_PRE", "Phụ phí phát sinh trước hủy", Money(300000))
    });
    check(cancelledDraft.calculateInitialTotal() == Money(1500000), "Cancelled shipment debit note total");

    auto ptr = std::make_unique<DebitNote>(std::move(cancelledDraft));
    check(ptr->debitNoteId() == "DN-CAN-1" && ptr->isDraft(), "Move into unique_ptr succeeds");

    checkThrows<std::invalid_argument>([&]() {
        DebitNote("  ", "SHP-1", t0, sampleCompletedFees());
    }, "Rejects blank debitNoteId");
    checkThrows<std::invalid_argument>([&]() {
        DebitNote("DN-1", " ", t0, sampleCompletedFees());
    }, "Rejects blank shipmentId");
    checkThrows<std::invalid_argument>([&]() {
        DebitNote("DN-1", "SHP-1", t0, {});
    }, "Rejects empty feeItems");
    checkThrows<std::invalid_argument>([&]() {
        DebitNote("DN-1", "SHP-1", t0, {
            DebitNoteFeeItem("FREIGHT", "Cước 1", Money(100)),
            DebitNoteFeeItem("FREIGHT", "Cước 2", Money(200))
        });
    }, "Rejects duplicate feeItemId");
    checkThrows<std::invalid_argument>([&]() {
        DebitNote("DN-1", "SHP-1", t0, {
            DebitNoteFeeItem("DEM", "DEM", Money(0)),
            DebitNoteFeeItem("DET", "DET", Money(0))
        });
    }, "Rejects non-positive initial total (C-32)");
}

void testAdjustmentsRuleC35C36AndUndo() {
    const DateTime t0(2026, 5, 10, 8, 0, 0);
    DebitNote draft("DN-001", "SHP-001", t0, sampleCompletedFees());

    const Money freightOrig = draft.findFeeItem("FREIGHT")->amount();
    AdjustmentNote adj1("ADJ-1", "DN-001", "FREIGHT", -500000, freightOrig, "Giảm cước", t0.addMinutes(10));
    draft.addAdjustment(adj1);
    check(!draft.canRevokeDraft(), "Draft with AdjustmentNote cannot be revoked (YCTC5 LIFO)");
    check(draft.hasAdjustment("ADJ-1"), "hasAdjustment true for ADJ-1");
    check(draft.calculateAdjustedTotal() == Money(13250000), "Total after ADJ-1 == 13,250,000");

    AdjustmentNote adj2("ADJ-2", "DN-001", "FREIGHT", 200000, freightOrig, "Điều chỉnh lại cước", t0.addMinutes(20));
    draft.addAdjustment(adj2);
    check(draft.calculateAdjustedTotal() == Money(13950000), "C-36: ADJ-2 replaces ADJ-1 (not cumulative)");
    check(draft.effectiveAdjustments().size() == 1 && draft.effectiveAdjustments()[0].adjustmentId() == "ADJ-2",
          "Only ADJ-2 is effective for FREIGHT");

    const Money demOrig = draft.findFeeItem("DEM")->amount();
    AdjustmentNote adj3("ADJ-3", "DN-001", "DEM", -500000, demOrig, "Miễn DEM", t0.addMinutes(30));
    draft.addAdjustment(adj3);
    check(draft.calculateAdjustedTotal() == Money(13450000), "Independent adjustments on FREIGHT and DEM");
    check(draft.effectiveAdjustments().size() == 2, "Two effective adjustments across two fee items");

    checkThrows<std::invalid_argument>([&]() {
        AdjustmentNote wrongDn("ADJ-X1", "DN-OTHER", "FREIGHT", 100, freightOrig, "Sai DN", t0.addMinutes(31));
        draft.addAdjustment(wrongDn);
    }, "Rejects mismatched debitNoteId");
    checkThrows<std::invalid_argument>([&]() {
        AdjustmentNote dupId("ADJ-2", "DN-001", "DEM", 100, demOrig, "Trùng mã phiếu", t0.addMinutes(31));
        draft.addAdjustment(dupId);
    }, "Rejects duplicate adjustmentId");
    checkThrows<std::invalid_argument>([&]() {
        AdjustmentNote badFee("ADJ-X2", "DN-001", "NO_SUCH_FEE", 100, Money(500), "Sai khoản phí", t0.addMinutes(31));
        draft.addAdjustment(badFee);
    }, "Rejects unknown feeItemId");
    checkThrows<std::invalid_argument>([&]() {
        AdjustmentNote spoofed("ADJ-X3", "DN-001", "DEM", -600000, Money(1000000), "Vượt mức gốc thực", t0.addMinutes(31));
        draft.addAdjustment(spoofed);
    }, "Double-checks negative adjustment against actual DebitNote fee amount");
    check(draft.adjustments().size() == 3 && draft.calculateAdjustedTotal() == Money(13450000),
          "Failed addAdjustment leaves draft unchanged");

    AdjustmentNote removed2 = draft.removeAdjustment("ADJ-2");
    check(removed2.adjustmentId() == "ADJ-2", "removeAdjustment returns removed AdjustmentNote");
    check(!draft.hasAdjustment("ADJ-2"), "ADJ-2 removed from draft");
    check(draft.calculateAdjustedTotal() == Money(12750000),
          "After removing ADJ-2, FREIGHT reverts to ADJ-1 (-500k) and DEM keeps ADJ-3 (-500k)");

    checkThrows<std::invalid_argument>([&]() {
        (void)draft.removeAdjustment("ADJ-NOT-FOUND");
    }, "removeAdjustment rejects non-existent id");

    (void)draft.removeAdjustment("ADJ-3");
    (void)draft.removeAdjustment("ADJ-1");
    check(draft.adjustments().empty(), "All adjustments removed");
    check(draft.calculateAdjustedTotal() == draft.calculateInitialTotal(), "Total restored to initial");
    check(draft.canRevokeDraft(), "canRevokeDraft becomes true once no adjustments remain");
}

void testIssueSnapshotAndImmutability() {
    const DateTime t0(2026, 5, 10, 8, 0, 0);
    const DateTime tIssue(2026, 5, 10, 14, 30, 0);

    DebitNote zeroTotalDraft("DN-ZERO-1", "SHP-Z", t0, {
        DebitNoteFeeItem("FREIGHT", "Cước", Money(1000)),
        DebitNoteFeeItem("DEM", "DEM", Money(500))
    });
    zeroTotalDraft.addAdjustment(AdjustmentNote("ADJ-Z1", "DN-ZERO-1", "FREIGHT", -1000, Money(1000), "Giảm hết cước", t0.addMinutes(5)));
    zeroTotalDraft.addAdjustment(AdjustmentNote("ADJ-Z2", "DN-ZERO-1", "DEM", -500, Money(500), "Giảm hết DEM", t0.addMinutes(6)));
    check(zeroTotalDraft.calculateAdjustedTotal() == Money(0), "Adjusted total can reach 0 in draft");

    checkThrows<std::logic_error>([&]() {
        (void)zeroTotalDraft.createIssuedSnapshot("DN-ZERO-ISSUED", tIssue);
    }, "C-37: rejects issuing when adjusted total == 0");
    check(zeroTotalDraft.isDraft() && zeroTotalDraft.adjustments().size() == 2,
          "C-37: rejected issue preserves draft and all adjustments");

    zeroTotalDraft.addAdjustment(AdjustmentNote("ADJ-Z3", "DN-ZERO-1", "FREIGHT", -200, Money(1000), "Sửa lại giảm 200", t0.addMinutes(10)));
    check(zeroTotalDraft.calculateAdjustedTotal() == Money(800), "Updated adjusted total == 800");

    checkThrows<std::invalid_argument>([&]() {
        (void)zeroTotalDraft.createIssuedSnapshot("DN-ZERO-1", tIssue);
    }, "Rejects issued snapshot reusing draft debitNoteId");
    checkThrows<std::invalid_argument>([&]() {
        (void)zeroTotalDraft.createIssuedSnapshot("   ", tIssue);
    }, "Rejects blank issuedDebitNoteId");
    checkThrows<std::invalid_argument>([&]() {
        (void)zeroTotalDraft.createIssuedSnapshot("DN-ZERO-ISSUED", t0.addSeconds(-1));
    }, "Rejects issuedAt preceding createdAt");

    DebitNote issued = zeroTotalDraft.createIssuedSnapshot(" DN-ZERO-ISSUED ", tIssue);

    check(zeroTotalDraft.isDraft() && zeroTotalDraft.adjustments().size() == 3,
          "createIssuedSnapshot does not mutate source draft");

    check(issued.debitNoteId() == "DN-ZERO-ISSUED", "Issued id trimmed");
    check(issued.shipmentId() == "SHP-Z", "Issued preserves shipmentId");
    check(issued.isIssued() && !issued.isDraft(), "Issued status flag");
    check(issued.issuedAt().has_value() && *issued.issuedAt() == tIssue, "Issued timestamp stored");
    check(issued.sourceDraftId().has_value() && *issued.sourceDraftId() == "DN-ZERO-1",
          "Issued preserves sourceDraftId for C-47 traceability");
    check(issued.calculateInitialTotal() == Money(1500), "Issued preserves initial total");
    check(issued.calculateAdjustedTotal() == Money(800), "Issued preserves final adjusted total");
    check(issued.adjustments().size() == 2, "Issued snapshot keeps only effective adjustments (ADJ-Z3 & ADJ-Z2)");
    check(issued.hasAdjustment("ADJ-Z3") && issued.hasAdjustment("ADJ-Z2") && !issued.hasAdjustment("ADJ-Z1"),
          "Overridden ADJ-Z1 excluded from effective snapshot");

    const auto adjustedItems = issued.calculateAdjustedFeeItems();
    check(adjustedItems.size() == 2 && adjustedItems[0].amount() == Money(800) && adjustedItems[1].amount() == Money(0),
          "calculateAdjustedFeeItems returns exact final amounts");

    check(!issued.canRevokeDraft(), "Issued DebitNote cannot be revoked");
    checkThrows<std::logic_error>([&]() {
        AdjustmentNote late("ADJ-LATE", "DN-ZERO-ISSUED", "FREIGHT", 100, Money(1000), "Sửa sau phát hành", tIssue.addMinutes(1));
        issued.addAdjustment(late);
    }, "C-40/EC-14: rejects addAdjustment on Issued DebitNote");
    checkThrows<std::logic_error>([&]() {
        (void)issued.removeAdjustment("ADJ-Z3");
    }, "C-40: rejects removeAdjustment on Issued DebitNote");
    checkThrows<std::logic_error>([&]() {
        (void)issued.createIssuedSnapshot("DN-REISSUE", tIssue.addMinutes(5));
    }, "C-40: rejects re-issuing an Issued DebitNote");

    DebitNote cleanDraft("DN-CLEAN-1", "SHP-C", t0, {
        DebitNoteFeeItem("FREIGHT", "Cước", Money(2500000))
    });
    DebitNote cleanIssued = cleanDraft.createIssuedSnapshot("DN-CLEAN-2", tIssue);
    check(cleanIssued.isIssued() && cleanIssued.adjustments().empty()
          && cleanIssued.calculateAdjustedTotal() == Money(2500000),
          "EC-13: Issuing draft with 0 adjustments works cleanly");

    check(cleanDraft != cleanIssued, "Draft and issued snapshot have distinct identity");

    const std::int64_t halfMax = std::numeric_limits<std::int64_t>::max() / 2;
    DebitNote bigDraft("DN-BIG", "SHP-BIG", t0, {
        DebitNoteFeeItem("F1", "Fee 1", Money(halfMax)),
        DebitNoteFeeItem("F2", "Fee 2", Money(halfMax - 10))
    });
    checkThrows<std::overflow_error>([&]() {
        AdjustmentNote ovf("ADJ-OVF", "DN-BIG", "F2", 100, Money(halfMax - 10), "Tràn tổng", t0.addMinutes(1));
        bigDraft.addAdjustment(ovf);
    }, "Strong guarantee: rejects adjustment causing total Money overflow");
    check(bigDraft.adjustments().empty(), "Draft unchanged after overflow rejection");
}

} // namespace

int main() {
    testDebitNoteStatusAndFeeItem();
    testDraftCreationAndInvariants();
    testAdjustmentsRuleC35C36AndUndo();
    testIssueSnapshotAndImmutability();

    std::cout << "Passed: " << g_passed << ", Failed: " << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
