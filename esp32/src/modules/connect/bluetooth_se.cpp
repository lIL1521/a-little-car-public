#include "./connect.h"

static volatile bool g_ble_connected = false;
static volatile bool g_ble_ready = false;

const char *SERVICE_UUID = "12345678-1234-5678-1234-56789abcdef0";
const char *CHARACTERISTIC_UUID = "abcdef01-1234-5678-1234-56789abcdef0";

const size_t MAX_DATA_SIZE = 80 * 1024; 

static NimBLECharacteristic *g_pCharacteristic = nullptr;

void bluetooth_send_string(const char *text)
{
    if (!g_pCharacteristic) {
        Serial.println("[BLE] send failed: g_pCharacteristic is NULL");
        return;
    }
    g_pCharacteristic->setValue((const uint8_t *)text, strlen(text));
    if (g_pCharacteristic->notify()) {
        Serial.printf("[BLE] SEND: \"%s\"\n", text);
    } else {
        Serial.println("[BLE] notify failed (client not subscribed?)");
    }
}

class BleServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* pServer, NimBLEConnInfo& connInfo) override {
    g_ble_connected = true;
    Serial.println("[BLE] client connected");
  }

  void onDisconnect(NimBLEServer* pServer, NimBLEConnInfo& connInfo, int reason) override {
    g_ble_connected = false;
    Serial.println("[BLE] client disconnected");
    pServer->startAdvertising();
  }
};

class BleCharCallbacks : public NimBLECharacteristicCallbacks
{
  void onWrite(NimBLECharacteristic *pCharacteristic, NimBLEConnInfo &connInfo) override
  {
    // --- 配置参数 ---
    const unsigned long LOG_INTERVAL_VALID = 3000;
    const unsigned long LOG_INTERVAL_ERROR = 5000;
    const size_t MAX_DATA_SIZE = 20 * 1024;

    // 获取协商后的 ATT_MTU，数据载荷上限 = ATT_MTU - 3（ATT 操作码 + handle 开销）
    uint16_t attMtu = connInfo.getMTU();
    size_t MTU_SIZE = (attMtu > 3) ? (attMtu - 3) : 20;

    // --- 静态变量 ---
    static uint8_t rxBuffer[MAX_DATA_SIZE];
    static size_t rxBufferLen = 0;
    static bool isDiscarding = false;
    static unsigned long lastValidLogTime = 0;
    static unsigned long lastErrorLogTime = 0;

    size_t dataLen = pCharacteristic->getValue().length();
    if (dataLen == 0)
      return;

    // ★ 先拷贝前 512 字节到本地栈缓冲区，用于包头检测（避免 NimBLE 内部指针在 Serial 输出时失效）
    const uint8_t *srcData = pCharacteristic->getValue().data();
    uint8_t localBuf[512];
    size_t copyLen = (dataLen < sizeof(localBuf)) ? dataLen : sizeof(localBuf);
    memcpy(localBuf, srcData, copyLen);

    // --- 0. 入口打印：无论收到什么都打印出来 ---
    Serial.printf("[BLE] RAW (%d bytes): ", dataLen);
    for (size_t i = 0; i < copyLen; i++) {
      Serial.printf("%02X ", localBuf[i]);
    }
    Serial.println();

    // --- 1. 包头检测（使用本地副本，安全可靠） ---
    bool isHeaderValid = (copyLen >= 2 && localBuf[0] == 0x63 && localBuf[1] == 0x54);

    // --- 2. 状态机处理 ---

    // A. 收到合法包头 -> 重置状态，开始新包
    if (isHeaderValid)
    {
      isDiscarding = false;

      if (dataLen <= MAX_DATA_SIZE)
      {
        // ★ 从原始源拷贝完整数据（localBuf 可能被截断到 512 字节）
        memcpy(rxBuffer, srcData, dataLen);
        rxBufferLen = dataLen;

        // 单包（< MTU）→ 直接处理；多包（== MTU）→ 缓冲等待后续分包
        if (dataLen < MTU_SIZE)
        {
          if (millis() - lastValidLogTime > LOG_INTERVAL_VALID)
          {
            Serial.printf("[BLE] Packet received (%d bytes).\n", dataLen);
            lastValidLogTime = millis();
          }
          processReceivedData(rxBuffer, rxBufferLen);
          rxBufferLen = 0;
        }
        else
        {
          if (millis() - lastValidLogTime > LOG_INTERVAL_VALID)
          {
            Serial.printf("[BLE] Multi-packet start (%d bytes).\n", dataLen);
            lastValidLogTime = millis();
          }
        }
        return;
      }
      else
      {
        isDiscarding = true;
        rxBufferLen = 0;
        if (millis() - lastErrorLogTime > LOG_INTERVAL_ERROR)
        {
          Serial.println("[BLE] Security: Single packet > 20KB.");
          lastErrorLogTime = millis();
        }
      }
      return;
    }

    // B. 收到非包头数据 (后续分包)
    if (isDiscarding)
      return;

    if (rxBufferLen > 0)
    {
      if (rxBufferLen + dataLen > MAX_DATA_SIZE)
      {
        isDiscarding = true;
        rxBufferLen = 0;
        if (millis() - lastErrorLogTime > LOG_INTERVAL_ERROR)
        {
          Serial.println("[BLE] Security: Combined data > 20KB. Discarding.");
          lastErrorLogTime = millis();
        }
        return;
      }

      memcpy(rxBuffer + rxBufferLen, srcData, dataLen);
      rxBufferLen += dataLen;

      if (dataLen < MTU_SIZE)
      {
        bool shouldPrintLog = (millis() - lastValidLogTime > LOG_INTERVAL_VALID);
        if (shouldPrintLog)
        {
          Serial.printf("[BLE] Packet complete. Total: %d bytes.\n", rxBufferLen);
          lastValidLogTime = millis();
        }
        processReceivedData(rxBuffer, rxBufferLen);
        rxBufferLen = 0;
      }
    }
    else
    {
      if (millis() - lastErrorLogTime > LOG_INTERVAL_ERROR)
      {
        Serial.println("[BLE] Discarded: Invalid header.");
        lastErrorLogTime = millis();
      }
    }
  }

  void processReceivedData(const uint8_t *data, size_t len)
  {
    processReceivedData1(data, len);
  }
};

void bluetooth_setup() {
  static bool inited = false;
  if (inited) return;
  inited = true;

  NimBLEDevice::init("ESP32_BLE_Device");
  NimBLEServer *pServer = NimBLEDevice::createServer();
  pServer->setCallbacks(new BleServerCallbacks());
  
  NimBLEService *pService = pServer->createService(SERVICE_UUID);
  
  // 增加 WRITE 属性
  g_pCharacteristic =
      pService->createCharacteristic(CHARACTERISTIC_UUID, 
                                     NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::NOTIFY);
  NimBLECharacteristic *pCharacteristic = g_pCharacteristic;
  
  pCharacteristic->setCallbacks(new BleCharCallbacks());
  pCharacteristic->setValue("Hello from ESP32!");
  pService->start();

  NimBLEAdvertising *pAdvertising = NimBLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(SERVICE_UUID);

  NimBLEAdvertisementData scanData;
  scanData.setName("ESP32_BLE_Device");
  pAdvertising->setScanResponseData(scanData);
  pAdvertising->start();

  g_ble_ready = true;
  Serial.println("[BLE] Advertising started");
}

bool bluetooth_is_connected() { return g_ble_connected; }
bool bluetooth_is_ready() { return g_ble_ready; }


//TODO:关于蓝牙弱信号连接的部分仍没处理，以及中途丢包部分，这是未来需要