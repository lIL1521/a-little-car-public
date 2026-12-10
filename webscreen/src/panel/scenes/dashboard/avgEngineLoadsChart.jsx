import React from "react";

// IMU 圆盘仪表：显示加速度合成幅值 |a|=√(x²+y²+z²)，单位 g（用户实测最高 1g）
// 0~1g 映射 0~100% 弧线；中心数值直接显示幅值、保留 2 位小数（如 0.98）
const AvgEngineLoadsChart = ({ ApexGaugeChart, imu }) => {
  const accel = imu?.accel;
  let value = 0;
  if (accel && [accel.x, accel.y, accel.z].every((v) => typeof v === "number")) {
    const mag = Math.sqrt(accel.x ** 2 + accel.y ** 2 + accel.z ** 2);
    value = Math.min(100, mag * 100); // 0~1g → 0~100%
  }
  return (
    <ApexGaugeChart
      title="IMU 加速度 (g)"
      value={value}
      formatValue={(v) => (v / 100).toFixed(2)}
    />
  );
};

export default AvgEngineLoadsChart;
