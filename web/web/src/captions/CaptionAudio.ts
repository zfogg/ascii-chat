const outputRate = 16_000;
export const captionFrame = outputRate / 50;
export const captionBacklogSeconds = 2;
export const captionBatch = outputRate * captionBacklogSeconds + captionFrame;

/** Keeps fractional input-frame time across calls when resampling, including 44.1 kHz media. */
export class CaptionAudio {
  private weighted = 0;
  private remaining = 0;
  private rate = 0;
  private frame = new Float32Array(captionFrame);
  private filled = 0;

  reset(rate = 0) {
    this.rate = rate;
    this.remaining = rate;
    this.weighted = 0;
    this.filled = 0;
  }

  push(samples: Float32Array, channels: number, rate: number, emit: (pcm: Float32Array) => void) {
    if (
      !Number.isInteger(channels) || channels < 1 || samples.length % channels !== 0
      || !Number.isInteger(rate) || rate < 8_000 || rate > 192_000
    ) return;
    if (rate !== this.rate) this.reset(rate);
    for (let i = 0; i < samples.length; i += channels) {
      let mono = 0;
      for (let channel = 0; channel < channels; ++channel) {
        const value = samples[i + channel] ?? 0;
        mono += Number.isFinite(value) ? value : 0;
      }
      mono /= channels;
      let ticks = outputRate;
      while (ticks >= this.remaining) {
        this.weighted += mono * this.remaining;
        this.frame[this.filled++] = this.weighted / rate;
        ticks -= this.remaining;
        this.remaining = rate;
        this.weighted = 0;
        if (this.filled === captionFrame) {
          emit(this.frame);
          this.filled = 0;
        }
      }
      this.weighted += mono * ticks;
      this.remaining -= ticks;
    }
  }

  finish(emit: (pcm: Float32Array) => void) {
    if (this.filled > 0) {
      this.frame.fill(0, this.filled);
      emit(this.frame);
      this.filled = 0;
    }
  }
}
