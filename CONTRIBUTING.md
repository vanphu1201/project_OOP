# Hướng dẫn đóng góp và quy chuẩn triển khai code

Tài liệu này tóm tắt quy chuẩn chung của nhóm cho dự án **Logistics-FCL (OOPR230279)**.

## 1. Nguyên tắc tổ chức và kiến trúc

- **Một class, một chủ sở hữu chính**: mỗi file chỉ do chủ sở hữu chỉnh sửa; thành viên khác sử dụng public API đã thống nhất.
- **Kiến trúc 3 tầng**:
  - `Presentation`: nhận input, hiển thị output; không chứa quy tắc nghiệp vụ.
  - `Domain Core`: giữ invariant, Entity, Value Object, Service và interface; không `#include` lớp Infrastructure, không đọc file hay đồng hồ hệ thống trực tiếp.
  - `Infrastructure`: hiện thực interface từ Domain Core và quản lý tài nguyên (RAII); không thay Entity ra quyết định nghiệp vụ.
- **`src/main.cpp`** là Composition Root duy nhất, tạo đối tượng và tiêm phụ thuộc qua constructor.
- Chốt public interface, schema dữ liệu và quyền sở hữu trước khi viết `.cpp`.

## 2. Cấu trúc thư mục và quy ước file

- Tách biệt tuyệt đối `.h` (`include/`) và `.cpp` (`src/`).
- `tests/include/` chỉ chứa header kiểm thử (Fake); `tests/src/` chứa implementation Fake và file test (`ClassNameTest.cpp`).
- Interface thuần, enum và type alias chỉ dùng `.h`; không tạo `.cpp` rỗng.
- Ví dụ include: `#include "domain/booking/Shipment.h"`. **Không** `#include` trực tiếp file `.cpp`.
- Mỗi thành viên quản lý `CMakeLists.txt` của module dưới `src/` hoặc `tests/src/`; `CMakeLists.txt` cấp gốc do Trần Văn Phú quản lý.
- Codec lưu/đọc từng Entity đặt tại `include/infrastructure/persistence/codecs/` và `src/infrastructure/persistence/codecs/`, do tác giả Entity viết theo schema do Nguyễn Thị Hồng Vân thống nhất.

## 3. Quy trình GitHub (Single Main + File Ownership + Small Commit)

Không tạo nhánh phụ; mỗi thành viên làm việc trực tiếp trên `main` bằng Git identity cá nhân.

### Trước khi bắt đầu code

```bash
git status
git pull --ff-only origin main
```

### Khi hoàn thành một chức năng nhỏ

Chỉ stage các file thuộc phạm vi phụ trách (không dùng `git add .` hàng ngày):

```bash
git add <duong-dan-file-cua-ban>
git commit -m "feat(module): mo ta ngan gon bang tieng Viet"
git pull --rebase origin main
cmake --build build
ctest --test-dir build --output-on-failure
git push origin main
```

- Lần đầu khởi tạo build: `cmake -S . -B build`.
- **Không** dùng `git push --force` hoặc `git reset --hard` để xử lý conflict.
- Nếu cần sửa file của người khác, trao đổi với chủ sở hữu để chốt API và để chủ sở hữu cập nhật.

### Quy tắc commit (ghi tiếng Việt)

Các tiền tố chuẩn:

- `feat(scope): ...` — thêm chức năng / class mới
- `fix(scope): ...` — sửa lỗi nghiệp vụ hoặc kỹ thuật
- `test(scope): ...` — thêm hoặc cập nhật kiểm thử
- `refactor(scope): ...` — cải tiến cấu trúc giữ nguyên hành vi
- `docs(scope): ...` — cập nhật tài liệu / hợp đồng
- `build(scope): ...` — cập nhật cấu hình CMake / build

## 4. Quy chuẩn code C++17

- Chuẩn **C++17**, `namespace logistics`.
- Đặt tên: class `PascalCase`, method/biến `camelCase`, member `camelCase_`, tên file trùng tên class.
- Định dạng: 4 spaces, `#pragma once`, mã hóa **UTF-8 (không BOM)**, xuống dòng **LF**.
- Header chỉ dùng `.h`, implementation chỉ dùng `.cpp`.
- Ưu tiên **Rule of Zero**, value semantics, `std::unique_ptr` cho sở hữu; reference/con trỏ thô chỉ dùng quan sát.
- Lớp cơ sở đa hình phải có virtual destructor; dùng `override`; đảm bảo `const`-correctness.
- Ghi rõ invariant ở đầu mỗi class quan trọng; constructor thiết lập cam kết; không tạo setter tùy tiện.
- Comment tiếng Việt, identifier tiếng Anh.
- Không commit `build/`, file thực thi, cấu hình IDE cá nhân, `data/runtime/` hoặc log tạm.

## 5. Điều kiện hoàn thành (Definition of Done)

- Đúng D2 và D3 (P1–P5); invariant được viết rõ và có test hợp lệ, biên, cố tình vi phạm.
- Biên dịch C++17 với `-Wall -Wextra` sạch (hoặc có giải trình); tất cả test liên quan đều pass.
- Chạy sạch dưới AddressSanitizer / UndefinedBehaviorSanitizer trên nền tảng hỗ trợ và lưu kết quả thực chạy vào `docs/test-evidence/`.
- Không phá hợp đồng hoặc sửa file ngoài phạm vi phụ trách; lịch sử commit và nhật ký đóng góp đã được lưu.
- Hoàn thiện lifetime log bắt buộc kèm giải thích qua Ownership Map:
  - **Vân**: lifetime log của `Container`.
  - **Trúc**: lifetime log của `DebitNote` nháp / `AdjustmentNote` khi phát hành.
