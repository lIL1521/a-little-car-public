import {
  createContext,
  useContext,
  useEffect,
  useRef,
  useState,
} from "react";
import { AUTH_CHANGED_EVENT, getToken } from "../../auth";

// 服务器 WebSocket 约定（server/internal/api/ws.go）：
// - 端点 GET /ws，JWT 经 Sec-WebSocket-Protocol 子协议传递（登录返回的 token）
// - 推送消息格式：{"type":"status|sensors","mac":"..","data":{..}}
// - 订阅鉴权边界：只能收到当前用户名下设备的推送
//
// 本 Provider 只做订阅与缓存：按 mac 保存每台设备最新的 status / sensors，
// 断线按指数退避自动重连；退出登录时主动断开并清空数据（监听 AUTH_CHANGED_EVENT，
// 不依赖组件卸载），重新登录自动恢复订阅；UI 通过 useDeviceData() 读取实时数据。
const DeviceDataContext = createContext({
  status: "idle", // idle | connecting | open | closed
  devices: {}, // { [mac]: { status: {...}, sensors: {...}, ts } }
});

export function DeviceDataProvider({ children }) {
  const [status, setStatus] = useState("idle");
  const [devices, setDevices] = useState({});
  const devicesRef = useRef({});
  const wsRef = useRef(null);
  const [token, setToken] = useState(getToken);

  // 监听登录态变化（登录/退出登录），驱动 WebSocket 连接或断开
  useEffect(() => {
    const update = () => setToken(getToken());
    window.addEventListener(AUTH_CHANGED_EVENT, update);
    return () => window.removeEventListener(AUTH_CHANGED_EVENT, update);
  }, []);

  useEffect(() => {
    // 未登录或已退出：断开连接并清空设备数据
    if (!token) {
      try {
        wsRef.current?.close();
      } catch {
        // noop
      }
      wsRef.current = null;
      devicesRef.current = {};
      setDevices({});
      setStatus("idle");
      return;
    }

    let disposed = false;
    let retry = 0;
    let timer = null;

    const connect = () => {
      if (disposed) return;
      setStatus("connecting");
      const url = import.meta.env.VITE_WS_URL || "/ws";
      let ws;
      try {
        // JWT 放入子协议，与服务器校验逻辑对应
        ws = new WebSocket(url, [token]);
      } catch {
        scheduleReconnect();
        return;
      }
      wsRef.current = ws;

      ws.onopen = () => {
        retry = 0;
        setStatus("open");
      };
      ws.onmessage = (ev) => {
        try {
          const msg = JSON.parse(ev.data);
          if (!msg || typeof msg.mac !== "string") return;
          const cur = { ...(devicesRef.current[msg.mac] || {}) };
          if (msg.type === "sensors") cur.sensors = msg.data;
          else cur.status = msg.data;
          cur.ts = Date.now();
          devicesRef.current[msg.mac] = cur;
          setDevices({ ...devicesRef.current });
        } catch {
          // 忽略无法解析的消息
        }
      };
      ws.onclose = () => {
        if (disposed) return;
        setStatus("closed");
        scheduleReconnect();
      };
      ws.onerror = () => {
        try {
          ws.close();
        } catch {
          // noop
        }
      };
    };

    const scheduleReconnect = () => {
      if (disposed) return;
      retry += 1;
      timer = setTimeout(connect, Math.min(1000 * 2 ** retry, 15000));
    };

    connect();
    return () => {
      disposed = true;
      clearTimeout(timer);
      try {
        wsRef.current?.close();
      } catch {
        // noop
      }
    };
  }, [token]);

  return (
    <DeviceDataContext.Provider value={{ status, devices }}>
      {children}
    </DeviceDataContext.Provider>
  );
}

export function useDeviceData() {
  return useContext(DeviceDataContext);
}
