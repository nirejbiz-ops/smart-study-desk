import { useEffect, useRef } from 'react'
import { createGlass, createSpring } from './lib/liquid-glass.js'

type Variant = 'panel' | 'button' | 'pill' | 'nav' | 'dial' | 'stopwatch' | 'field' | 'switch' | 'slider'

const optics = {
  panel: { radius: 30, refraction: 24, bezel: .32, curvature: 4, chroma: .1, specular: .52, blur: 2 },
  pill: { radius: 100, refraction: 5, bezel: .35, curvature: 4, chroma: .12, specular: .65, blur: 0 },
  nav: { radius: 30, refraction: 18, bezel: 1, curvature: 2.5, chroma: .18, specular: .82, blur: .5 },
  dial: { radius: 125, refraction: 21, bezel: .58, curvature: 4, chroma: .14, specular: .62, blur: .5 },
  stopwatch: { radius: 22, refraction: 16, bezel: .48, curvature: 4, chroma: .1, specular: .58, blur: 1 },
  field: { radius: 11, refraction: 7, bezel: .45, curvature: 3, chroma: .08, specular: .6, blur: 0 },
  switch: { radius: 30, refraction: 8, bezel: .9, curvature: 3, chroma: .15, specular: .7, blur: 0 },
  slider: { radius: 30, refraction: 6, bezel: .9, curvature: 3, chroma: .12, specular: .7, blur: 0 }
} as const

/** Decorative optical layer. Native controls and text remain above it and accessible. */
export function LiquidGlass({ variant = 'panel' }: { variant?: Variant }) {
  const ref = useRef<HTMLSpanElement>(null)
  useEffect(() => {
    const layer = ref.current
    const host = layer?.parentElement
    if (!layer || !host) return
    const reduced = matchMedia('(prefers-reduced-motion: reduce)').matches
    const button = variant === 'button'
    const glass = createGlass(layer, button ? {
      clip: true, x: 12, y: 12, width: host.clientWidth, height: host.clientHeight,
      radius: Math.min(host.clientHeight / 2, 35), refraction: 14, bezel: .8,
      curvature: 3, chroma: .13, specular: .7, specularWidth: 1.5
    } : { fit: true, ...optics[variant] })
    if (!button) return () => glass.destroy()

    let press = 0
    const render = () => {
      const w = host.clientWidth, h = host.clientHeight
      glass.update({ x: 12 - 5 * press, y: 12 + 2 * press,
        width: w + 10 * press, height: h - 4 * press,
        radius: Math.min(h / 2, 35) + press * 2 })
      host.style.setProperty('--liquid-press', press.toFixed(3))
    }
    const spring = createSpring(0, value => { press = value; render() }, { stiffness: 600, damping: 38 })
    const down = () => spring.set(1, { immediate: reduced })
    const up = () => spring.set(0, { immediate: reduced })
    host.addEventListener('pointerdown', down)
    for (const event of ['pointerup', 'pointercancel', 'pointerleave']) host.addEventListener(event, up)
    const observer = new ResizeObserver(render)
    observer.observe(host)
    render()
    return () => {
      host.removeEventListener('pointerdown', down)
      for (const event of ['pointerup', 'pointercancel', 'pointerleave']) host.removeEventListener(event, up)
      observer.disconnect()
      spring.destroy?.()
      glass.destroy()
    }
  }, [variant])
  return <span ref={ref} aria-hidden="true" className={`liquid-layer liquid-layer-${variant}`} />
}
