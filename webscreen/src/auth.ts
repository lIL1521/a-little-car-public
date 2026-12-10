// 登录凭证（JWT）读写与变更通知
// 约定：登录成功写入 token，退出登录清除；
// 各界面通过监听 AUTH_CHANGED_EVENT 感知登录状态变化（同标签页内生效）。
const TOKEN_KEY = 'car_token'

export const AUTH_CHANGED_EVENT = 'auth-changed'

export function getToken(): string | null {
  return localStorage.getItem(TOKEN_KEY)
}

export function setToken(token: string) {
  localStorage.setItem(TOKEN_KEY, token)
  window.dispatchEvent(new Event(AUTH_CHANGED_EVENT))
}

export function clearToken() {
  localStorage.removeItem(TOKEN_KEY)
  window.dispatchEvent(new Event(AUTH_CHANGED_EVENT))
}
