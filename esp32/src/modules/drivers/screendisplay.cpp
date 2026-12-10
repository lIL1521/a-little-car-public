#include "./drivers.h"
#include "./system.h"

// 实例化全局显示对象
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

SystemMonitor sysMonitor1;

// 3D立方体参数
const int CUBE_SIZE = 11;
const int16_t CUBE_CENTER_X = SCREEN_WIDTH - CUBE_SIZE - 4;
const int16_t CUBE_CENTER_Y = CUBE_SIZE + 4;

// 监控信息显示区域（放在立方体下方，避免重叠）
const int16_t MONITOR_X = 2;
const int16_t MONITOR_Y = 1;

Point3D cube[] = {
  {-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1},
  {-1, -1, 1},  {1, -1, 1},  {1, 1, 1},  {-1, 1, 1}
};

// 旋转与帧率变量
float angleX = 0, angleY = 0, angleZ = 0;
const float ROTATION_SPEED = 0.02;
unsigned long frameCount = 0;
unsigned long lastFPSUpdate = 0;
float fps = 0;

static Point3D project(Point3D point) {
  return {
    point.x * CUBE_SIZE + CUBE_CENTER_X,
    point.y * CUBE_SIZE + CUBE_CENTER_Y,
    point.z
  };
}

// 内部辅助函数：旋转算法
static void rotateX(Point3D &p, float angle) {
  float y = p.y;
  p.y = y * cos(angle) - p.z * sin(angle);
  p.z = y * sin(angle) + p.z * cos(angle);
}

static void rotateY(Point3D &p, float angle) {
  float x = p.x;
  p.x = x * cos(angle) - p.z * sin(angle);
  p.z = x * sin(angle) + p.z * cos(angle);
}

static void rotateZ(Point3D &p, float angle) {
  float x = p.x;
  p.x = x * cos(angle) - p.y * sin(angle);
  p.y = x * sin(angle) + p.y * cos(angle);
}

// 初始化显示屏
void initDisplay() {
  Serial.begin(115200);
  
  // 初始化I2C
  Wire.begin();
  
  if(!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
    Serial.println(F("SSD1306 allocation failed"));
    for(;;);
  }
  
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.display();
  Serial.println(F("OLED I2C初始化成功！"));
}

// 更新旋转角度
void updateCubeRotation() {
  angleX += ROTATION_SPEED;
  angleY += ROTATION_SPEED * 0.7;
  angleZ += ROTATION_SPEED * 0.3;
}

// 绘制立方体
void drawCubeFrame() {
  Point2D screenPoints[8];
  
  // 旋转并投影所有顶点
  for (int i=0; i<8; i++) {
    Point3D tp = cube[i];
    rotateX(tp, angleX);
    rotateY(tp, angleY);
    rotateZ(tp, angleZ);
    Point3D proj = project(tp);
    screenPoints[i].x = static_cast<float>(proj.x);
    screenPoints[i].y = static_cast<float>(proj.y);
  }
  
  // 定义12条边
  const int edges[12][2] = {
    {0,1}, {1,2}, {2,3}, {3,0},
    {4,5}, {5,6}, {6,7}, {7,4},
    {0,4}, {1,5}, {2,6}, {3,7}
  };
  
  // 绘制边
  for (auto &edge : edges) {
    Point2D p1 = screenPoints[edge[0]];
    Point2D p2 = screenPoints[edge[1]];
    display.drawLine(p1.x, p1.y, p2.x, p2.y, SSD1306_WHITE);
  }
}

// 新增：在屏幕右侧绘制系统监控信息
// 更新后的监控绘制函数
void drawSystemMonitor() {
  SystemStatus_t status = sysMonitor1.getStatus();

  int16_t xPos = MONITOR_X;
  int16_t yPos = 0; // 用满 8 行（0~56）

  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  display.setCursor(xPos, yPos); display.print("Heap:"); display.println(status.free_heap); yPos += 8;
  display.setCursor(xPos, yPos); display.print("Max:");  display.println(ESP.getMaxAllocHeap()); yPos += 8;
  display.setCursor(xPos, yPos); display.print("Min:");  display.println(ESP.getMinFreeHeap()); yPos += 8;
  display.setCursor(xPos, yPos); display.print("FPS:");  display.println((int)fps); yPos += 8;

  display.setCursor(xPos, yPos);
  display.print("WiFi:");
  display.println(WiFi.status() == WL_CONNECTED ? "ON" : "OFF");
  yPos += 8;

  display.setCursor(xPos, yPos);
  display.print("BLE:");
  if (!bluetooth_is_ready()) display.println("OFF");
  else display.println(bluetooth_is_connected() ? "CONN" : "ADV");
  yPos += 8;

  struct tm timeinfo;
  if (isTimeSynced() && getLocalTime(&timeinfo, 0)) {
     char dateBuf[12], timeBuf[10];
     strftime(dateBuf, sizeof(dateBuf), "%m-%d", &timeinfo);
     strftime(timeBuf, sizeof(timeBuf), "%H:%M:%S", &timeinfo);
     display.setCursor(xPos, yPos); display.print("D:"); display.println(dateBuf); yPos += 8;
     display.setCursor(xPos, yPos); display.print("T:"); display.println(timeBuf);
} else {
     display.setCursor(xPos, yPos); display.println("D:--"); yPos += 8;
     display.setCursor(xPos, yPos); display.println("T:--:--");
  }
  }

// 获取当前FPS
float getCurrentFPS() {
  frameCount++;
  if (millis() - lastFPSUpdate >= 1000) {
    fps = frameCount * 1000.0 / (millis() - lastFPSUpdate);
    lastFPSUpdate = millis();
    frameCount = 0;
    // Serial.print("FPS: ");
    // Serial.println(fps);
  }
  return fps;
}


void screen_refresh()
{
  display.clearDisplay();
  updateCubeRotation();
  drawCubeFrame();
  drawSystemMonitor(); 
  getCurrentFPS();
  display.display();
}