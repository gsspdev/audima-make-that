// Worker side of the browser tracker: MediaPipe hand detection and the link to the plug-in.
// A classic worker on purpose: MediaPipe's loader needs importScripts.

const PALM = [0, 5, 9, 13, 17]; // wrist + knuckles: steadier than a fingertip
let landmarker = null;
let socket = null;
let socketUrl = '';
let reader = null;
let demoTimer = 0;
let demoOn = false;
let lastPreview = 0;

const clamp01 = (v) => Math.max(0, Math.min(1, v));

function connect() {
  socket = new WebSocket(socketUrl);
  socket.onopen = () => postMessage({ type: 'link', open: true });
  socket.onmessage = (e) => {
    try {
      postMessage({ type: 'state', state: JSON.parse(e.data) });
    } catch { /* not for us */ }
  };
  socket.onclose = () => {
    postMessage({ type: 'link', open: false });
    setTimeout(connect, 1000);
  };
}

/** points: [{x, h, landmarks}] in mirrored coordinates. Wire format: "h x1 h1 x2 h2". */
function publish(points) {
  if (socket?.readyState === WebSocket.OPEN) {
    socket.send(`h${points.map((p) => ` ${p.x.toFixed(4)} ${p.h.toFixed(4)}`).join('')}`);
  }
  const now = performance.now();
  if (now - lastPreview > 30) {
    lastPreview = now;
    postMessage({ type: 'hands', hands: points });
  }
}

function detect(image) {
  if (!landmarker || demoOn) return; // the demo hand takes over while it runs
  const { landmarks } = landmarker.detectForVideo(image, performance.now());
  publish(landmarks.map((lm) => {
    let x = 0;
    let y = 0;
    for (const i of PALM) {
      x += lm[i].x;
      y += lm[i].y;
    }
    return {
      x: clamp01(1 - x / PALM.length),
      h: clamp01(1 - y / PALM.length),
      landmarks: lm.map((p) => [1 - p.x, p.y]),
    };
  }));
}

async function readStream(readable) {
  reader = readable.getReader();
  const mine = reader;
  for (;;) {
    const { value: frame, done } = await mine.read();
    if (done || reader !== mine) {
      frame?.close();
      return;
    }
    try {
      detect(frame);
    } finally {
      frame.close();
    }
  }
}

/** A hand that drops in, glides across the regions and lifts out: tests the link without a camera. */
function demoStep() {
  const t = (performance.now() / 1000) % 6;
  if (t > 5) return publish([]);
  const x = 0.08 + 0.84 * (t / 5);
  const h = t < 0.4 ? 0.95 - t * 1.2 : t > 4.6 ? 0.45 + (t - 4.6) * 1.3 : 0.45 + 0.15 * Math.sin(t * 3);
  publish([{ x, h, landmarks: null }]);
}

async function init(base) {
  try {
    const { FilesetResolver, HandLandmarker } = await import(`${base}vendor/vision_bundle.mjs`);
    const fileset = await FilesetResolver.forVisionTasks(`${base}vendor/wasm`);
    const options = (delegate) => ({
      baseOptions: { modelAssetPath: `${base}vendor/hand_landmarker.task`, delegate },
      runningMode: 'VIDEO',
      numHands: 2,
      minHandDetectionConfidence: 0.6,
      minHandPresenceConfidence: 0.6,
      minTrackingConfidence: 0.5,
    });
    let delegate = 'GPU';
    try {
      landmarker = await HandLandmarker.createFromOptions(fileset, options('GPU'));
    } catch {
      delegate = 'CPU';
      landmarker = await HandLandmarker.createFromOptions(fileset, options('CPU'));
    }
    postMessage({ type: 'model', ok: true, delegate });
  } catch (err) {
    postMessage({ type: 'model', ok: false, error: String(err) });
  }
}

onmessage = ({ data }) => {
  if (data.type === 'init') {
    socketUrl = data.ws;
    connect();
    setInterval(() => socket?.readyState === WebSocket.OPEN && socket.send('?'), 150);
    init(data.base);
  } else if (data.type === 'stream') {
    readStream(data.readable);
  } else if (data.type === 'frame') {
    try {
      detect(data.bitmap);
    } finally {
      data.bitmap.close();
    }
  } else if (data.type === 'stop') {
    reader?.cancel().catch(() => {});
    reader = null;
    publish([]);
  } else if (data.type === 'demo') {
    clearInterval(demoTimer);
    demoOn = data.on;
    if (demoOn) demoTimer = setInterval(demoStep, 16);
    else publish([]);
  }
};
