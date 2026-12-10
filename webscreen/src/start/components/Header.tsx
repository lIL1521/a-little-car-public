import { useEffect, useState } from 'react'
import { useNavigate } from 'react-router-dom'
import { AUTH_CHANGED_EVENT, getToken } from '../../auth'
import './Header.css'

export default function Header() {
  const navigate = useNavigate()
  const [loggedIn, setLoggedIn] = useState(() => Boolean(getToken()))

  // 监听登录态变化：已登录时按钮变为「控制台」，点击进入面板
  useEffect(() => {
    const update = () => setLoggedIn(Boolean(getToken()))
    window.addEventListener(AUTH_CHANGED_EVENT, update)
    return () => window.removeEventListener(AUTH_CHANGED_EVENT, update)
  }, [])

  const handleClick = () => navigate(loggedIn ? '/panel' : '/login')

  return (
    <header className="header-container">
      <div className="header-content">
        <div className="header-logo">
          <h1 className="logo-text">a-little-car</h1>
        </div>
        <nav className="header-nav">
          <button className="nav-button contact-special" onClick={handleClick}>
            <span className="nav-text">{loggedIn ? '控制台' : '登录'}</span>
            <div className="contact-flow-light" />
          </button>
        </nav>
      </div>
    </header>
  )
}
