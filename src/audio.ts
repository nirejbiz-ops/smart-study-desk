export class BrownNoise {
  private context?: AudioContext
  private gain?: GainNode
  private source?: AudioNode
  private initialization?: Promise<void>
  private active = false
  private muted = false
  private volume = 0.36

  get isActive() { return this.active }
  get isMuted() { return this.muted }
  setVolume(value: number) { this.volume = value; this.applyGain() }
  setMuted(value: boolean) { this.muted = value; this.applyGain() }

  private applyGain(fade = 0.18) {
    if (!this.context || !this.gain) return
    const now = this.context.currentTime
    this.gain.gain.cancelScheduledValues(now)
    this.gain.gain.setTargetAtTime(this.active && !this.muted ? this.volume * 0.44 : 0, now, Math.max(0.008, fade / 4))
  }

  private async initialize() {
    if (this.source) return
    if (this.initialization) return this.initialization
    this.initialization = this.createSource()
    try { await this.initialization } finally { this.initialization = undefined }
  }

  private async createSource() {
    if (this.source) return
    const context = this.context || new AudioContext({ latencyHint: 'playback' })
    const gain = this.gain || context.createGain()
    gain.gain.value = 0
    const highpass = context.createBiquadFilter()
    highpass.type = 'highpass'
    highpass.frequency.value = 18
    highpass.Q.value = 0.5
    const lowpass = context.createBiquadFilter()
    lowpass.type = 'lowpass'
    lowpass.frequency.value = 6500
    highpass.connect(lowpass).connect(gain).connect(context.destination)
    this.context = context
    this.gain = gain
    await context.resume()
    try {
      await context.audioWorklet.addModule('/brown-noise-processor.js')
      const node = new AudioWorkletNode(context, 'brown-noise', { outputChannelCount: [2] })
      node.connect(highpass)
      this.source = node
    } catch {
      // Older browsers: continuous synthesis on the main thread, without a loop seam.
      const node = context.createScriptProcessor(2048, 0, 2)
      const state = [0, 0]
      node.onaudioprocess = event => {
        for (let c = 0; c < 2; c++) {
          const data = event.outputBuffer.getChannelData(c)
          let last = state[c]
          for (let i = 0; i < data.length; i++) {
            last = (last + (Math.random() * 2 - 1) * 0.018) * 0.9995
            data[i] = last * 2.2
          }
          state[c] = last
        }
      }
      node.connect(highpass)
      this.source = node
    }
  }

  async play(fade = 0.24) {
    await this.initialize()
    await this.context!.resume()
    this.active = true
    this.applyGain(fade)
  }
  pause(fade = 0.3) { this.active = false; this.applyGain(fade) }
  async dispose() { this.source?.disconnect(); await this.context?.close() }
}
