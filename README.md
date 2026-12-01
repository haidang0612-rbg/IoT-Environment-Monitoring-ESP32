# Hệ thống Giám sát Môi trường & Cảnh báo An toàn Thông minh IoT (ESP32 + MQTT TLS + PyQt5)

Hệ thống IoT giám sát các chỉ số môi trường (nhiệt độ, độ ẩm, nồng độ khí gas/khói) theo thời gian thực, hỗ trợ cảnh báo tại chỗ và giám sát tập trung quy mô lớn qua giao thức bảo mật **MQTT TLS (Port 8883)** kết hợp ứng dụng Desktop **Python (PyQt5)** phân quyền người dùng (RBAC).

---

## 🎥 Demo & Mô phỏng Thực tế

* **Video Demo hoạt động thực tế:** [Chèn link YouTube Unlisted của bạn tại đây]
* **Mô phỏng trực tuyến (Wokwi):** [Chèn link dự án Wokwi nếu có]

---

## 🏗️ Kiến trúc Hệ thống

```text
[Cảm biến DHT22 & MQ-2] ──► [ESP32 (C++ / PlatformIO)] ──► [OLED SSD1306 + Còi/LED]
                                      │
                               MQTT TLS (Port 8883)
                                      ▼
                            [HiveMQ Cloud Broker]
                                      │
                           Wildcard Topic (1000+ Nodes)
                                      ▼
                    [Python PyQt5 Desktop App (RBAC)]
