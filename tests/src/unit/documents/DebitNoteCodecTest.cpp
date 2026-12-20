#include "infrastructure/persistence/codecs/DebitNoteCodec.h"

#include <cassert>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace logistics;

namespace {

void testRoundTripDraftAndIssuedAndEscapeStandard() {
    const DateTime t1 = DateTime::parse("2026-12-10 08:00:00");
    const DateTime t2 = DateTime::parse("2026-12-10 09:30:00");
    const DateTime t3 = DateTime::parse("2026-12-10 11:00:00");

    DebitNote draft(
        "DN-DRAFT-01",
        "SHP-001",
        t1,
        {
            DebitNoteFeeItem("FREIGHT", "Cuoc bien | tuyen A,B;C \\ test", Money(10000000)),
            DebitNoteFeeItem("DEM", "Phi luu bai DEM", Money(2000000))
        }
    );
    draft.addAdjustment(AdjustmentNote(
        "ADJ-01", "DN-DRAFT-01", "DEM", -500000, Money(2000000),
        "Mien giam 500k; ly do: hop dong, uu dai | dot 1", t2));

    const std::string line = DebitNoteCodec::serializeLine(draft);
    assert(line.find("\\|") != std::string::npos);
    assert(line.find("\\;") != std::string::npos);
    assert(line.find("\\,") != std::string::npos);
    assert(line.find("\\\\") != std::string::npos);

    DebitNote issued = draft.createIssuedSnapshot("DN-ISSUED-01", t3);

    std::stringstream ss;
    DebitNoteCodec::writeAll(ss, {&draft, &issued});
    auto loaded = DebitNoteCodec::readAll(ss);
    assert(loaded.size() == 2);

    assert(loaded[0]->debitNoteId() == "DN-DRAFT-01");
    assert(loaded[0]->isDraft());
    assert(!loaded[0]->issuedAt().has_value());
    assert(!loaded[0]->sourceDraftId().has_value());
    assert(loaded[0]->feeItems().size() == 2);
    assert(loaded[0]->feeItems()[0].label() == "Cuoc bien | tuyen A,B;C \\ test");
    assert(loaded[0]->adjustments().size() == 1);
    assert(loaded[0]->adjustments()[0].reason() == "Mien giam 500k; ly do: hop dong, uu dai | dot 1");
    assert(loaded[0]->calculateAdjustedTotal() == Money(11500000));

    assert(loaded[1]->debitNoteId() == "DN-ISSUED-01");
    assert(loaded[1]->isIssued());
    assert(loaded[1]->issuedAt().has_value() && *loaded[1]->issuedAt() == t3);
    assert(loaded[1]->sourceDraftId().has_value() && *loaded[1]->sourceDraftId() == "DN-DRAFT-01");
    assert(loaded[1]->calculateAdjustedTotal() == Money(11500000));
}

void testSaveAndOverwriteFileAtomically() {
    const std::filesystem::path tmpFile =
        std::filesystem::temp_directory_path() / "logistics_debit_note_codec_test.dat";
    std::filesystem::path tempArtifact = tmpFile;
    tempArtifact += ".tmp";
    std::filesystem::remove(tmpFile);
    std::filesystem::remove(tempArtifact);

    const DateTime t1 = DateTime::parse("2026-12-11 10:00:00");
    DebitNote draft1("DN-FILE-01", "SHP-002", t1, {DebitNoteFeeItem("FREIGHT", "Cuoc", Money(5000000))});
    DebitNoteCodec::saveToFile(tmpFile, {&draft1});

    // Ghi de tep da ton tai (kiem chung atomic replace tren ca Windows va Linux).
    DebitNote draft2("DN-FILE-02", "SHP-003", t1, {DebitNoteFeeItem("FREIGHT", "Cuoc moi", Money(8000000))});
    DebitNoteCodec::saveToFile(tmpFile, {&draft2});
    assert(!std::filesystem::exists(tempArtifact));

    auto loaded = DebitNoteCodec::loadFromFile(tmpFile);
    assert(loaded.size() == 1);
    assert(loaded[0]->debitNoteId() == "DN-FILE-02");
    assert(loaded[0]->calculateInitialTotal() == Money(8000000));

    std::filesystem::remove(tmpFile);
}

void testInvalidInputsRejected() {
    bool threw = false;
    try {
        (void)DebitNoteCodec::deserializeLine("DN-1|SHP-1|Draft|bad");
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    assert(threw);

    // Tu choi khoang trang dau trong truong so nguyen (P2-06).
    bool threwLeadingSpace = false;
    try {
        (void)DebitNoteCodec::deserializeLine(
            "DN-1|SHP-1|Draft|2026-12-10 08:00:00|||FREIGHT,Cuoc, 5000|");
    } catch (const std::invalid_argument&) {
        threwLeadingSpace = true;
    }
    assert(threwLeadingSpace);
}

} // namespace

int main() {
    testRoundTripDraftAndIssuedAndEscapeStandard();
    testSaveAndOverwriteFileAtomically();
    testInvalidInputsRejected();
    std::cout << "ALL DebitNoteCodec TESTS PASSED!\n";
    return 0;
}
