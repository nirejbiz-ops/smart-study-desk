export type GlassOptions = Record<string, string | number | boolean>
export type GlassHandle = { update(options: GlassOptions): void; destroy(): void }
export function createGlass(target: HTMLElement, options?: GlassOptions): GlassHandle
export function createSpring(initial: number, onUpdate: (value: number, velocity: number) => void, options?: { stiffness?: number; damping?: number; mass?: number }): { set(value: number, options?: { immediate?: boolean }): void; destroy?(): void }
