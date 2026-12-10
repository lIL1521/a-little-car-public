import { useEffect, useRef } from 'react'
import './TechCursor.css'

export default function TechCursor() {
  const outerRef = useRef<HTMLDivElement>(null)
  const trailRef = useRef<HTMLDivElement>(null)
  const dotRef = useRef<HTMLDivElement>(null)

  useEffect(() => {
    const outer = outerRef.current
    const trail = trailRef.current
    const dot = dotRef.current
    if (!outer || !trail || !dot) return

    let mouseX = 0
    let mouseY = 0
    let cursorX = 0
    let cursorY = 0
    let trailX = 0
    let trailY = 0
    let animationId = 0

    const handleMouseMove = (e: MouseEvent) => {
      mouseX = e.clientX
      mouseY = e.clientY

      // 全屏始终显示自定义光标（替换默认光标）
      outer.style.opacity = '1'
      trail.style.opacity = '1'
      dot.style.opacity = '1'

      // Check hover state
      const target = e.target as HTMLElement | null
      const isHovering =
        target?.closest('.nav-button') ||
        target?.closest('.social-button') ||
        target?.closest('.logo-text')

      if (isHovering) {
        outer.style.width = '80px'
        outer.style.height = '80px'
        trail.style.width = '50px'
        trail.style.height = '50px'
        dot.style.width = '12px'
        dot.style.height = '12px'
      } else {
        outer.style.width = '60px'
        outer.style.height = '60px'
        trail.style.width = '40px'
        trail.style.height = '40px'
        dot.style.width = '8px'
        dot.style.height = '8px'
      }
    }

    const animateCursor = () => {
      cursorX += (mouseX - cursorX) * 0.15
      cursorY += (mouseY - cursorY) * 0.15

      trailX += (cursorX - trailX) * 0.1
      trailY += (cursorY - trailY) * 0.1

      outer.style.left = `${cursorX}px`
      outer.style.top = `${cursorY}px`

      trail.style.left = `${trailX}px`
      trail.style.top = `${trailY}px`

      dot.style.left = `${mouseX}px`
      dot.style.top = `${mouseY}px`

      animationId = requestAnimationFrame(animateCursor)
    }

    const handleMouseLeave = () => {
      outer.style.opacity = '0'
      trail.style.opacity = '0'
      dot.style.opacity = '0'
    }

    const handleMouseEnter = () => {
      outer.style.opacity = '1'
      trail.style.opacity = '1'
      dot.style.opacity = '1'
    }

    window.addEventListener('mousemove', handleMouseMove)
    window.addEventListener('mouseleave', handleMouseLeave)
    window.addEventListener('mouseenter', handleMouseEnter)

    animationId = requestAnimationFrame(animateCursor)

    return () => {
      cancelAnimationFrame(animationId)
      window.removeEventListener('mousemove', handleMouseMove)
      window.removeEventListener('mouseleave', handleMouseLeave)
      window.removeEventListener('mouseenter', handleMouseEnter)
    }
  }, [])

  return (
    <div className="tech-cursor-container">
      <div className="cursor-outer" ref={outerRef} />
      <div className="cursor-trail" ref={trailRef} />
      <div className="cursor-dot" ref={dotRef} />
    </div>
  )
}
