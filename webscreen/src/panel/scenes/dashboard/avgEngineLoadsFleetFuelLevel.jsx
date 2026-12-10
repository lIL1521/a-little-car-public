import React, { useState } from "react";
import { Box, Typography } from "@mui/material";
import { fleetData } from "../../data/fleetData";
import AvgEngineLoadsChart from "./avgEngineLoadsChart";
import { useDeviceData } from "../../ws/DeviceDataProvider";
import FleetFuelLevelChart from "./fleetFuelLevelChart";
import FeetOverviewDataBox from "./feetOverviewDataBox";
import { availableMetrics } from "../../data/availableMetrics";
import MetricTrendModal from "./metricTrendModal";

// 圆盘仪表：模块级定义（避免随父组件高频重渲染重建组件类型）。
// 纯 SVG 自绘圆环：数据变化即重绘（React 驱动，天然实时），CSS transition 平滑；
// 弃用 react-apexcharts radialBar（其响应式更新在持续数据流下不可靠，只在挂载/卸载时重绘）。
const ApexGaugeChart = ({ title, value, formatValue }) => {
  const fillColor =
    value <= 80 ? "#4ade80" : value <= 90 ? "#facc15" : "#f87171";
  // 默认显示百分比；传入 formatValue 时按调用方要求格式化（如 IMU 幅值 2 位小数）
  const formatter = formatValue || ((val) => val + "%");

  const r = 80;
  const c = 2 * Math.PI * r; // 周长
  const filled = ((Math.max(0, Math.min(100, value)) / 100) * c).toFixed(1);

  return (
    <Box position="relative" width={220} height={220}>
      <svg width={220} height={220} viewBox="0 0 220 220">
        {/* 底环 */}
        <circle
          cx={110}
          cy={110}
          r={r}
          fill="none"
          stroke="#e0e0e0"
          strokeWidth={14}
        />
        {/* 数值弧线：从顶部顺时针 */}
        <circle
          cx={110}
          cy={110}
          r={r}
          fill="none"
          stroke={fillColor}
          strokeWidth={14}
          strokeLinecap="round"
          strokeDasharray={`${filled} ${c}`}
          transform="rotate(-90 110 110)"
          style={{ transition: "stroke-dasharray 0.4s ease, stroke 0.4s ease" }}
        />
      </svg>
      <Box
        position="absolute"
        top={0}
        left={0}
        right={0}
        bottom={0}
        display="flex"
        flexDirection="column"
        alignItems="center"
        justifyContent="center"
        gap="4px"
      >
        <Typography fontSize="26px" fontWeight="bold" color={fillColor}>
          {formatter(value)}
        </Typography>
        <Typography fontSize="13px" textAlign="center">
          {title}
        </Typography>
      </Box>
    </Box>
  );
};

