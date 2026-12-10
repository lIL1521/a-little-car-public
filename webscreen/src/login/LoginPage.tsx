import { useState, type FormEvent, type MouseEvent } from 'react'
import { Link, Navigate, useNavigate } from 'react-router-dom'
import './LoginPage.css'
import ParticleBackground from './components/ParticleBackground'
import { getToken, setToken } from '../auth'

// 后端地址前缀：相对路径走 Vite dev 代理；联调其他环境时可在 .env 改完整地址
const API_BASE = import.meta.env.VITE_API_BASE_URL || '/api'

function LoginPage() {
  const [exiting, setExiting] = useState(false)
  const [username, setUsername] = useState('')
  const [password, setPassword] = useState('')
  const [error, setError] = useState('')
  const [loading, setLoading] = useState(false)
  const navigate = useNavigate()

  // 已登录（存在 token）：渲染前直接跳转面板，避免登录页动画闪现
  if (getToken()) return <Navigate to="/panel" replace />

  const handleBack = (e: MouseEvent<HTMLAnchorElement>) => {
    e.preventDefault()
    if (exiting) return
    setExiting(true)
    setTimeout(() => navigate('/'), 700)
  }

  // 对接 POST /api/login：成功保存 JWT 并跳转 panel；失败展示后端 error 信息
  const handleSubmit = async (e: FormEvent) => {
    e.preventDefault()
    if (loading) return
    setError('')
    setLoading(true)
    try {
      const res = await fetch(`${API_BASE}/login`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ username, password }),
      })
      const data = await res.json().catch(() => ({}))
      if (!res.ok) {
        setError(data?.error || '登录失败，请检查用户名和密码')
        return
      }
      if (data?.token) setToken(data.token)
      navigate('/panel')
    } catch {
      setError('无法连接服务器，请确认后端已启动')
    } finally {
      setLoading(false)
    }
  }

  return (
    <div className={`login-page ${exiting ? 'is-exiting' : ''}`}>
      <ParticleBackground />
      <header className="login-top">
        <Link to="/" className="back-entry" onClick={handleBack}>
          ‹ 返回首页
        </Link>
      </header>

      <main className="doors">
        <section className="door door-form">
          <form className="login-form" onSubmit={handleSubmit}>
            <h2>控制面板登录</h2>
            <label>
              <span>用户名</span>
              <input
                type="text"
                autoComplete="username"
                value={username}
                onChange={e => setUsername(e.target.value)}
                required
              />
            </label>
            <label>
              <span>密码</span>
              <input
                type="password"
                autoComplete="current-password"
                value={password}
                onChange={e => setPassword(e.target.value)}
                required
              />
            </label>
            {error && <p className="login-error">{error}</p>}
            <button type="submit" className="submit" disabled={loading}>
              {loading ? '登录中…' : '登 录'}
            </button>
          </form>
        </section>
      </main>

      <footer className="login-footer">
        <p>powered by me</p>
      </footer>
    </div>
  )
}

export default LoginPage
