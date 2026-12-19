# Nhật ký debug – Phạm Phương Vy

Ngày 19/12/2026, thực hiện kiểm thử độc lập với g++ C++17 và hợp đồng giả lập. Nội dung ghi các lỗi thực tế xuất hiện khi tạo và chạy mã; không phải lỗi phát sinh trong repo của cả nhóm.

## Bug 01 – Biên dịch lỗi chuỗi xuống dòng
- Bug gặp phải: Trong ImportValidator.cpp, TariffMenu.cpp, ImportMenu.cpp và tệp chạy thử, ký tự xuống dòng bị chuyển thành xuống dòng thật trong chuỗi C++. Compiler báo missing terminating character. Build thất bại.
- Cách debug: Đọc tên file và dòng lỗi đầu tiên trong log, kiểm tra chuỗi chứa ký tự trắng và chuỗi xuất menu. Sửa escape \n, \t, \r để chuỗi giữ đúng cú pháp C++, rồi build lại.
- Minh chứng: 01_Bug_Chuoi.png và log 01_Bug_Chuoi.txt (log gốc đầy đủ).

## Bug 02 – Thiếu dấu đóng namespace
- Bug gặp phải: Sau sửa Bug 01, compiler còn báo expected '}' at end of input tại TariffMenu.cpp.
- Cách debug: Đối chiếu vị trí mở namespace logistics với dấu đóng cuối file, bổ sung dấu } còn thiếu. Biên dịch lại toàn bộ mã của Vy với test harness độc lập, tất cả kiểm thử qua.
- Minh chứng: 02_Bug_Namespace.png, 02_Bug_Namespace.txt, 03_DaSua_TestPass.png, 03_DaSua_TestPass.txt.

## Vấn đề môi trường – LeakSanitizer
- Lần chạy sanitizer với LeakSanitizer mặc định dừng vì LeakSanitizer không chạy được dưới cơ chế ptrace của môi trường.
- Chạy lại với ASAN_OPTIONS=detect_leaks=0 và -fsanitize=address,undefined. Tất cả ca kiểm thử đã chạy qua, không có báo cáo ASan/UBSan. Điều này không chứng minh không rò rỉ bộ nhớ; phải bật LeakSanitizer khi nhóm chạy trên môi trường hỗ trợ.
- Minh chứng: 04_LeakSanitizer_MoiTruong.txt, 05_ASan_UBSan_Pass.png, 05_ASan_UBSan_Pass.txt.

Ảnh PNG là bản kết xuất từ log lệnh thật, không phải ảnh chụp GitHub/IDE hay ảnh tự dựng kết quả. Giữ lại các log gốc để đối chiếu. Log chưa phải xác nhận D4 cả nhóm hoàn tất; tiếp tục bổ sung khi ghép API thật và chạy CTest.

## Bug 03 – Tham chiếu đến chuỗi của ImportReport tạm
- Bug gặp phải khi rà lại code: API cũ getMessage() trả const std::string& ngay cả khi đối tượng ImportReport là đối tượng tạm. Nếu tiếp tục giữ tham chiếu, chuỗi đã bị hủy cuối biểu thức.
- Cách debug: Viết test static_assert đòi hỏi getter trên đối tượng tạm trả std::string. Biên dịch test với header cũ, nhận lỗi static assertion failed. Thêm overload const & (tham chiếu) và const && (giá trị), bổ sung test khởi tạo báo cáo Completed không được còn dòng Valid chưa xử lý.
- Minh chứng: log 07_ImportReport_Regression.txt là lần biên dịch test với header cũ. Log 08_QuyChuan_TestPass.txt và 09_QuyChuan_ASan_UBSan.txt là kết quả chạy lại sau sửa. Đây là lỗi được phát hiện qua phân tích API và tái hiện bằng kiểm thử biên dịch, không phải lỗi đã phát sinh trong GitHub của nhóm.
