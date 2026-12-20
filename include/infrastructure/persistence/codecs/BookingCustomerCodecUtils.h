#pragma once

#include <cstdint>
#include <filesystem>
#include <istream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace logistics {

// Tiện ích định dạng văn bản và ghi/đọc tệp nguyên tử cho các codec phân hệ Booking & Customer.
// Quy ước định dạng đồng bộ với FileAuditLogger:
// - UTF-8 không BOM, xuống dòng LF, phân cách trường theo tầng '|' -> ';' -> ','.
// - Escape bằng '\\': \\, \|, \;, \,, \n, \r.
// - Tách delimiter luôn thực hiện trên chuỗi còn nguyên escape; chỉ unescape ở trường lá.
namespace codec_utils {

// Escape các ký tự điều khiển và phân cách (\\, |, ;, ,, \n, \r) để bảo toàn nguyên vẹn trên một dòng.
std::string escapeCodecField(std::string_view input);

// Giải escape trường lá; ném std::runtime_error nếu gặp chuỗi escape hỏng hoặc dấu '\' treo cuối chuỗi.
std::string unescapeCodecField(std::string_view input);

// Tách chuỗi theo delimiter trong khi bỏ qua delimiter đã được escape và giữ nguyên escape cho tầng con.
// Ném std::runtime_error nếu chuỗi kết thúc bằng dấu '\' treo.
std::vector<std::string> splitEscapedCodecFields(std::string_view input, char delimiter);

// Chuẩn hóa dòng codec đầu vào: loại bỏ UTF-8 BOM ("\xEF\xBB\xBF") ở đầu dòng
// và ký tự '\r' ở cuối dòng (tương thích CRLF/LF khi gọi trực tiếp deserializeLine()).
std::string_view normalizeCodecLine(std::string_view line) noexcept;

// Phân tích số nguyên 64-bit chặt chẽ (không khoảng trắng đầu/cuối, không ký tự dư, chống tràn số).
// Ném std::runtime_error nếu chuỗi không hợp lệ.
std::int64_t parseStrictInt64(std::string_view text);

// Đọc từng dòng không rỗng từ stream (bỏ '\r' cuối dòng nếu có); ném std::runtime_error nếu lỗi luồng đọc.
std::vector<std::string> readNonEmptyCodecLines(std::istream& in);

// Mở và đọc toàn bộ nội dung dòng từ tệp:
// - Trả std::nullopt CHỈ khi tệp chưa tồn tại.
// - Ném std::runtime_error nếu đường dẫn rỗng, là thư mục, hoặc tồn tại nhưng không mở/đọc được.
std::optional<std::vector<std::string>> readLinesFromCodecFile(const std::filesystem::path& filePath);

// Ghi nội dung xuống tệp bằng cơ chế tệp tạm + đổi tên nguyên tử (hoạt động cả khi ghi đè tệp cũ trên Windows/POSIX).
// Tạo thư mục cha nếu chưa tồn tại; dọn tệp tạm và ném std::runtime_error nếu xảy ra lỗi I/O.
void writeFileAtomically(const std::filesystem::path& filePath, const std::string& content);

} // namespace codec_utils

} // namespace logistics
