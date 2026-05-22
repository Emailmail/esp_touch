# SmartHome TCP Protocol

## 角色

| 设备 | 网络角色 | 说明 |
|------|---------|------|
| Display ESP32 | TCP Server | 显示家居状态，接收指令 |
| Transmitter ESP32 | TCP Client | 按键触发/测试，发送控制指令 |

## 网络参数

| 参数 | 值 |
|------|-----|
| Display IP | `10.234.164.119`（硬编码，按实际修改） |
| 端口 | `3333` |
| Display WiFi | 启动后连接 WiFi，获取 IP 后启动 TCP Server |

## 数据格式

TCP Client 向 Server 发送 **1 个字节**，低 4 位对应 4 个设备：

```
  bit 7  6  5  4    3       2       1       0
┌────┬───┬───┬───┬───────┬───────┬───────┬───────┐
│  0 │ 0 │ 0 │ 0 │ 窗户  │晾衣架 │ 风扇  │ 空调  │
└────┴───┴───┴───┴───────┴───────┴───────┴───────┘
 保留（填 0）
```

| Bit | 设备 | 说明 |
|-----|------|------|
| 0 | 空调 (AC) | 0=OFF, 1=ON |
| 1 | 风扇 (Fan) | 0=OFF, 1=ON |
| 2 | 晾衣架 (Rack) | 0=OFF, 1=ON |
| 3 | 窗户 (Window) | 0=OFF, 1=ON |
| 7-4 | 保留 | 必须为 0 |

### 示例

| 数据 | 空调 | 风扇 | 晾衣架 | 窗户 |
|------|------|------|--------|------|
| `0x00` | OFF | OFF | OFF | OFF |
| `0x01` | ON | OFF | OFF | OFF |
| `0x02` | OFF | ON | OFF | OFF |
| `0x05` | ON | OFF | ON | OFF |
| `0x0F` | ON | ON | ON | ON |

## 连接流程

```
Transmitter (TCP Client)               Display (TCP Server)
       │                                        │
       │  ─── TCP connect :3333 ────────────→  │
       │  ←── 连接成功 ──────────────────────   │
       │                                        │
       │  ─── send 1 byte (0x01) ──────────→  │  → 更新屏幕: 空调=ON
       │                                        │
       │  ─── send 1 byte (0x0F) ──────────→  │  → 更新屏幕: 全部=ON
       │                                        │
       │  ─── close ────────────────────────→  │  → 保持状态不变
       │                                        │
       │  1s 后重连...                          │
```

## 断开处理

- Display 检测到客户端断连后，**保持设备状态不变**，回到 accept 等待下一次连接
- Display 同时只服务一个客户端连接
- Transmitter 断开后每隔 **1 秒** 尝试重连

## Display 端（TCP Server）实现要点

1. **启动时机**：WiFi 连接获取 IP 后，创建 TCP Server 监听 `3333`
2. **Socket 设置**：`SO_REUSEADDR`，避免重启后端口占用
3. **接收**：`recv()` 读取 1 字节（非阻塞或带超时）
4. **解析**：按位解析，更新设备状态
5. **显示**：更新屏幕，显示 4 个设备的 ON/OFF 状态
6. **断线**：客户端断开后，回到 `accept()` 等待新连接
7. **保持原有功能**：传感器 + 环境监测 + 钉钉通知 保持不变

### TCP Server 伪代码

```
sock = socket(AF_INET, SOCK_STREAM)
bind(sock, 3333)
listen(sock, 1)

loop:
    client = accept(sock)
    loop:
        n = recv(client, 1_byte)
        if n <= 0: break   // 客户端断开
        update_devices(1_byte)
        refresh_display()
    close(client)
```

## Transmitter 端（TCP Client）实现要点

1. **连接**：`connect()` 到 Display IP `10.234.164.119:3333`
2. **发送**：`send()` 1 字节数据
3. **断线重连**：断开后隔 1 秒重连
4. **WiFi**：连接和 Display 相同的 WiFi

### TCP Client 伪代码

```
connect_wifi()

loop:
    sock = socket(AF_INET, SOCK_STREAM)
    if connect(sock, DISPLAY_IP, 3333) != 0:
        sleep(1s)
        continue
    loop:
        state = flip_one_device(state)
        send(sock, state, 1)
        sleep(1s)
    close(sock)
```