const AvgEngineLoadsFleetFuelLevel = ({
  theme,
  colors,
  isXlDevices,
  selectedData,
}) => {
  // IMU 实时数据：取第一台有传感器推送的设备（后端 WS sensors）
  const { devices } = useDeviceData();
  const liveMac = Object.keys(devices).find((m) => devices[m]?.sensors);
  const liveSensors = liveMac ? devices[liveMac].sensors : null;
  const imu = {
    accel: liveSensors?.accel,
    gyro: liveSensors?.gyro,
    orient: liveSensors?.orient,
    gps: liveSensors?.gps,
    esp32Online: liveSensors?.esp32?.online,
    stm32Online: liveSensors?.stm32?.online,
  };

  // GPS 定位读数（与 IMU 同帧，来自 iPhone 传感器流）
  const gps = imu.gps;
  const fmtCoord = (v) => (typeof v === "number" ? v.toFixed(5) : "--");
  const fmtAlt = (v) => (typeof v === "number" ? `${v.toFixed(1)} m` : "--");
  const gpsRows = [
    ["纬度", fmtCoord(gps?.lat)],
    ["经度", fmtCoord(gps?.lon)],
    ["海拔", fmtAlt(gps?.alt)],
    [
      "定位状态",
      typeof gps?.status === "number" ? (gps.status ? "有效" : "无效") : "--",
    ],
  ];

  // const [selectedRegion] = useState(Object.keys(fleetData)[0]);
  const [modalMetricTitle, setModalMetricTitle] = useState();
  const [modalChartType, setModalChartType] = useState("line");
  const [modalMetricData, setModalMetricData] = useState([]);
  const [isMetricTrendModalOpen, setIsMetricTrendModalOpen] = useState(false);
  // const selectedData = fleetData[selectedRegion];

  const openMetricTrendModal = (metricType, metricValue, chartType, realData) => {
    setModalMetricTitle(`IMU数据图(${metricType})`);
    setModalChartType(chartType);

    // 有真实数据（IMU 三轴）时直接展示，不生成 mock 曲线
    if (Array.isArray(realData) && realData.length) {
      setModalMetricData(realData);
      setIsMetricTrendModalOpen(true);
      return;
    }

    const metricConfig = availableMetrics.find((m) => m?.label === metricType);
    const dataPoints = [];
    const labels = [];

    for (let i = 0; i < 24; i++) {
      labels.push(`${i}:00`);
      const fluctuation =
        (Math.random() - 0.5) * (metricConfig?.fluctuation || 20);
      dataPoints.push(
        Math.max(
          0,
          Math.min(metricConfig?.max || 100, metricValue + fluctuation)
        )
      );
    }
    setModalMetricData(
      dataPoints.map((value, index) => ({ name: labels[index], value: value }))
    );
    setIsMetricTrendModalOpen(true);
  };

  return (
    <>
      <Box
        gridColumn={isXlDevices ? "span 4" : "span 4"}
        gridRow="span 2"
        backgroundColor={colors.primary[400]}
        p="30px"
        sx={{ cursor: "pointer" }}
        onClick={() =>
          openMetricTrendModal(
            "IMU三轴加速度",
            null,
            "bar",
            [
              { name: "X", value: imu.accel?.x },
              { name: "Y", value: imu.accel?.y },
              { name: "Z", value: imu.accel?.z },
            ]
          )
        }
      >
        <Box
          display="flex"
          alignItems="center"
          justifyContent="center"
          height="250px"
          mt="-20px"
        >
          <AvgEngineLoadsChart ApexGaugeChart={ApexGaugeChart} imu={imu} />
        </Box>
      </Box>

      <Box
        gridColumn={isXlDevices ? "span 4" : "span 4"}
        gridRow="span 2"
        backgroundColor={colors.primary[400]}
        p="30px"
        sx={{ cursor: "pointer" }}
        onClick={() =>
          openMetricTrendModal(
            "Fleet Fuel Level",
            selectedData?.fleetFuelLevel,
            "line"
          )
        }
      >
        <Box
          display="flex"
          alignItems="center"
          justifyContent="center"
          height="250px"
          mt="-20px"
        >
          <FleetFuelLevelChart
            ApexGaugeChart={ApexGaugeChart}
            selectedData={selectedData}
          />
        </Box>
      </Box>

      <Box
        gridColumn={isXlDevices ? "span 4" : "span 4"}
        gridRow="span 2"
        backgroundColor={colors.primary[400]}
        padding="30px"
      >
        <Typography variant="h5" fontWeight="600" mb="15px">
          GPS 定位
        </Typography>
        <Box height="200px" sx={{ width: "100%" }}>
          {gpsRows.map(([label, value]) => (
            <Box
              key={label}
              display="flex"
              justifyContent="space-between"
              alignItems="center"
              py="8px"
            >
              <Typography variant="h6" fontWeight="bold">
                {label}
              </Typography>
              <Typography variant="h6">{value}</Typography>
            </Box>
          ))}
        </Box>
      </Box>

      <FeetOverviewDataBox
        colors={colors}
        selectedData={selectedData}
        openMetricTrendModal={openMetricTrendModal}
      />
      <MetricTrendModal
        modalMetricTitle={modalMetricTitle}
        modalChartType={modalChartType}
        modalMetricData={modalMetricData}
        isOpen={isMetricTrendModalOpen}
        onClose={() => setIsMetricTrendModalOpen(false)}
        colors={colors}
      />
    </>
  );
};

export default AvgEngineLoadsFleetFuelLevel;
