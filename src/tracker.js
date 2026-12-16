// Webcam + MediaPipe Hand Landmarker. Everything is loaded from ./vendor, so
// no video or data leaves the machine and the app works offline.

const BASE = new URL('../vendor/mediapipe/', import.meta.url).href;
const PALM = [0, 5, 9, 13, 17]; // wrist + knuckles: steadier than a fingertip

export class Tracker {
  constructor(video) {
    this.video = video;
    this.landmarker = null;
    this.running = false;
    this.lastVideoTime = -1;
    this.points = [];
  }

  async load() {
    const { FilesetResolver, HandLandmarker } = await import(`${BASE}vision_bundle.mjs`);
    const fileset = await FilesetResolver.forVisionTasks(`${BASE}wasm`);
    const options = (delegate) => ({
      baseOptions: { modelAssetPath: `${BASE}hand_landmarker.task`, delegate },
      runningMode: 'VIDEO',
      numHands: 2,
      minHandDetectionConfidence: 0.6,
      minHandPresenceConfidence: 0.6,
      minTrackingConfidence: 0.5,
    });
    try {
      this.landmarker = await HandLandmarker.createFromOptions(fileset, options('GPU'));
      this.delegate = 'GPU';
    } catch {
      this.landmarker = await HandLandmarker.createFromOptions(fileset, options('CPU'));
      this.delegate = 'CPU';
    }
  }

  async startCamera() {
    const stream = await navigator.mediaDevices.getUserMedia({
      audio: false,
      video: { width: { ideal: 1280 }, height: { ideal: 720 }, frameRate: { ideal: 60 }, facingMode: 'user' },
    });
    this.video.srcObject = stream;
    await this.video.play();
    this.running = true;
  }

  stopCamera() {
    this.video.srcObject?.getTracks().forEach((t) => t.stop());
    this.video.srcObject = null;
    this.running = false;
    this.points = [];
  }

  /**
   * Hand points for this animation frame, mirrored so that moving your hand
   * to your right moves the point to the right: [{x, h, extra: landmarks}].
   */
  detect(now) {
    if (!this.running || !this.landmarker || this.video.readyState < 2) return [];
    if (this.video.currentTime === this.lastVideoTime) return this.points;
    this.lastVideoTime = this.video.currentTime;
    const { landmarks } = this.landmarker.detectForVideo(this.video, now);
    this.points = landmarks.map((lm) => {
      let x = 0;
      let y = 0;
      for (const i of PALM) {
        x += lm[i].x;
        y += lm[i].y;
      }
      return {
        x: Math.max(0, Math.min(1, 1 - x / PALM.length)),
        h: Math.max(0, Math.min(1, 1 - y / PALM.length)),
        extra: lm.map((p) => [1 - p.x, p.y]),
      };
    });
    return this.points;
  }
}
