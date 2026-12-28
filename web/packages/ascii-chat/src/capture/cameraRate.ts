export interface CameraRate {
  label: string;
  advertisedMaximum?: number | undefined;
  configured?: number | undefined;
  observed?: number | undefined;
  limit?: number | undefined;
}

/** Snap only close measurements; 33 FPS must not be misidentified as 30. */
export function normalizeCameraFps(rate: number): number {
  const rates = [15, 20, 24, 25, 30, 33, 48, 50, 60, 72, 75, 90, 100, 120, 144];
  const nearest = rates.reduce((best, value) => Math.abs(value - rate) < Math.abs(best - rate) ? value : best);
  return Math.abs(nearest - rate) <= Math.max(0.5, nearest * 0.01)
    ? nearest
    : Math.max(1, Math.round(rate));
}

/** Estimate source cadence before any render/upload cap; ignore stalls and duplicates. */
export class CameraCadence {
  private timestamps: number[] = [];
  private lastArrival = 0;
  private nextReport = 0;
  private candidate = 0;
  private confirmations = 0;
  private published: number | null = null;
  sample(timestamp: number, arrival: number): number | null {
    if (!Number.isFinite(timestamp) || !Number.isFinite(arrival)) return null;
    const previous = this.timestamps.at(-1);
    if (previous !== undefined && timestamp === previous) return null;
    if (
      previous !== undefined
      && (timestamp < previous || arrival - this.lastArrival > 250)
    ) {
      this.timestamps = [];
      this.confirmations = 0;
    }
    this.lastArrival = arrival;
    this.timestamps.push(timestamp);
    while (this.timestamps.length > 1 && timestamp - this.timestamps[0]! > 3000) {
      this.timestamps.shift();
    }
    if (timestamp - this.timestamps[0]! < 2000 || arrival < this.nextReport) {
      return null;
    }
    this.nextReport = arrival + 250;
    const intervals = this.timestamps
      .slice(1)
      .map((time, index) => time - this.timestamps[index]!)
      .sort((a, b) => a - b);
    const median = intervals[intervals.length >> 1]!;
    if (
      median <= 0
      || intervals[Math.floor(intervals.length * 0.75)]!
          - intervals[Math.floor(intervals.length * 0.25)]!
        > median * 0.5
    ) {
      return null;
    }
    // USB cameras can alternate between short and long frame intervals. The
    // median describes one interval, while elapsed media time measures FPS.
    const elapsed = timestamp - this.timestamps[0]!;
    const rawRate = ((this.timestamps.length - 1) * 1000) / elapsed;
    const rate = normalizeCameraFps(rawRate);
    // Avoid +/-1 FPS oscillation from minor USB clock jitter around rounding
    // boundaries once a cadence is established.
    if (
      this.published !== null
      && Math.abs(rate - this.published) === 1
      && Math.abs(rawRate - this.published) <= 0.75
    ) {
      this.candidate = this.published;
      this.confirmations = 0;
      return this.published;
    }
    if (rate !== this.candidate) {
      this.candidate = rate;
      this.confirmations = 0;
    }
    if (++this.confirmations >= 3) {
      this.published = rate;
      return rate;
    }
    return null;
  }
}

let active: MediaStreamTrack | null = null;
let cadence = new CameraCadence();
let snapshot: CameraRate = { label: "" };
const listeners = new Set<() => void>();
const videoFrameCounts = new WeakMap<HTMLVideoElement, number>();
const publish = (value: CameraRate) => {
  snapshot = value;
  for (const listener of listeners) listener();
};
export const cameraRateStore = {
  snapshot: () => snapshot,
  activeTrack: () => (active?.readyState === "live" ? active : null),
  subscribe: (listener: () => void) => {
    listeners.add(listener);
    return () => {
      listeners.delete(listener);
    };
  },
};

export function reportCameraTrack(track: MediaStreamTrack): void {
  if (track === active) return;
  active = track;
  cadence = new CameraCadence();
  const advertisedMaximum = track.getCapabilities?.().frameRate?.max;
  const configured = track.getSettings?.().frameRate;
  publish({
    label: track.label,
    advertisedMaximum,
    configured,
    limit: Math.min(
      144,
      normalizeCameraFps(configured || advertisedMaximum || 60),
    ),
  });
}

export function reportCameraFrame(timestampMilliseconds: number): void {
  const observed = cadence.sample(timestampMilliseconds, performance.now());
  if (observed === null) return;
  const configured = active?.getSettings?.().frameRate ?? snapshot.configured;
  // The source is measured before any render/upload limit, so a lower user
  // choice cannot hide camera recovery. Keep the C FPS option in the same range.
  const limit = Math.min(
    144,
    observed,
    normalizeCameraFps(configured || snapshot.advertisedMaximum || observed),
    normalizeCameraFps(snapshot.advertisedMaximum || observed),
  );
  if (
    snapshot.observed === observed
    && snapshot.limit === limit
    && snapshot.configured === configured
  ) {
    return;
  }
  publish({ ...snapshot, configured, observed, limit });
}

/** Keep acquisition independent of a lower rendering limit so recovery stays observable. */
export function cameraAcquisitionFps(track?: MediaStreamTrack): number {
  return track?.getCapabilities?.().frameRate?.max || 60;
}

/** At Max the camera already supplies the pacing; do not resample its jitter. */
export function cameraNeedsFrameLimit(targetFps: number): boolean {
  const maximum = snapshot.limit ?? snapshot.advertisedMaximum;
  return maximum === undefined || targetFps + 0.01 < Math.round(maximum);
}

export function reportCameraVideoFrame(video: HTMLVideoElement): void {
  const frames = video.getVideoPlaybackQuality?.().totalVideoFrames;
  // currentTime can advance without a fresh camera frame. Without a decoded
  // frame counter, leave observed cadence unknown instead of inventing a limit.
  if (frames === undefined || frames === videoFrameCounts.get(video)) return;
  videoFrameCounts.set(video, frames);
  reportCameraFrame(performance.now());
}

export async function preferCameraMaximum(
  track?: MediaStreamTrack,
): Promise<void> {
  const maximum = track?.getCapabilities?.().frameRate?.max;
  if (
    !track
    || !maximum
    || !track.applyConstraints
    || (track.getSettings?.().frameRate ?? 0) + 1 >= maximum
  ) {
    return;
  }
  try {
    await track.applyConstraints({
      ...track.getConstraints?.(),
      frameRate: { ideal: maximum },
    });
  } catch (error) {
    console.warn(
      "[Camera] Unable to negotiate the highest capture rate; keeping the current camera mode",
      error,
    );
  }
}
