# Meluadyne v0.13 — trình chỉnh cao độ ARA/VST3 cá nhân (dò pitch, tách note, chỉnh pitch/vibrato/drift/formant)

## Yêu cầu (Windows)
- Visual Studio 2022 (workload "Desktop development with C++"), CMake ≥ 3.22, Git

## Build
    cmake -B build
    cmake --build build --config Release
Plugin tự copy vào `C:\Program Files\Common Files\VST3` (chạy terminal bằng quyền Admin lần đầu,
hoặc copy tay file `.vst3` trong `build\Meluadyne_artefacts\Release\VST3`).
Mở Cubase 15 -> Studio > VST Plug-in Manager > Update, rồi chèn Meluadyne vào insert của track vocal.

## Test thuật toán không cần JUCE
    g++ -O2 -std=c++17 tests/yin_test.cpp -o yin_test && ./yin_test

## Lộ trình
1. [x] v0.1 Dò cao độ realtime (YIN), hiển thị nốt + cents
2. [x] v0.2 Thu audio từ host, phân tích offline -> đường cong pitch trên piano-roll
3. [x] v0.3 Tách thành các "note blob" (khối note + độ lệch cents, màu ngả cam khi lệch nhiều)
4. [x] v0.4 Giao diện piano-roll: chọn note, kéo lên/xuống, double-click để snap
5. [x] v0.5 Dịch cao độ từng note (PSOLA, giữ formant, đoạn chuyển tiếp trượt mượt)
6. [x] v0.6 Tích hợp ARA2: target `MeluadyneARA` (đọc audio trực tiếp từ clip Cubase, phát lại bản đã sửa)
7. [ ] v0.7+ Formant, vibrato, timing, snap theo thang âm...

## Build không cần cài Visual Studio (GitHub Actions, chỉ dùng giao diện web)
1. Tạo repo trên GitHub, upload các file dự án (thư mục `Source`, `tests`, `CMakeLists.txt`, `README.md`).
2. Web không upload được thư mục ẩn `.github`, nên tạo workflow bằng tay: Add file > Create new file,
   gõ tên `.github/workflows/build.yml` (gõ dấu `/` sẽ tự tạo thư mục), dán nội dung file `github-workflow-build.yml`
   (nằm cạnh README này), rồi Commit.
3. Tab Actions sẽ tự chạy "Build Meluadyne ARA (Windows)" (mất khoảng 10-20 phút lần đầu).
4. Bấm vào lần chạy đó, kéo xuống mục Artifacts, tải `MeluadyneARA-VST3` (file zip chứa thư mục `Meluadyne ARA.vst3`).
5. Copy thư mục `Meluadyne ARA.vst3` vào `C:\Program Files\Common Files\VST3`.

## Dùng bản ARA trong Cubase 15
Copy cả thư mục `Meluadyne ARA.vst3` vào `C:\Program Files\Common Files\VST3`, mở Cubase,
VST Plug-in Manager > Update. Chọn một audio event -> tab Audio Extensions (Lower Zone / Sample Editor)
-> chọn "Meluadyne ARA".

Giao diện (note dạng khối trên lưới nốt, dạng sóng bên trong, thước thời gian, playhead):
- Công cụ **Pitch** (phím P): click note để chọn, kéo lên/xuống. Mặc định vào đúng nốt bán cung; giữ Alt để kéo tự do (cents)
- Công cụ **Vibrato** (phím V): kéo lên/xuống để tăng/giảm biên độ dao động của note (0% = phẳng, 100% = gốc, 200% = gấp đôi)
- Công cụ **Drift** (phím D): kéo lên/xuống để chỉnh phần "trôi" chậm của cao độ trong note (đầu note thấp rồi vuốt lên, v.v.): xuống = làm phẳng, 0% = hoàn toàn phẳng. Vibrato giờ chỉ tác động lên dao động nhanh
- **Thang âm** (hàng công cụ thứ hai): chọn Tông (C..B) và loại thang (Major, Minor, Pentatonic, Blues...). Các nốt thuộc thang được tô sáng trên lưới. Kéo note, "Chỉnh note"/"Chỉnh tất cả" và Double-click sẽ hút về nốt thuộc thang gần nhất. "Chromatic" = mọi nửa cung (như trước)
- **Phím mũi tên lên/xuống**: dời các note đã chọn một nốt trong thang (Shift = một quãng tám)
- Công cụ **Timing** (phím T): trỏ vào ranh giới giữa hai note liền nhau (vùng tím "Timing"), kéo sang trái/phải để dời thời điểm chuyển nốt. Âm thanh hai note được co giãn tương ứng nhưng cao độ giữ nguyên; độ dài cả clip không đổi. Double-click ranh giới để đặt lại. Chỉ áp dụng cho các note nối nhau (không qua chỗ im lặng). Tách/Gộp note sẽ đặt lại timing
- Công cụ **Formant** (phím F): kéo lên/xuống để dịch "màu giọng" (đường bao phổ) của note mà không đổi cao độ, tối đa ±12 nửa cung. Hữu ích khi kéo note đi xa làm giọng nghe lạ
- Công cụ **Cắt/Gộp** (phím X): click vào giữa một note để cắt đôi tại vị trí con trỏ; click vào ranh giới giữa hai note liền nhau (hiện vùng cam "Gộp") để gộp lại. Undo được
- Kéo vùng trống để chọn nhiều note; Shift+click để thêm/bớt; Ctrl+A chọn hết. Kéo một note đã chọn thì cả nhóm di chuyển cùng nhau
- Double-click hoặc phím S: chỉnh note về đúng nốt gần nhất. Thanh "Mức chỉnh" cho phép chỉnh một phần (ví dụ 60%)
- Nút "Chỉnh note" / "Chỉnh tất cả", Reset note / Reset tất cả (Delete), Undo / Redo (Ctrl+Z / Ctrl+Y)
- Công cụ **Tay** (phím H) hoặc **giữ chuột giữa** (ở bất kỳ công cụ nào): kéo để di chuyển khung nhìn tự do cả ngang lẫn dọc
- Lăn chuột: cuộn ngang; Shift + lăn: cuộn dọc; Ctrl + lăn: zoom ngang; Ctrl + Shift + lăn: zoom dọc
