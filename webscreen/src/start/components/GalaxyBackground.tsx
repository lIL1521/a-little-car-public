import { useEffect, useRef } from 'react'
import * as THREE from 'three'
import './GalaxyBackground.css'

const parameters = {
  count: 140000,
  size: 55,
  radius: 5,
  branches: 10,
  spin: 1,
  randomness: 9.6,
  randomnessPower: 5,
  insideColor: '#ea7914',
  outsideColor: '#6c67aa',
  innerRadius: 0.12,
  ringFalloff: 0.1,
  constraintStrength: 0.25,
}

const vertexShader = `
  uniform float uSize;
  uniform float uTime;
  attribute float aScale;
  attribute vec3 aRandom;

  varying vec3 vColor;

  void main() {
    vec4 modelPosition = modelMatrix * vec4(position, 1.0);

    // Rotate
    float angle = atan(modelPosition.x, modelPosition.z);
    float distanceToCenter = length(modelPosition.xz);
    float offset = (1.0 / (distanceToCenter + 0.5)) * uTime * 0.2;
    angle += offset;

    modelPosition.x = cos(angle) * distanceToCenter;
    modelPosition.z = sin(angle) * distanceToCenter;

    vec4 viewPosition = viewMatrix * modelPosition;
    vec4 projectedPosition = projectionMatrix * viewPosition;
    gl_Position = projectedPosition;

    gl_PointSize = uSize * aScale;
    gl_PointSize *= (1.0 / -viewPosition.z);

    vColor = color;
  }
`

const fragmentShader = `
  varying vec3 vColor;
  uniform float uFade;

  void main() {
    // Diffuse point
    float strength = distance(gl_PointCoord, vec2(0.5));
    strength = 1.0 - strength;
    strength = pow(strength, 10.0);

    // Final color
    vec3 color = mix(vec3(0.0), vColor, strength);
    gl_FragColor = vec4(color * uFade, 1.0);
  }
`

function generateGalaxy(scene: THREE.Scene, renderer: THREE.WebGLRenderer) {
  const geometry = new THREE.BufferGeometry()
  const positions = new Float32Array(parameters.count * 3)
  const colors = new Float32Array(parameters.count * 3)
  const scales = new Float32Array(parameters.count)
  const randoms = new Float32Array(parameters.count * 3)

  const colorInside = new THREE.Color(parameters.insideColor)
  const colorOutside = new THREE.Color(parameters.outsideColor)

  for (let i = 0; i < parameters.count; i++) {
    const i3 = i * 3

    // Generate radius within ring area
    const minRadius = parameters.innerRadius * parameters.radius
    const maxRadius = parameters.radius
    const radius = minRadius + Math.random() * (maxRadius - minRadius)

    const spinAngle = radius * parameters.spin
    const branchAngle = (i % parameters.branches) / parameters.branches * Math.PI * 2

    // Calculate distance to ring center
    const ringCenter = (minRadius + maxRadius) * 0.5
    const ringWidth = maxRadius - minRadius
    const distanceToRingCenter = Math.abs(radius - ringCenter) / (ringWidth * 0.5)

    // Cap function for random constraint
    const ringConstraint =
      Math.pow(1.0 - distanceToRingCenter, parameters.ringFalloff) *
      parameters.constraintStrength
    const effectiveRandomness = parameters.randomness * ringConstraint

    const randomX =
      Math.pow(Math.random(), parameters.randomnessPower) * effectiveRandomness * radius * (Math.random() < 0.5 ? 1 : -1)
    const randomY =
      Math.pow(Math.random(), parameters.randomnessPower) * effectiveRandomness * radius * (Math.random() < 0.5 ? 1 : -1)
    const randomZ =
      Math.pow(Math.random(), parameters.randomnessPower) * effectiveRandomness * radius * (Math.random() < 0.5 ? 1 : -1)

    positions[i3] = Math.cos(branchAngle + spinAngle) * radius + randomX
    positions[i3 + 1] = randomY
    positions[i3 + 2] = Math.sin(branchAngle + spinAngle) * radius + randomZ

    // Color mixing
    const mixedColor = colorInside.clone()
    mixedColor.lerp(colorOutside, (radius - minRadius) / (maxRadius - minRadius))

    colors[i3] = mixedColor.r
    colors[i3 + 1] = mixedColor.g
    colors[i3 + 2] = mixedColor.b

    scales[i] = Math.random()

    randoms[i3] = Math.random()
    randoms[i3 + 1] = Math.random()
    randoms[i3 + 2] = Math.random()
  }

  geometry.setAttribute('position', new THREE.BufferAttribute(positions, 3))
  geometry.setAttribute('color', new THREE.BufferAttribute(colors, 3))
  geometry.setAttribute('aScale', new THREE.BufferAttribute(scales, 1))
  geometry.setAttribute('aRandom', new THREE.BufferAttribute(randoms, 3))

  const material = new THREE.ShaderMaterial({
    depthWrite: false,
    blending: THREE.AdditiveBlending,
    vertexColors: true,
    uniforms: {
      uSize: { value: parameters.size * renderer.getPixelRatio() },
      uTime: { value: 0 },
      uFade: { value: 0 },
    },
    vertexShader,
    fragmentShader,
  })

  const points = new THREE.Points(geometry, material)
  scene.add(points)
  return points
}

