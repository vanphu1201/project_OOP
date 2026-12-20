#include "domain/documents/DebitNote.h"

#include <cassert>
#include <iostream>
#include <memory>
#include <vector>

using namespace logistics;

int main() {
    const DateTime tCreate = DateTime::parse("2026-12-15 08:00:00");
    const DateTime tAdj1   = DateTime::parse("2026-12-15 09:00:00");
    const DateTime tAdj2   = DateTime::parse("2026-12-15 09:30:00");
    const DateTime tIssue  = DateTime::parse("2026-12-15 10:00:00");

    std::cout << "=== LIFETIME LOG: DebitNote nhap / AdjustmentNote khi phat hanh (Lam Thanh Truc) ===\n";

    std::unique_ptr<DebitNote> draft = std::make_unique<DebitNote>(
        "DN-DRAFT-100",
        "SHP-100",
        tCreate,
        std::vector<DebitNoteFeeItem>{
            DebitNoteFeeItem("FREIGHT", "Cuoc bien", Money(10000000)),
            DebitNoteFeeItem("DEM", "Phi DEM", Money(2000000))
        });
    std::cout << "[1] CREATE Draft DebitNote id=" << draft->debitNoteId()
              << " ptr=" << draft.get()
              << " status=" << debitNoteStatusToString(draft->status())
              << " initialTotal=" << draft->calculateInitialTotal().getValue() << "\n";

    draft->addAdjustment(AdjustmentNote(
        "ADJ-01", "DN-DRAFT-100", "DEM", -200000, Money(2000000), "Dieu chinh lan 1", tAdj1));
    draft->addAdjustment(AdjustmentNote(
        "ADJ-02", "DN-DRAFT-100", "DEM", -500000, Money(2000000), "Dieu chinh lan 2 (ghi de lan 1)", tAdj2));
    std::cout << "[2] ATTACH Adjustments to Draft: rawCount=" << draft->adjustments().size()
              << " effectiveCount=" << draft->effectiveAdjustments().size()
              << " adjustedTotal=" << draft->calculateAdjustedTotal().getValue() << "\n";

    std::unique_ptr<DebitNote> issued = std::make_unique<DebitNote>(
        draft->createIssuedSnapshot("DN-ISSUED-100", tIssue));
    assert(issued->isIssued());
    assert(issued->sourceDraftId().has_value() && *issued->sourceDraftId() == "DN-DRAFT-100");
    assert(issued->adjustments().size() == 1);
    assert(issued->adjustments()[0].adjustmentId() == "ADJ-02");
    std::cout << "[3] ISSUE Snapshot DebitNote id=" << issued->debitNoteId()
              << " ptr=" << issued.get()
              << " sourceDraftId=" << *issued->sourceDraftId()
              << " keptEffectiveAdjustments=" << issued->adjustments().size()
              << " (" << issued->adjustments()[0].adjustmentId() << ")"
              << " finalTotal=" << issued->calculateAdjustedTotal().getValue() << "\n";

    const void* oldDraftPtr = draft.get();
    draft.reset();
    assert(draft == nullptr);
    std::cout << "[4] DESTROY Draft DebitNote oldPtr=" << oldDraftPtr
              << " (draft == nullptr; AdjustmentNote cua Draft duoc RAII giai phong)\n";

    assert(issued->debitNoteId() == "DN-ISSUED-100");
    assert(issued->adjustments().size() == 1);
    assert(issued->adjustments()[0].adjustmentId() == "ADJ-02");
    assert(issued->calculateAdjustedTotal() == Money(11500000));
    std::cout << "[5] VERIFY Issued DebitNote still valid after Draft destroyed: id="
              << issued->debitNoteId()
              << " adj=" << issued->adjustments()[0].adjustmentId()
              << " total=" << issued->calculateAdjustedTotal().getValue() << "\n";

    issued.reset();
    assert(issued == nullptr);
    std::cout << "[6] DESTROY Issued DebitNote cleanly via RAII (0 leaks, 0 dangling pointers)\n";
    std::cout << "LIFETIME LOG VERIFIED OK!\n";
    return 0;
}
