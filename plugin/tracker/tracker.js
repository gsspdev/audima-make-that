// Page side of the browser tracker. The camera frames are handed to a worker, which runs
// MediaPipe and talks to the plug-in, so tracking carries on when this tab is in the background.

const $ = (sel) => document.querySelector(sel);
const video = $('#video');
const overlay = $('#overlay');
const g = overlay.getContext('2d');
const worker = new Worker('worker.js');
const BONES = [[0, 1, 2, 3, 4], [0, 5, 6, 7, 8], [5, 9, 10, 11, 12], [9, 13, 14, 15, 16], [13, 17, 18, 19, 20], [0, 17]];

let state = { regions: 8, ceiling: 0.8, active: 0, labels: [] };
let hands = []; // [{x, h, landmarks: [[x, y] × 21] | null}]
let frames = 0;
let cameraOn = false;
let fallbackLoop = false;

const chip = (id, text, cls = '') => {
  $(id).textContent = text;
  $(id).className = `chip ${cls}`;
};

worker.onmessage = ({ data }) => {
  if (data.type === 'model') chip('#chipModel', data.ok ? `model · ready (${data.delegate})` : 'model · failed to load', data.ok ? 'ok' : 'bad');
  else if (data.type === 'link') chip('#chipLink', data.open ? 'plug-in · connected' : 'plug-in · not connected', data.open ? 'ok' : 'bad');
  else if (data.type === 'state') state = data.state;
  else if (data.type === 'hands') {
    hands = data.hands;
    frames++;
  }
};
worker.postMessage({ type: 'init', base: new URL('.', location.href).href, ws: `ws://${location.host}/ws` });

setInterval(() => {
  chip('#chipRate', `${frames} fps`, frames > 0 ? 'ok' : '');
  frames = 0;
}, 1000);

async function startCamera() {
  const stream = await navigator.mediaDevices.getUserMedia({
    audio: false,
    video: { width: { ideal: 640 }, height: { ideal: 480 }, frameRate: { ideal: 60 }, facingMode: 'user' },
  });
  video.srcObject = stream;
  await video.play();
  if (video.videoWidth) $('#stage').style.setProperty('--ar', video.videoWidth / video.videoHeight);
  const [track] = stream.getVideoTracks();
  if ('MediaStreamTrackProcessor' in window) {
    // Frames go straight from the camera to the worker: no dependence on this tab being visible.
    const { readable } = new MediaStreamTrackProcessor({ track, maxBufferSize: 1 });
    worker.postMessage({ type: 'stream', readable }, [readable]);
  } else {
    fallbackLoop = true;
    $('#note').innerHTML = 'This browser can only track while this window is <strong>visible</strong>. '
      + 'Use Chrome or Edge to keep tracking behind your DAW.';
    const pump = async () => {
      if (!fallbackLoop) return;
      if (video.readyState >= 2) {
        const bitmap = await createImageBitmap(video);
        worker.postMessage({ type: 'frame', bitmap }, [bitmap]);
      }
      requestAnimationFrame(pump);
    };
    pump();
  }
  cameraOn = true;
}

function stopCamera() {
  fallbackLoop = false;
  worker.postMessage({ type: 'stop' });
  video.srcObject?.getTracks().forEach((t) => t.stop());
  video.srcObject = null;
  cameraOn = false;
  hands = [];
}

$('#start').addEventListener('click', async () => {
  const button = $('#start');
  if (cameraOn) {
    stopCamera();
    button.textContent = 'Start camera';
    return;
  }
  button.disabled = true;
  try {
    await startCamera();
    button.textContent = 'Stop camera';
  } catch (err) {
    $('#note').textContent = err.name === 'NotAllowedError'
      ? 'Camera access was blocked. Allow the camera for this page in your browser, then press Start camera again.'
      : `The camera could not be started (${err.name}).`;
  }
  button.disabled = false;
});

let demo = false;
$('#demo').addEventListener('click', () => {
  demo = !demo;
  worker.postMessage({ type: 'demo', on: demo });
  $('#demo').textContent = demo ? 'Stop demo' : 'Demo motion';
});

const hue = (i, n) => (165 + (i * 300) / n) % 360;

function draw() {
  requestAnimationFrame(draw);
  const dpr = devicePixelRatio || 1;
  const W = overlay.clientWidth;
  const H = overlay.clientHeight;
  if (overlay.width !== Math.round(W * dpr) || overlay.height !== Math.round(H * dpr)) {
    overlay.width = Math.round(W * dpr);
    overlay.height = Math.round(H * dpr);
  }
  g.setTransform(dpr, 0, 0, dpr, 0, 0);
  g.clearRect(0, 0, W, H);
  const n = state.regions;
  const top = (1 - state.ceiling) * H;
  g.textAlign = 'center';
  for (let i = 0; i < n; i++) {
    const x = (i / n) * W;
    const on = (state.active >> i) & 1;
    g.fillStyle = `hsla(${hue(i, n)}, 85%, 58%, ${on ? 0.42 : 0.1})`;
    g.fillRect(x, top, W / n, H - top);
    g.fillStyle = `hsla(${hue(i, n)}, 85%, ${on ? 92 : 72}%, 0.9)`;
    g.font = `600 ${Math.max(11, Math.min(20, (W / n) * 0.3))}px ui-sans-serif, system-ui`;
    g.fillText(state.labels[i] ?? '', x + W / n / 2, H - 12);
  }
  g.setLineDash([6, 6]);
  g.strokeStyle = 'rgba(255,255,255,0.5)';
  g.beginPath();
  g.moveTo(0, top);
  g.lineTo(W, top);
  g.stroke();
  g.setLineDash([]);
  for (const hand of hands) {
    g.strokeStyle = '#5ee6c4';
    g.lineWidth = 2;
    if (hand.landmarks) {
      g.globalAlpha = 0.6;
      for (const bone of BONES) {
        g.beginPath();
        bone.forEach((j, k) => g[k ? 'lineTo' : 'moveTo'](hand.landmarks[j][0] * W, hand.landmarks[j][1] * H));
        g.stroke();
      }
      g.globalAlpha = 1;
    }
    g.beginPath();
    g.arc(hand.x * W, (1 - hand.h) * H, 14, 0, Math.PI * 2);
    g.fillStyle = 'rgba(94,230,196,0.3)';
    g.fill();
    g.stroke();
  }
}
draw();
