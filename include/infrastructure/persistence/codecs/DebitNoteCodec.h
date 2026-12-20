#pragma once

#include "domain/documents/DebitNote.h"

#include <filesystem>
#include <istream>
#include <memory>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace logistics {

// Codec lưu/đọc Entity DebitNote (kèm DebitNoteFeeItem và AdjustmentNote).
// Tác giả: Lâm Thanh Trúc (tuân thủ quy chuẩn codecs/ của nhóm).
// Schema (8 trường phân cách '|'):
//   debitNoteId|shipmentId|status|createdAt|issuedAt|sourceDraftId|feeItems|adjustments
// Trong đó:
// - feeItems phân cách ';', mỗi khoản phí gồm 3 trường con phân cách ',':
//     escapedFeeItemId,escapedLabel,amountInt64
// - adjustments phân cách ';', mỗi phiếu điều chỉnh gồm 6 trường con phân cách ',':
//     escapedAdjustmentId,escapedDebitNoteId,escapedFeeItemId,adjustmentAmountInt64,escapedReason,createdAt
// - Vì DebitNote vô hiệu hóa Copy (D3), deserializeLine/readAll/loadFromFile trả về std::unique_ptr<DebitNote>.
class DebitNoteCodec {
public:
    static std::string serializeLine(const DebitNote& debitNote);
    static std::unique_ptr<DebitNote> deserializeLine(std::string_view line);

    static void writeAll(std::ostream& out, const std::vector<const DebitNote*>& debitNotes);
    static std::vector<std::unique_ptr<DebitNote>> readAll(std::istream& in);

    static void saveToFile(const std::filesystem::path& filePath,
                           const std::vector<const DebitNote*>& debitNotes);
    static std::vector<std::unique_ptr<DebitNote>> loadFromFile(const std::filesystem::path& filePath);
};

} // namespace logistics
