# 存储系统性能测试对比

## 测试概览

本项目测试三种不同的 ESP32 存储系统的读写性能。

## 测试项目对照表

| 测试ID | 测试项 | 存储系统 | 测试内容 | 性能指标 |
|--------|--------|----------|----------|----------|
| PERF-03 | File System Write Speed | SPIFFS | 写入 1MB 文件 | 写入速度 (KB/s) |
| PERF-04 | File System Read Speed | SPIFFS | 读取 1MB 文件 | 读取速度 (KB/s) |
| PERF-03 | File System Write Speed | FATFS | 写入 1MB 文件 | 写入速度 (KB/s) |
| PERF-04 | File System Read Speed | FATFS | 读取 1MB 文件 | 读取速度 (KB/s) |
| PERF-05 | NVS Write Speed | NVS | 写入 100 个键值对 | 提交时间 (ms) |
| - | NVS Read Speed | NVS | 读取 100 个键值对 | 总时间 (ms) |

## 存储系统特性对比

### SPIFFS (SPI Flash File System)
- **特点**: 
  - 轻量级文件系统
  - 专为 NOR Flash 设计
  - 自动磨损均衡
  - 不支持目录
- **优势**: 简单、占用资源少
- **劣势**: 性能相对较慢、不支持复杂目录结构
- **适用场景**: 日志记录、小文件存储、配置文件

### FATFS (File Allocation Table)
- **特点**:
  - 标准 FAT 文件系统
  - 支持完整目录结构
  - 使用 Wear Levelling 层
  - 兼容 PC 文件系统
- **优势**: 兼容性好、支持大文件、目录结构
- **劣势**: 占用 RAM 较多、需要更多 Flash 空间
- **适用场景**: 需要 PC 访问、大文件存储、复杂目录结构

### NVS (Non-Volatile Storage)
- **特点**:
  - 键值对存储
  - 专为配置数据设计
  - 内置磨损均衡和断电保护
  - 支持加密
- **优势**: 读取快速、可靠性高、API 简单
- **劣势**: 仅适合小数据量、不适合大文件
- **适用场景**: 系统配置、WiFi 凭证、设备参数

## 典型性能参考值

> 注意：以下数值为参考值，实际性能取决于芯片型号、Flash 类型、SPI 频率等因素

### ESP32 (40MHz SPI, QIO Mode)

| 操作 | SPIFFS | FATFS | NVS |
|------|--------|-------|-----|
| 顺序写入 | 300-500 KB/s | 400-700 KB/s | 3-5 ms/key |
| 顺序读取 | 600-900 KB/s | 800-1200 KB/s | 0.1-0.3 ms/key |

### ESP32-S3 (80MHz SPI, Octal Mode)

| 操作 | SPIFFS | FATFS | NVS |
|------|--------|-------|-----|
| 顺序写入 | 500-800 KB/s | 700-1200 KB/s | 2-4 ms/key |
| 顺序读取 | 1000-1500 KB/s | 1500-2500 KB/s | 0.05-0.2 ms/key |

## 测试方法

### 文件系统测试 (SPIFFS/FATFS)
1. 写入测试：
   - 创建 1MB 测试文件
   - 使用 4KB 缓冲区分块写入
   - 测量总时间并计算速度

2. 读取测试：
   - 读取已创建的 1MB 测试文件
   - 使用 4KB 缓冲区分块读取
   - 测量总时间并计算速度

### NVS 测试
1. 写入测试：
   - 写入 100 个 uint32_t 键值对
   - 调用 nvs_commit() 提交到 Flash
   - 测量总提交时间

2. 读取测试：
   - 读取 100 个键值对
   - 测量总读取时间

## 性能优化建议

### SPIFFS 优化
- 增大 page_size 可提高性能但增加 RAM 占用
- 减少碎片化可提高读写速度
- 定期进行 garbage collection

### FATFS 优化
- 增大 allocation_unit_size 可提高大文件性能
- 使用 Wear Levelling 提高 Flash 寿命
- 调整缓冲区大小优化性能

### NVS 优化
- 批量写入后再 commit 减少写入次数
- 使用合适的数据类型（避免存储大 blob）
- 定期清理不用的键值对

## 选择建议

| 使用场景 | 推荐方案 |
|---------|---------|
| 系统配置/参数 | NVS |
| 日志文件 | SPIFFS |
| 音频/图片等媒体文件 | FATFS |
| 需要 PC 访问 | FATFS |
| 频繁读写的小数据 | NVS |
| 临时缓存数据 | SPIFFS |

## 运行测试

```bash
# 编译并烧录
idf.py build flash monitor

# 测试将自动运行并输出所有三种存储系统的性能数据
```
