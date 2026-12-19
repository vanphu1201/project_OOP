# Phạm Phương Vy – phạm vi đóng góp
- Tiền/biểu phí: Money, DemDetTier, Tariff, IFeeCalculator, FreightFeeCalculator, DemDetFeeCalculator.
- YC2: ICsvReader, CSVReader, ImportValidator, ImportService, ImportReport, FakeCsvReader.
- Menu: TariffMenu (chỉ xem), ImportMenu (preview/xác nhận).
- Kiểm thử unit, dữ liệu CSV mẫu, tài liệu hợp đồng và bằng chứng debug.
- Test đã thực hiện bằng g++ trên hợp đồng giả lập riêng; chưa có kiểm chứng tích hợp repo main. Không ghi nhận commit hoặc thao tác GitHub chưa thực hiện.
- Ghi nhật ký đóng góp/AI: sử dụng ChatGPT rà D2/D3/nháp, đề xuất API, triển khai mã và chạy test. Tác giả cần đọc lại, thống nhất API, chạy kiểm thử với nhóm và tự commit. Tiếp tục nhật ký đến khi chốt D4.

## Lần rà soát CONTRIBUTING.md (19/12/2026)
Bổ sung CMakeLists.txt thuộc 7 module riêng, test theo từng class, chú thích invariant, kiểm tra enum không hợp lệ, kiểm tra nhất quán báo cáo và an toàn tham chiếu. Mã CMake cấp gốc, main.cpp, các header thuộc thành viên khác và quy trình Git không bị sửa. Chưa thực hiện commit/push; cần ghép API thật và chạy CMake/CTest trong repo chung.
