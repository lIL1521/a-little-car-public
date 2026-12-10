import { StrictMode, useEffect, type ReactNode } from 'react'
import { createRoot } from 'react-dom/client'
import { BrowserRouter, Routes, Route, Navigate, useLocation } from 'react-router-dom'
import './index.css'
import StartPage from './start/StartPage.tsx'
import LoginPage from './login/LoginPage.tsx'
import PanelApp from './panel/App.jsx'
import { Dashboard } from './panel/scenes/index.js'
import { getToken } from './auth'

// 路由守卫：未登录（无 token）访问 /panel 时回退到 /login
function RequireAuth({ children }: { children: ReactNode }) {
  const location = useLocation()
  if (!getToken()) {
    return <Navigate to="/login" replace state={{ from: location }} />
  }
  return <>{children}</>
}

// Start/Login 为全屏太空主题：隐藏滚动与默认光标（TechCursor 自绘）；
// panel 为后台页：需要正常滚动与可见光标。按路由给 body 切换类。
function BodyClassSync() {
  const { pathname } = useLocation()
  useEffect(() => {
    const spaceMode = pathname === '/' || pathname === '/login'
    document.body.classList.toggle('space-mode', spaceMode)
    return () => document.body.classList.remove('space-mode')
  }, [pathname])
  return null
}

createRoot(document.getElementById('root')!).render(
  <StrictMode>
    <BrowserRouter>
      <BodyClassSync />
      <Routes>
        <Route path="/" element={<StartPage />} />
        <Route path="/login" element={<LoginPage />} />
        <Route
          path="/panel"
          element={
            <RequireAuth>
              <div className="panel-root"><PanelApp /></div>
            </RequireAuth>
          }
        >
          <Route index element={<Dashboard />} />
        </Route>
      </Routes>
    </BrowserRouter>
  </StrictMode>,
)
