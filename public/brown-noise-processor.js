class BrownNoiseProcessor extends AudioWorkletProcessor {
  constructor() {
    super()
    this.channels = [0, 0]
  }
  process(_inputs, outputs) {
    const output = outputs[0]
    for (let channel = 0; channel < output.length; channel++) {
      const data = output[channel]
      let last = this.channels[channel] || 0
      for (let i = 0; i < data.length; i++) {
        // Leaky integration yields a brown spectrum while keeping the signal bounded.
        last = (last + (Math.random() * 2 - 1) * 0.018) * 0.9995
        data[i] = last * 2.2
      }
      this.channels[channel] = last
    }
    return true
  }
}
registerProcessor('brown-noise', BrownNoiseProcessor)