export default function GalaxyBackground() {
  const containerRef = useRef<HTMLDivElement>(null)

  useEffect(() => {
    const container = containerRef.current
    if (!container) return

    // ---- 生命周期句柄：WebGL 初始化在首帧绘制完成后异步执行，便于安全清理 ----
    let animationId = 0
    let renderer: THREE.WebGLRenderer | null = null
    let galaxy: THREE.Points<THREE.BufferGeometry, THREE.ShaderMaterial> | null = null
    let timer: THREE.Timer | null = null
    let onWindowResize: (() => void) | null = null
    let lastActivity = performance.now()
    let disposed = false
    const onActivity = () => {
      lastActivity = performance.now()
    }

    // ---- 推迟到首帧绘制完成后再初始化 WebGL：避免刷新时同步创建渲染器 / 生成 14 万粒子 / 编译着色器阻塞主线程造成首帧卡顿（配合 5s 缓亮无缝出现）----
    const initRaf = requestAnimationFrame(() => {
      requestAnimationFrame(() => {
        if (disposed) return

        // 画布尺寸以容器实际显示尺寸为准（与 Login ParticleBackground 约定一致）：
        // 避免 window 尺寸与容器不一致 → 缓冲区大于实际显示区域 →
        // Firefox 报 “Drawing to a destination rect smaller than the viewport rect” 并造成浪费性填充卡顿
        const canvasWidth = container.clientWidth
        const canvasHeight = container.clientHeight
        if (canvasWidth === 0 || canvasHeight === 0) return

        const scene = new THREE.Scene()
        const camera = new THREE.PerspectiveCamera(75, canvasWidth / canvasHeight, 0.1, 100)
        camera.position.x = 0
        camera.position.y = 3
        camera.position.z = 6
        camera.lookAt(0, 0, 0)

        const r = new THREE.WebGLRenderer({
          antialias: true,
          alpha: true,
          powerPreference: 'high-performance',
        })
        r.setSize(canvasWidth, canvasHeight)
        r.setPixelRatio(Math.min(window.devicePixelRatio, 2))
        container.appendChild(r.domElement)
        renderer = r

        const g = generateGalaxy(scene, r)
        galaxy = g
        const material = g.material as THREE.ShaderMaterial

        const t = new THREE.Timer()
        timer = t

        // ---- 闲置消散：15s 无操作 → 渐慢 → 60s 内消散；重新操作即回亮 ----
        const IDLE_THRESHOLD = 15 // 秒：无操作判定
        const SLOW_DURATION = 5 // 秒：渐慢过渡时长
        const FADE_DURATION = 60 // 秒：消散完成时长
        let idleSpeed = 1 // 运动速率因子（闲置后 1→0）
        let uFade = 0 // 粒子亮度因子（入场缓亮 0→1，闲置后 1→0）
        let fadeTarget = 1
        // 入场缓亮：返回主页后 5s 内从暗到全亮，避免突然全亮卡顿
        const INTRO_DURATION = 5 // 秒
        const introStart = performance.now() // 入场起始绝对时钟（帧率无关）

        window.addEventListener('mousemove', onActivity)
        window.addEventListener('pointerdown', onActivity)
        window.addEventListener('touchstart', onActivity)
        window.addEventListener('keydown', onActivity)
        window.addEventListener('wheel', onActivity)

        // ---- 自适应性能：运动速率与渲染分辨率随 FPS 动态调整 ----
        const reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)').matches
        const pixelRatioTiers = [Math.min(window.devicePixelRatio, 2), 1.5, 1]
        let qualityTier = 0
        let timeScale = reducedMotion ? 0.25 : 1
        let scaledTime = 0
        let fpsFrames = 0
        let fpsWindowStart = performance.now()

        const adapt = () => {
          const now = performance.now()
          const fps = (fpsFrames * 1000) / (now - fpsWindowStart)
          fpsFrames = 0
          fpsWindowStart = now

          // 帧率不足时放慢运动，帧率充足时恢复全速 → 运动速率自适应
          timeScale = reducedMotion ? 0.25 : Math.max(0.25, Math.min(1, fps / 60))

          // 持续卡顿时下调渲染分辨率，恢复后回升 → 渲染负载自适应
          if (fps < 40 && qualityTier < pixelRatioTiers.length - 1) {
            qualityTier++
          } else if (fps >= 55 && qualityTier > 0) {
            qualityTier--
          }
          r.setPixelRatio(pixelRatioTiers[qualityTier])
          material.uniforms.uSize.value = parameters.size * r.getPixelRatio()
        }

        const animate = () => {
          animationId = requestAnimationFrame(animate)

          t.update()
          const delta = t.getDelta()

          // 入场缓亮：按绝对时钟推进，5s 内从暗到全亮（帧率无关，低帧率同样 5s 完成）
          const introProgress = (performance.now() - introStart) / 1000 / INTRO_DURATION
          const introDone = introProgress >= 1
          if (!introDone) {
            uFade = introProgress
            material.uniforms.uFade.value = uFade
          }

          // 闲置状态推进：渐慢 → 消散
          const idleElapsed = (performance.now() - lastActivity) / 1000
          if (idleElapsed > IDLE_THRESHOLD) {
            idleSpeed = Math.max(0, 1 - (idleElapsed - IDLE_THRESHOLD) / SLOW_DURATION)
            fadeTarget = Math.max(0, 1 - (idleElapsed - IDLE_THRESHOLD) / FADE_DURATION)
          } else {
            idleSpeed = 1
            fadeTarget = 1
          }
          if (introDone) {
            // 消散严格按 60s 推进；重新活动时平滑回亮
            uFade = fadeTarget < uFade ? fadeTarget : uFade + (fadeTarget - uFade) * 0.05
            material.uniforms.uFade.value = uFade
          }

          scaledTime += delta * timeScale * idleSpeed
          fpsFrames++
          if (performance.now() - fpsWindowStart >= 1000) adapt()

          material.uniforms.uTime.value = scaledTime

          // Subtle camera movement
          camera.position.x = Math.sin(scaledTime * 0.1) * 0.5
          camera.position.z = 6 + Math.cos(scaledTime * 0.1) * 0.5
          camera.lookAt(0, 0, 0)

          r.render(scene, camera)
        }
        animate()

        const onResize = () => {
          const nw = container.clientWidth
          const nh = container.clientHeight
          if (nw === 0 || nh === 0) return
          camera.aspect = nw / nh
          camera.updateProjectionMatrix()
          r.setSize(nw, nh)
          material.uniforms.uSize.value = parameters.size * r.getPixelRatio()
        }
        onWindowResize = onResize
        window.addEventListener('resize', onResize)
      })
    })

    return () => {
      disposed = true
      cancelAnimationFrame(initRaf)
      cancelAnimationFrame(animationId)
      if (onWindowResize) window.removeEventListener('resize', onWindowResize)
      window.removeEventListener('mousemove', onActivity)
      window.removeEventListener('pointerdown', onActivity)
      window.removeEventListener('touchstart', onActivity)
      window.removeEventListener('keydown', onActivity)
      window.removeEventListener('wheel', onActivity)
      if (timer) timer.dispose()
      if (galaxy) {
        galaxy.geometry.dispose()
        galaxy.material.dispose()
      }
      if (renderer) {
        renderer.dispose()
        if (container.contains(renderer.domElement)) {
          container.removeChild(renderer.domElement)
        }
      }
    }
  }, [])

  return <div id="canvas-container" ref={containerRef} />
}
