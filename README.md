# File System Performance Test Suite

## 测试项说明

本项目实现了以下性能测试项，分别针对三种不同的存储系统。**每个测试项默认运行 10 次，自动统计最小值、最大值和平均值**。

### 1. SPIFFS Performance Tests

#### PERF-03: SPIFFS Write Speed (文件系统写入速度)
- **测试内容**: 写入 1MB 文件到 SPIFFS 分区并测量总时间
- **测试次数**: 10 次
- **统计指标**: 最小速度、最大速度、平均速度 (KB/s)

#### PERF-04: SPIFFS Read Speed (文件系统读取速度)
- **测试内容**: 从 SPIFFS 分区读取 1MB 文件并测量总时间
- **测试次数**: 10 次
- **统计指标**: 最小速度、最大速度、平均速度 (KB/s)

### 2. FATFS Performance Tests

#### PERF-03: FATFS Write Speed
- **测试内容**: 写入 1MB 文件到 FATFS 分区并测量总时间
- **测试次数**: 10 次
- **统计指标**: 最小速度、最大速度、平均速度 (KB/s)

#### PERF-04: FATFS Read Speed
- **测试内容**: 从 FATFS 分区读取 1MB 文件并测量总时间
- **测试次数**: 10 次
- **统计指标**: 最小速度、最大速度、平均速度 (KB/s)

### 3. NVS Performance Tests

#### PERF-05: NVS Write Speed
- **测试内容**: 写入 100 个键值对到 NVS 并测量总时间
- **测试次数**: 10 次
- **统计指标**: 最小时间、最大时间、平均时间 (ms)

#### NVS Read Speed
- **测试内容**: 从 NVS 读取 100 个键值对并测量总时间
- **测试次数**: 10 次
- **统计指标**: 最小时间、最大时间、平均时间 (ms)

## 构建和运行

### 1. 设置环境
```bash
cd /home/libo/esp/gitlab_release_v5_5/test_filesystem
. ../export.sh
```

### 2. 配置目标芯片
```bash
# 对于 ESP32
idf.py set-target esp32

# 或其他芯片，例如
# idf.py set-target esp32s3
# idf.py set-target esp32c3
```

### 3. 编译项目
```bash
idf.py build
```

### 4. 烧录并监控
```bash
idf.py -p /dev/ttyUSB0 flash monitor
```

## 测试输出示例

测试过程中会显示每次迭代的进度：

```
******** SPIFFS Performance Tests ********
=== PERF-03: SPIFFS Write Speed Test (x10) ===
Iteration 1/10...
Iteration 2/10...
...
SPIFFS Write Test Completed

=== PERF-04: SPIFFS Read Speed Test (x10) ===
Iteration 1/10...
...
SPIFFS Read Test Completed
```

所有测试完成后，会统一打印结果摘要表格：

```
========================================================================
                    PERFORMANCE TEST RESULTS SUMMARY                    
========================================================================
Test Iterations: 10 per test
File Size: 1 MB, Buffer Size: 4 KB
NVS Test: 100 key-value pairs
------------------------------------------------------------------------

[SPIFFS Performance]
  Write Speed:
    Min:     421.35 KB/s
    Max:     445.78 KB/s
    Average: 433.21 KB/s
  Read Speed:
    Min:     812.45 KB/s
    Max:     856.23 KB/s
    Average: 834.67 KB/s

[FATFS Performance]
  Write Speed:
    Min:     498.12 KB/s
    Max:     532.67 KB/s
    Average: 515.43 KB/s
  Read Speed:
    Min:     1021.34 KB/s
    Max:     1078.56 KB/s
    Average: 1049.21 KB/s

[NVS Performance]
  Write Time (100 keys):
    Min:     445.23 ms
    Max:     478.91 ms
    Average: 461.34 ms
    Avg per key: 4.613 ms
  Read Time (100 keys):
    Min:     11.23 ms
    Max:     13.45 ms
    Average: 12.34 ms
    Avg per key: 0.123 ms

========================================================================
                         TEST COMPLETED                                 
========================================================================
```

## 结果保存和对比

### 方法 1: 直接复制终端输出
测试完成后的结果摘要表格可以直接从终端复制保存。

### 方法 2: 保存到文件
```bash
# 运行测试并保存输出到文件
idf.py monitor | tee test_results_$(date +%Y%m%d_%H%M%S).log
```

### 方法 3: 使用脚本提取结果
可以使用 grep 或 awk 从日志中提取关键数据：

```bash
# 提取所有平均值
grep "Average:" test_results.log

# 提取 SPIFFS 结果
grep -A 10 "SPIFFS Performance" test_results.log

# 提取汇总表格
sed -n '/PERFORMANCE TEST RESULTS SUMMARY/,/TEST COMPLETED/p' test_results.log
```

## 配置选项

可以在 `test_filesystem.c` 中修改以下参数：

```c
#define TEST_FILE_SIZE_MB 1      // 测试文件大小（默认 1MB）
#define BUFFER_SIZE (4 * 1024)   // 读写缓冲区大小（默认 4KB）
#define NVS_TEST_COUNT 100       // NVS 测试的键值对数量（默认 100）
#define TEST_ITERATIONS 10       // 每个测试的迭代次数（默认 10）
```

## 分区表

项目使用自定义分区表 `partitions.csv`，包含：
- NVS: 24KB（用于 NVS 测试）
- PHY_INIT: 4KB
- Factory App: 1MB
- SPIFFS Storage: 1MB（用于 SPIFFS 测试）
- FATFS Storage: 2MB（用于 FATFS 测试，使用 Wear Levelling）

总共需要约 4MB Flash 空间。

## 性能对比

使用统计数据可以更准确地比较不同存储系统的性能：

| 存储系统 | 写入速度 (平均) | 读取速度 (平均) | 稳定性 |
|---------|----------------|----------------|--------|
| **SPIFFS** | ~430 KB/s | ~830 KB/s | 通过 Min/Max 判断 |
| **FATFS** | ~515 KB/s | ~1049 KB/s | 通过 Min/Max 判断 |
| **NVS** | ~4.6 ms/key | ~0.12 ms/key | 通过 Min/Max 判断 |

**稳定性判断**：如果 Max 和 Min 差距较小（< 10%），说明性能稳定。

## 注意事项

1. **测试时间**: 每个测试项运行 10 次，总测试时间约 5-10 分钟
2. **Flash 磨损**: 频繁测试会增加 Flash 磨损，建议不要在生产设备上长期运行
3. **性能波动**: 前几次迭代可能性能较低（冷启动），后续会稳定
4. **结果可靠性**: 10 次迭代的平均值比单次测试更准确
5. **温度影响**: Flash 温度会影响性能，建议在相同环境下对比测试
6. **首次运行**: 首次运行时会格式化所有分区
7. **Flash 空间**: 确保 Flash 有足够空间（至少 4MB）

## 故障排查

如果遇到问题，请参考：
- `TROUBLESHOOTING.md` - 常见问题排查
- `ERRNO_22_FIX.md` - FATFS 特定问题
- `FATFS_BINARY_MODE_FIX.md` - 二进制模式问题

## ESP-IDF 版本

- 支持 ESP-IDF v5.5 及以上版本
