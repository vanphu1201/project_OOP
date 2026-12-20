# Logistics-FCL — Giao diện Web trình bày đồ án OOP

Thư mục `web/` tách biệt hoàn toàn với lõi C++17 (không sửa file nào của các thành viên trong `include/`, `src/`, `tests/`). Backend Python chỉ dùng thư viện chuẩn, điều khiển trực tiếp file thực thi **`web/build/logistics_fcl.exe`**.

## Cách chạy khi trình bày với thầy

```powershell
python web/server.py
```

Sau đó mở trình duyệt tại: **http://127.0.0.1:8080**

- Bấm **Nạp lại Data Seed** trên thanh trên cùng để reset về đúng bộ dữ liệu mẫu (`data/seed/`).
- Mọi thao tác trên web đều chạy thật qua **`logistics_fcl.exe`** và hiển thị nguyên văn terminal đầu ra ở khung đen phía dưới.
