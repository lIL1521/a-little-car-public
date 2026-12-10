import { defineConfig, loadEnv } from 'vite'
import react from '@vitejs/plugin-react'

// https://vite.dev/config/
export default defineConfig(({ mode }) => {
  const env = loadEnv(mode, process.cwd(), '')
  // 本地联调时把 /api 与 /ws 代理到后端（后端默认 127.0.0.1:8080）
  const target = env.VITE_DEV_PROXY_TARGET || 'http://127.0.0.1:8080'
  return {
    plugins: [react()],
    resolve: {
      alias: {
        // rolldown-vite 预打包对 @mui/icons-material 的 "use client" CJS 深导入互操作有缺陷
        // （default 导出变成命名空间对象 → "Element type is invalid"），
        // 直接指向 esm 构建，深导入/裸导入均解析为纯 ESM，绕开该缺陷。
        '@mui/icons-material': '@mui/icons-material/esm',
      },
    },
    server: {
      proxy: {
        '/api': { target, changeOrigin: true },
        '/ws': { target, ws: true, changeOrigin: true },
      },
    },
  }
})
