import { Box, useTheme, Typography, Chip } from "@mui/material";
import { DataGrid } from "@mui/x-data-grid";
import { useEffect, useState } from "react";
import { tokens } from "../../theme";
import { getToken, AUTH_CHANGED_EVENT } from "../../../auth";
import { useDeviceData } from "../../ws/DeviceDataProvider";

// 设备状态信息表：对接后端真实设备（esp32 / stm32）
// - 设备列表来自 GET /api/devices（配对设备，含离线）
// - 在线状态来自 WS 实时推送（useDeviceData）
//   ・ESP32：最近 ESP32_ALIVE_MS 内有 sensors 推送即在线（心跳 3s）
//   ・STM32：sensors.stm32.online == 1（ESP32 上报的 UART 心跳）
const API_BASE = import.meta.env.VITE_API_BASE_URL || "/api";
const ESP32_ALIVE_MS = 10000; // 超过该时长未收到推送视为 ESP32 离线

const GeneratorStatus = () => {
  const theme = useTheme();
  const colors = tokens(theme.palette.mode);
  const { devices } = useDeviceData();
  const [deviceList, setDeviceList] = useState([]);

  // 拉取已配对设备列表（登录/退出时刷新）
  useEffect(() => {
    const load = async () => {
      const token = getToken();
      if (!token) {
        setDeviceList([]);
        return;
      }
      try {
        const res = await fetch(`${API_BASE}/devices`, {
          headers: { Authorization: `Bearer ${token}` },
        });
        if (res.ok) {
          const data = await res.json();
          setDeviceList(data?.devices || []);
        }
      } catch {
        // 后端不可达：保持空列表
      }
    };
    load();
    window.addEventListener(AUTH_CHANGED_EVENT, load);
    return () => window.removeEventListener(AUTH_CHANGED_EVENT, load);
  }, []);

  // 每台配对设备生成 ESP32 / STM32 两行；排序固定 ESP32 → STM32
  const rows = [];
  deviceList.forEach((d) => {
    const mac = d.ble_mac;
    const live = devices[mac];
    const sensors = live?.sensors;
    const esp32Online =
      !!live && !!sensors && Date.now() - (live.ts || 0) < ESP32_ALIVE_MS;
    const stm32Online = sensors?.stm32?.online === 1;
    rows.push(
      {
        id: `${mac}-esp32`,
        device: "ESP32",
        mac,
        status: esp32Online ? "在线" : "离线",
        online: esp32Online,
        ts: live?.ts,
      },
      {
        id: `${mac}-stm32`,
        device: "STM32",
        mac,
        status: stm32Online ? "在线" : "离线",
        online: stm32Online,
        ts: live?.ts,
      }
    );
  });
  rows.sort((a, b) => (a.device < b.device ? -1 : a.device > b.device ? 1 : 0));

  const fmtTs = (ts) =>
    ts ? new Date(ts).toLocaleTimeString("zh-CN", { hour12: false }) : "--";

  const columns = [
    {
      field: "device",
      headerName: "设备",
      flex: 1,
      cellClassName: "name-column--cell",
    },
    { field: "mac", headerName: "MAC", flex: 1.6 },
    {
      field: "status",
      headerName: "状态",
      flex: 1,
      renderCell: (params) => (
        <Chip
          size="small"
          label={params.value}
          sx={{
            color: params.row.online
              ? colors.greenAccent[300]
              : colors.redAccent[300],
            fontWeight: "bold",
          }}
        />
      ),
    },
    {
      field: "ts",
      headerName: "更新时间",
      flex: 1.2,
      renderCell: (params) => fmtTs(params.value),
    },
  ];
  return (
    <>
      <Box
        height="75vh"
        maxWidth="100%"
        gridColumn="span 12"
        mb="10px"
        sx={{
          "& .MuiDataGrid-root": {
            border: "none",
          },
          "& .MuiDataGrid-cell": {
            border: "none",
          },
          "& .name-column--cell": {
            color: colors.greenAccent[300],
          },
          "& .MuiDataGrid-columnHeaders": {
            backgroundColor: colors.blueAccent[700],
            borderBottom: "none",
          },
          "& .MuiDataGrid-virtualScroller": {
            backgroundColor: colors.primary[400],
          },
          "& .MuiDataGrid-footerContainer": {
            borderTop: "none",
            backgroundColor: colors.blueAccent[700],
          },
          "& .MuiCheckbox-root": {
            color: `${colors.greenAccent[200]} !important`,
          },
          "& .MuiDataGrid-iconSeparator": {
            color: colors.primary[100],
          },
          "& .MuiDataGrid-toolbarContainer .MuiButton-text": {
            color: `${colors.gray[100]} !important`,
          },
          "& .css-1uh4g4p .MuiDataGrid-columnHeaderTitle": {
             color: `${colors.primary[100]} !important`,
          },
        }}
      >
        <Box mb="10px">
          <Typography variant="h2" fontWeight="600" color={colors.gray[100]}>
            设备状态信息
          </Typography>
        </Box>
        <DataGrid
          rows={rows}
          columns={columns}
          pageSizeOptions={[10, 25, 50, 100]}
          initialState={{
            pagination: {
              paginationModel: {
                pageSize: 10,
              },
            },
            sorting: {
              sortModel: [{ field: "device", sort: "asc" }],
            },
          }}
        />
      </Box>
    </>
  );
};

export default GeneratorStatus;
