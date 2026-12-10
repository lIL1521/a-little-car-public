import { useEffect, useRef } from 'react'
import * as THREE from 'three'
import './ParticleBackground.css'

// ---- 粒子网络背景（three.js：蓝色底 + 白色小三角形 + 连线网络 + 光标连线）----
const LINK_DISTANCE = 0.38 // 连线最大距离（世界单位，视图高度方向为 [-1, 1]）
const LINK_OPACITY = 0.3 // 连线最亮处不透明度（压低，避免干扰界面）
const GRAB_DISTANCE = 0.5 // 光标抓取距离
const GRAB_OPACITY = 0.8 // 光标连线最亮处不透明度
const TRIANGLE_SIZE = 0.014 // 三角形半径（世界单位，1 单位 ≈ 屏高的一半）
const SPEED = 0.18 // 粒子移动速度（世界单位/秒）
const BG_COLOR = '#00356b' // 连线渐隐到该色（与 .login-page 背景一致）

export default function ParticleBackground() {
  const containerRef = useRef<HTMLDivElement>(null)

  useEffect(() => {
    const container = containerRef.current
    if (!container) return

    let animationId = 0
    let renderer: THREE.WebGLRenderer | null = null
    let triMesh: THREE.Mesh | null = null
    let lines: THREE.LineSegments | null = null
    let onResize: (() => void) | null = null
    let onMouseMove: ((e: MouseEvent) => void) | null = null
    let onMouseLeave: (() => void) | null = null
    let disposed = false

    // ---- 推迟到首帧绘制完成后初始化 WebGL，避免阻塞首帧（沿用星系背景约定）----
    const initRaf = requestAnimationFrame(() => {
      requestAnimationFrame(() => {
        if (disposed || !container.isConnected) return
        const w = container.clientWidth
        const h = container.clientHeight
        if (w === 0 || h === 0) return

        const scene = new THREE.Scene()
        const aspect = w / h
        const camera = new THREE.OrthographicCamera(-aspect, aspect, 1, -1, -1, 1)

        const r = new THREE.WebGLRenderer({ antialias: true, alpha: true })
        r.setSize(w, h)
        r.setPixelRatio(Math.min(window.devicePixelRatio, 2))
        container.appendChild(r.domElement)
        renderer = r

        // 粒子数量按可视面积自适应（对应 particles.js 的 density 行为）
        const count = Math.min(200, Math.max(40, Math.round((w * h) / 16000)))

        // ---- 白色小三角形（每个粒子一个等边三角形，朝向随机）----
        const triPos = new Float32Array(count * 3 * 3)
        const triGeo = new THREE.BufferGeometry()
        triGeo.setAttribute('position', new THREE.BufferAttribute(triPos, 3))
        const triMat = new THREE.MeshBasicMaterial({
          color: '#ffffff',
          transparent: true,
          opacity: 0.85,
          depthWrite: false,
        })
        triMesh = new THREE.Mesh(triGeo, triMat)
        scene.add(triMesh)

        // ---- 连线（颜色从白渐隐到背景蓝，等效透明度衰减，无需自定义着色器）----
        const maxSegs = (count * (count - 1)) / 2 + count // 粒子两两连线 + 鼠标抓取
        const linePos = new Float32Array(maxSegs * 6)
        const lineCol = new Float32Array(maxSegs * 6)
        const lineGeo = new THREE.BufferGeometry()
        lineGeo.setAttribute('position', new THREE.BufferAttribute(linePos, 3))
        lineGeo.setAttribute('color', new THREE.BufferAttribute(lineCol, 3))
        const lineMat = new THREE.LineBasicMaterial({
          vertexColors: true,
          transparent: true,
          depthWrite: false,
        })
        lines = new THREE.LineSegments(lineGeo, lineMat)
        scene.add(lines)

        // ---- 粒子状态：归一化坐标 [0,1]² + 速度（归一化保证 resize 后仍铺满视图）----
        const particles = Array.from({ length: count }, () => {
          const angle = Math.random() * Math.PI * 2
          const speed = (0.5 + Math.random() * 0.5) * SPEED
          return {
            nx: Math.random(),
            ny: Math.random(),
            vx: Math.cos(angle) * speed,
            vy: Math.sin(angle) * speed,
            rot: Math.random() * Math.PI * 2, // 三角形随机朝向
          }
        })

        const white = new THREE.Color('#ffffff')
        const bg = new THREE.Color(BG_COLOR)
        const segColor = new THREE.Color()
        const worldX = (nx: number) => (nx - 0.5) * 2 * aspect
        const worldY = (ny: number) => (ny - 0.5) * 2

        // ---- 鼠标位置（归一化 [0,1]²，容器外为 null）----
        let mouse: { nx: number; ny: number } | null = null
        onMouseMove = (e: MouseEvent) => {
          const rect = container.getBoundingClientRect()
          const x = e.clientX - rect.left
          const y = e.clientY - rect.top
          // 屏幕 y 向下增大，而相机 worldY 向上为正，需反转（ny 顶部→1，与粒子坐标同约定）
          mouse =
            x >= 0 && x <= rect.width && y >= 0 && y <= rect.height
              ? { nx: x / rect.width, ny: 1 - y / rect.height }
              : null
        }
        onMouseLeave = () => {
          mouse = null
        }
        window.addEventListener('mousemove', onMouseMove)
        window.addEventListener('mouseleave', onMouseLeave)

        const renderFrame = () => {
          const wx = new Float32Array(count)
          const wy = new Float32Array(count)
          const R = TRIANGLE_SIZE
          for (let i = 0; i < count; i++) {
            const p = particles[i]
            wx[i] = worldX(p.nx)
            wy[i] = worldY(p.ny)
            // 等边三角形三顶点（绕粒子中心旋转 p.rot）
            const cosA = Math.cos(p.rot)
            const sinA = Math.sin(p.rot)
            const corners = [
              [0, R],
              [-0.866 * R, -0.5 * R],
              [0.866 * R, -0.5 * R],
            ]
            const base = i * 9
            for (let c = 0; c < 3; c++) {
              const cx = corners[c][0] * cosA - corners[c][1] * sinA
              const cy = corners[c][0] * sinA + corners[c][1] * cosA
              triPos[base + c * 3] = wx[i] + cx
              triPos[base + c * 3 + 1] = wy[i] + cy
              triPos[base + c * 3 + 2] = 0
            }
          }
          triGeo.attributes.position.needsUpdate = true

          let seg = 0
          const addSeg = (x1: number, y1: number, x2: number, y2: number, t: number, maxOpacity: number) => {
            // t ∈ (0,1] 衰减系数，乘 maxOpacity 控制亮度；越小越接近背景色（即越透明）
            const a = t * maxOpacity
            segColor.copy(white).lerp(bg, 1 - a)
            const o = seg * 6
            linePos[o] = x1
            linePos[o + 1] = y1
            linePos[o + 2] = 0
            linePos[o + 3] = x2
            linePos[o + 4] = y2
            linePos[o + 5] = 0
            lineCol[o] = segColor.r
            lineCol[o + 1] = segColor.g
            lineCol[o + 2] = segColor.b
            lineCol[o + 3] = segColor.r
            lineCol[o + 4] = segColor.g
            lineCol[o + 5] = segColor.b
            seg++
          }

          for (let i = 0; i < count; i++) {
            for (let j = i + 1; j < count; j++) {
              const dx = wx[i] - wx[j]
              const dy = wy[i] - wy[j]
              const d = Math.hypot(dx, dy)
              if (d < LINK_DISTANCE) addSeg(wx[i], wy[i], wx[j], wy[j], 1 - d / LINK_DISTANCE, LINK_OPACITY)
            }
          }

          // 鼠标抓取：与鼠标距离内的粒子连到光标
          if (mouse) {
            const mx = worldX(mouse.nx)
            const my = worldY(mouse.ny)
            for (let i = 0; i < count; i++) {
              const d = Math.hypot(wx[i] - mx, wy[i] - my)
              if (d < GRAB_DISTANCE) addSeg(wx[i], wy[i], mx, my, 1 - d / GRAB_DISTANCE, GRAB_OPACITY)
            }
          }

          lineGeo.setDrawRange(0, seg * 2)
          lineGeo.attributes.position.needsUpdate = true
          lineGeo.attributes.color.needsUpdate = true

          r.render(scene, camera)
        }

        let last = performance.now()
        const animate = () => {
          animationId = requestAnimationFrame(animate)
          const now = performance.now()
          const delta = Math.min((now - last) / 1000, 0.1)
          last = now
          for (const p of particles) {
            p.nx += p.vx * delta
            p.ny += p.vy * delta
            // 越界回卷（对应 particles.js 的 out 模式）
            if (p.nx > 1.05) p.nx = -0.05
            else if (p.nx < -0.05) p.nx = 1.05
            if (p.ny > 1.05) p.ny = -0.05
            else if (p.ny < -0.05) p.ny = 1.05
          }
          renderFrame()
        }

        renderFrame() // 先绘制静态一帧
        const reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)').matches
        if (!reducedMotion) animate()

        onResize = () => {
          const nw = container.clientWidth
          const nh = container.clientHeight
          if (nw === 0 || nh === 0) return
          camera.left = -nw / nh
          camera.right = nw / nh
          camera.updateProjectionMatrix()
          r.setSize(nw, nh)
        }
        window.addEventListener('resize', onResize)
      })
    })

    return () => {
      disposed = true
      cancelAnimationFrame(initRaf)
      cancelAnimationFrame(animationId)
      if (onMouseMove) window.removeEventListener('mousemove', onMouseMove)
      if (onMouseLeave) window.removeEventListener('mouseleave', onMouseLeave)
      if (onResize) window.removeEventListener('resize', onResize)
      if (triMesh) {
        triMesh.geometry.dispose()
        ;(triMesh.material as THREE.Material).dispose()
      }
      if (lines) {
        lines.geometry.dispose()
        ;(lines.material as THREE.Material).dispose()
      }
      if (renderer) {
        renderer.dispose()
        if (container.contains(renderer.domElement)) {
          container.removeChild(renderer.domElement)
        }
      }
    }
  }, [])

  return <div ref={containerRef} className="particle-bg" />
}
