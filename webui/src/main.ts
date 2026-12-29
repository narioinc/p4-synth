import './style.css';

type WidgetKind = 'slider' | 'knob' | 'switch' | 'button' | 'encoder' | 'pad' | 'led';

interface CtrlDef {
  id: number;
  t: 'fader' | 'pot' | 'encoder' | 'button' | 'pad' | 'piano' | 'led';
  w?: WidgetKind;
  g: string;
  l: string;
  v: number;
  cc?: number;
  note?: number;
  tg?: number;
  hw?: number;
}

const DEFAULT_CONTROLS: CtrlDef[] = [
  { id: 103, t: 'pot',   w: 'knob',   g: 'Filter', l: 'Cutoff',    v: 0.55, cc: 74 },
  { id: 104, t: 'pot',   w: 'knob',   g: 'Filter', l: 'Resonance', v: 0.18, cc: 71 },
  { id: 114, t: 'fader', w: 'slider', g: 'Master', l: 'Volume',    v: 0.95, cc: 7 },
];

const canvas = document.getElementById('vdisplay') as HTMLCanvasElement;
const ctx = canvas.getContext('2d')!;
const imgData = ctx.createImageData(240, 240);
const imgU32 = new Uint32Array(imgData.data.buffer);

/* Precomputed RGB565 -> little-endian ABGR (0xFFBBGGRR) lookup table for 1-op pixel decode */
const RGB565_LUT = new Uint32Array(65536);
for (let c = 0; c < 65536; c++) {
  const r = (((c >> 11) & 0x1F) * 255 + 15) / 31 | 0;
  const g = (((c >> 5)  & 0x3F) * 255 + 31) / 63 | 0;
  const b = (( c        & 0x1F) * 255 + 15) / 31 | 0;
  RGB565_LUT[c] = (0xFF000000 | (b << 16) | (g << 8) | r) >>> 0;
}

/* Coalesce FB_RECT WebSocket packets into 1 atomic tear-free GPU putImageData on FRAME_END */
let dirtyX0 = 240, dirtyY0 = 240, dirtyX1 = 0, dirtyY1 = 0;
let paintScheduled = false;
let frameWatchdog: number | null = null;
let physDisplayActive = false;

function commitCanvasPaint() {
  if (frameWatchdog !== null) {
    clearTimeout(frameWatchdog);
    frameWatchdog = null;
  }
  if (!paintScheduled) {
    paintScheduled = true;
    requestAnimationFrame(() => {
      paintScheduled = false;
      if (dirtyX1 > dirtyX0 && dirtyY1 > dirtyY0) {
        ctx.putImageData(imgData, 0, 0, dirtyX0, dirtyY0, dirtyX1 - dirtyX0, dirtyY1 - dirtyY0);
      }
      dirtyX0 = 240; dirtyY0 = 240; dirtyX1 = 0; dirtyY1 = 0;
    });
  }
}

function scheduleCanvasPaint(x: number, y: number, w: number, h: number, frameEnd: boolean) {
  const x0 = x < 0 ? 0 : x;
  const y0 = y < 0 ? 0 : y;
  const x1 = x + w > 240 ? 240 : x + w;
  const y1 = y + h > 240 ? 240 : y + h;
  if (x1 <= x0 || y1 <= y0) return;
  if (x0 < dirtyX0) dirtyX0 = x0;
  if (y0 < dirtyY0) dirtyY0 = y0;
  if (x1 > dirtyX1) dirtyX1 = x1;
  if (y1 > dirtyY1) dirtyY1 = y1;
  if (frameEnd) {
    commitCanvasPaint();
  } else if (frameWatchdog === null) {
    frameWatchdog = window.setTimeout(commitCanvasPaint, 45);
  }
}

function drawPhysicalDisplayBanner() {
  ctx.fillStyle = '#070b14';
  ctx.fillRect(0, 0, 240, 240);
  ctx.strokeStyle = '#34d399';
  ctx.lineWidth = 2;
  ctx.strokeRect(8, 8, 224, 224);
  ctx.fillStyle = '#34d399';
  ctx.font = 'bold 16px monospace';
  ctx.textAlign = 'center';
  ctx.fillText('7" DSI DISPLAY', 120, 96);
  ctx.fillStyle = '#e2e8f0';
  ctx.font = 'bold 13px monospace';
  ctx.fillText('ACTIVE ON HARDWARE', 120, 120);
  ctx.fillStyle = '#94a3b8';
  ctx.font = '11px monospace';
  ctx.fillText('Web Display Stream Paused', 120, 148);
  ctx.fillText('Knobs, MIDI & OTA Live', 120, 166);
}

const wsDot = document.getElementById('ws-dot')!;
const fwBadge = document.getElementById('fw-badge')!;
const midiBadge = document.getElementById('midi-badge')!;
const cpuBadge = document.getElementById('cpu-badge')!;
const xrunBadge = document.getElementById('xrun-badge')!;
const panelTitle = document.getElementById('panel-title')!;
const pkL = document.getElementById('pk-l') as HTMLDivElement;
const pkR = document.getElementById('pk-r') as HTMLDivElement;
const controlsEl = document.getElementById('controls')!;
const pianoEl = document.getElementById('piano')!;
const octLabel = document.getElementById('oct-label')!;

let ws: WebSocket | null = null;
let baseOctave = 4;
const ctrlUpdaters = new Map<number, (v: number) => void>();

function drawSplash() {
  ctx.fillStyle = '#070b14';
  ctx.fillRect(0, 0, 240, 240);
  ctx.strokeStyle = '#38bdf8';
  ctx.lineWidth = 2;
  ctx.strokeRect(8, 8, 224, 224);
  ctx.fillStyle = '#e2e8f0';
  ctx.font = 'bold 20px monospace';
  ctx.textAlign = 'center';
  ctx.fillText('P4-1 SYNTH', 120, 112);
  ctx.fillStyle = '#64748b';
  ctx.font = '12px monospace';
  ctx.fillText('Waiting for Virtual Display...', 120, 136);
}
drawSplash();

function applyFbRect(buf: DataView) {
  if (buf.byteLength < 11) return;
  const x = buf.getUint16(1, true);
  const y = buf.getUint16(3, true);
  const w = buf.getUint16(5, true);
  const h = buf.getUint16(7, true);
  const enc = buf.getUint8(9);
  const flags = buf.getUint8(10);
  const frameEnd = (flags & 0x01) !== 0;
  const fullWidth = (x === 0 && w === 240);
  let off = 11;

  if (enc === 2) {
    /* PackBits Hybrid RLE RGB565:
     *   hdr & 0x80 != 0 -> repeat (hdr & 0x7F) + 2 copies of uint16_le
     *   hdr & 0x80 == 0 -> literal (hdr & 0x7F) + 1 raw uint16_le pixels */
    let px = 0;
    const total = w * h;
    const baseIdx = y * 240;
    while (px < total && off < buf.byteLength) {
      const hdr = buf.getUint8(off++);
      if (hdr & 0x80) {
        if (off + 2 > buf.byteLength) break;
        const rgba = RGB565_LUT[buf.getUint16(off, true)];
        off += 2;
        let cnt = (hdr & 0x7F) + 2;
        if (px + cnt > total) cnt = total - px;
        if (fullWidth) {
          imgU32.fill(rgba, baseIdx + px, baseIdx + px + cnt);
          px += cnt;
        } else {
          while (cnt-- > 0) {
            const yy = y + ((px / w) | 0);
            const xx = x + (px % w);
            px++;
            if (yy < 240 && xx < 240) imgU32[yy * 240 + xx] = rgba;
          }
        }
      } else {
        let cnt = (hdr & 0x7F) + 1;
        if (px + cnt > total) cnt = total - px;
        if (fullWidth) {
          let dst = baseIdx + px;
          for (let k = 0; k < cnt && off + 2 <= buf.byteLength; k++) {
            imgU32[dst++] = RGB565_LUT[buf.getUint16(off, true)];
            off += 2;
          }
          px += cnt;
        } else {
          for (let k = 0; k < cnt && off + 2 <= buf.byteLength; k++) {
            const rgba = RGB565_LUT[buf.getUint16(off, true)];
            off += 2;
            const yy = y + ((px / w) | 0);
            const xx = x + (px % w);
            px++;
            if (yy < 240 && xx < 240) imgU32[yy * 240 + xx] = rgba;
          }
        }
      }
    }
  } else if (enc === 1) {
    /* Legacy RLE RGB565: [count:u8][rgb565_le:u16] */
    let px = 0;
    const total = w * h;
    const baseIdx = y * 240;
    while (px < total && off + 3 <= buf.byteLength) {
      let cnt = buf.getUint8(off);
      const rgba = RGB565_LUT[buf.getUint16(off + 1, true)];
      off += 3;
      if (px + cnt > total) cnt = total - px;
      if (fullWidth) {
        imgU32.fill(rgba, baseIdx + px, baseIdx + px + cnt);
        px += cnt;
      } else {
        while (cnt-- > 0) {
          const yy = y + ((px / w) | 0);
          const xx = x + (px % w);
          px++;
          if (yy < 240 && xx < 240) imgU32[yy * 240 + xx] = rgba;
        }
      }
    }
  } else {
    for (let row = 0; row < h; row++) {
      const yy = y + row;
      if (yy >= 240) break;
      const rowOff = yy * 240;
      for (let col = 0; col < w; col++) {
        if (off + 2 > buf.byteLength) break;
        const xx = x + col;
        const rgba = RGB565_LUT[buf.getUint16(off, true)];
        off += 2;
        if (xx < 240) imgU32[rowOff + xx] = rgba;
      }
    }
  }
  scheduleCanvasPaint(x, y, w, h, frameEnd);
}

function sendBin(arr: Uint8Array) {
  if (ws && ws.readyState === WebSocket.OPEN) {
    ws.send(arr);
  }
}

function sendKey(noteOn: boolean, note: number, vel = 0.85) {
  const buf = new ArrayBuffer(9);
  const dv = new DataView(buf);
  dv.setUint8(0, 0x05);
  dv.setUint8(1, noteOn ? 1 : 2);
  dv.setUint8(2, 0);
  dv.setUint16(3, note, true);
  dv.setFloat32(5, vel, true);
  sendBin(new Uint8Array(buf));
}

const ctrlSendTimers = new Map<number, number>();
const ctrlPendingVals = new Map<number, number>();
const ctrlLastSentAt = new Map<number, number>();
const activeDragCtrls = new Set<number>();
const localGraceUntil = new Map<number, number>();
const encPendingDeltas = new Map<number, number>();
const encTimers = new Map<number, number>();

function sendCtrlWire(ctrlId: number, value: number) {
  const buf = new ArrayBuffer(7);
  const dv = new DataView(buf);
  dv.setUint8(0, 0x04);
  dv.setUint16(1, ctrlId, true);
  dv.setFloat32(3, value, true);
  sendBin(new Uint8Array(buf));
}

function flushCtrl(ctrlId: number) {
  ctrlSendTimers.delete(ctrlId);
  const v = ctrlPendingVals.get(ctrlId);
  if (v === undefined) return;
  ctrlPendingVals.delete(ctrlId);
  ctrlLastSentAt.set(ctrlId, performance.now());
  sendCtrlWire(ctrlId, v);
}

/* Continuous controls (knobs/sliders): 25 ms coalesced throttle + trailing flush + 150 ms echo grace */
function sendCtrl(ctrlId: number, value: number) {
  localGraceUntil.set(ctrlId, performance.now() + 150);
  ctrlPendingVals.set(ctrlId, value);
  const now = performance.now();
  const last = ctrlLastSentAt.get(ctrlId) ?? 0;
  if (now - last >= 25) {
    const t = ctrlSendTimers.get(ctrlId);
    if (t !== undefined) clearTimeout(t);
    flushCtrl(ctrlId);
  } else if (!ctrlSendTimers.has(ctrlId)) {
    ctrlSendTimers.set(ctrlId, window.setTimeout(() => flushCtrl(ctrlId), 25 - (now - last)));
  }
}

/* Discrete edges (buttons/switches/pads): immediate unthrottled send — zero dropped fast taps! */
function sendCtrlImmediate(ctrlId: number, value: number) {
  localGraceUntil.set(ctrlId, performance.now() + 150);
  const t = ctrlSendTimers.get(ctrlId);
  if (t !== undefined) { clearTimeout(t); ctrlSendTimers.delete(ctrlId); }
  ctrlPendingVals.delete(ctrlId);
  ctrlLastSentAt.set(ctrlId, performance.now());
  sendCtrlWire(ctrlId, value);
}

/* Relative encoders: accumulate deltas within 20 ms window so fast spins never drop clicks! */
function sendEncoderDelta(ctrlId: number, delta: number) {
  encPendingDeltas.set(ctrlId, (encPendingDeltas.get(ctrlId) ?? 0) + delta);
  if (!encTimers.has(ctrlId)) {
    encTimers.set(ctrlId, window.setTimeout(() => {
      encTimers.delete(ctrlId);
      const sum = encPendingDeltas.get(ctrlId) ?? 0;
      encPendingDeltas.delete(ctrlId);
      if (sum !== 0) sendCtrlWire(ctrlId, sum);
    }, 20));
  }
}

function applyRemoteCtrl(ctrlId: number, value: number) {
  if (activeDragCtrls.has(ctrlId)) return;
  if (performance.now() < (localGraceUntil.get(ctrlId) ?? 0)) return;
  ctrlUpdaters.get(ctrlId)?.(value);
}

function sendTouch(pointerId: number, pressed: boolean, x: number, y: number, pressure = 1.0) {
  const buf = new ArrayBuffer(9);
  const dv = new DataView(buf);
  dv.setUint8(0, 0x0a);
  dv.setUint8(1, pointerId & 0x07);
  dv.setUint8(2, pressed ? 1 : 0);
  dv.setInt16(3, Math.max(0, Math.min(239, Math.round(x))), true);
  dv.setInt16(5, Math.max(0, Math.min(239, Math.round(y))), true);
  dv.setUint16(7, Math.max(0, Math.min(4095, Math.round(pressure * 4095))), true);
  sendBin(new Uint8Array(buf));
}

/* Interactive Touch / Pointer support on the 240x240 Virtual Display canvas -> Layer 1 p4_touch */
canvas.style.touchAction = 'none';
canvas.style.cursor = 'crosshair';
const activeTouchIds = new Map<number, number>();
let lastTouchMoveMs = 0;

function canvasCoords(e: PointerEvent): [number, number] {
  const r = canvas.getBoundingClientRect();
  return [((e.clientX - r.left) / r.width) * 240, ((e.clientY - r.top) / r.height) * 240];
}

canvas.addEventListener('pointerdown', (e) => {
  canvas.setPointerCapture(e.pointerId);
  const slot = activeTouchIds.size < 5 ? activeTouchIds.size : 0;
  activeTouchIds.set(e.pointerId, slot);
  const [x, y] = canvasCoords(e);
  sendTouch(slot, true, x, y, e.pressure || 1.0);
});

canvas.addEventListener('pointermove', (e) => {
  const slot = activeTouchIds.get(e.pointerId);
  if (slot === undefined) return;
  const now = performance.now();
  if (now - lastTouchMoveMs < 25) return; /* ~40 Hz smooth drag */
  lastTouchMoveMs = now;
  const [x, y] = canvasCoords(e);
  sendTouch(slot, true, x, y, e.pressure || 1.0);
});

const endCanvasTouch = (e: PointerEvent) => {
  const slot = activeTouchIds.get(e.pointerId);
  if (slot === undefined) return;
  activeTouchIds.delete(e.pointerId);
  const [x, y] = canvasCoords(e);
  sendTouch(slot, false, x, y, 0.0);
};
canvas.addEventListener('pointerup', endCanvasTouch);
canvas.addEventListener('pointercancel', endCanvasTouch);

function resolveWidget(c: CtrlDef): WidgetKind {
  if (c.w) return c.w;
  switch (c.t) {
    case 'pot': return 'knob';
    case 'fader': return 'slider';
    case 'encoder': return 'encoder';
    case 'pad': return 'pad';
    case 'button': return c.tg ? 'switch' : 'button';
    case 'led': return 'led';
    default: return 'slider';
  }
}

const SVG_NS = 'http://www.w3.org/2000/svg';

function buildKnob(c: CtrlDef, box: HTMLElement) {
  let val = Math.max(0, Math.min(1, c.v ?? 0.5));
  const defVal = val;

  const hdr = document.createElement('div');
  hdr.className = 'ctrl-hdr';
  hdr.textContent = c.l + (c.hw ? ' •HW' : '');

  const svg = document.createElementNS(SVG_NS, 'svg');
  svg.setAttribute('viewBox', '0 0 64 64');
  svg.classList.add('knob-svg');

  const r = 24;
  const cx = 32;
  const cy = 32;
  const circ = 2 * Math.PI * r;
  const arcLen = circ * 0.75; /* 270 deg sweep */

  const track = document.createElementNS(SVG_NS, 'circle');
  track.setAttribute('cx', String(cx));
  track.setAttribute('cy', String(cy));
  track.setAttribute('r', String(r));
  track.setAttribute('class', 'knob-track');
  track.setAttribute('stroke-dasharray', `${arcLen} ${circ}`);
  track.setAttribute('transform', 'rotate(135 32 32)');

  const fill = document.createElementNS(SVG_NS, 'circle');
  fill.setAttribute('cx', String(cx));
  fill.setAttribute('cy', String(cy));
  fill.setAttribute('r', String(r));
  fill.setAttribute('class', 'knob-fill');
  fill.setAttribute('transform', 'rotate(135 32 32)');

  const body = document.createElementNS(SVG_NS, 'circle');
  body.setAttribute('cx', String(cx));
  body.setAttribute('cy', String(cy));
  body.setAttribute('r', '18');
  body.setAttribute('class', 'knob-body');

  const ptr = document.createElementNS(SVG_NS, 'line');
  ptr.setAttribute('x1', String(cx));
  ptr.setAttribute('y1', String(cy));
  ptr.setAttribute('x2', String(cx));
  ptr.setAttribute('y2', '17');
  ptr.setAttribute('class', 'knob-ptr');

  svg.append(track, fill, body, ptr);

  const valEl = document.createElement('div');
  valEl.className = 'ctrl-val';

  const applyVisual = (v: number) => {
    val = Math.max(0, Math.min(1, v));
    fill.setAttribute('stroke-dasharray', `${arcLen * val} ${circ}`);
    const deg = -135 + val * 270;
    ptr.setAttribute('transform', `rotate(${deg} 32 32)`);
    valEl.textContent = `${Math.round(val * 100)}%`;
  };
  applyVisual(val);

  let dragStartY = 0;
  let dragStartVal = val;
  svg.onpointerdown = (e) => {
    e.preventDefault();
    svg.setPointerCapture(e.pointerId);
    activeDragCtrls.add(c.id);
    dragStartY = e.clientY;
    dragStartVal = val;
  };
  svg.onpointermove = (e) => {
    if (!svg.hasPointerCapture(e.pointerId)) return;
    const dy = dragStartY - e.clientY;
    const next = Math.max(0, Math.min(1, dragStartVal + dy / 140));
    if (Math.abs(next - val) >= 0.004) {
      applyVisual(next);
      sendCtrl(c.id, val);
    }
  };
  const endKnobDrag = () => {
    if (activeDragCtrls.delete(c.id)) {
      localGraceUntil.set(c.id, performance.now() + 150);
      flushCtrl(c.id);
    }
  };
  svg.onpointerup = endKnobDrag;
  svg.onpointercancel = endKnobDrag;
  svg.onwheel = (e) => {
    e.preventDefault();
    const step = e.deltaY < 0 ? 0.03 : -0.03;
    applyVisual(val + step);
    sendCtrl(c.id, val);
  };
  svg.ondblclick = () => {
    applyVisual(defVal);
    sendCtrlImmediate(c.id, val);
  };

  box.classList.add('ctrl-knob');
  box.append(hdr, svg, valEl);
  ctrlUpdaters.set(c.id, applyVisual);
}

function buildSlider(c: CtrlDef, box: HTMLElement) {
  const initVal = Math.max(0, Math.min(1, c.v ?? 0.5));
  const lbl = document.createElement('label');
  const valSpan = document.createElement('span');
  valSpan.textContent = `${Math.round(initVal * 100)}%`;
  lbl.textContent = c.l + (c.hw ? ' •HW' : '');
  lbl.appendChild(valSpan);

  const inp = document.createElement('input');
  inp.type = 'range';
  inp.min = '0';
  inp.max = '1';
  inp.step = '0.01';
  inp.value = String(initVal);
  inp.onpointerdown = () => activeDragCtrls.add(c.id);
  const endSlider = () => {
    if (activeDragCtrls.delete(c.id)) {
      localGraceUntil.set(c.id, performance.now() + 150);
      flushCtrl(c.id);
    }
  };
  inp.onpointerup = endSlider;
  inp.onpointercancel = endSlider;
  inp.onchange = endSlider;
  inp.oninput = () => {
    const v = parseFloat(inp.value);
    valSpan.textContent = `${Math.round(v * 100)}%`;
    sendCtrl(c.id, v);
  };

  box.classList.add('ctrl-slider');
  box.append(lbl, inp);
  ctrlUpdaters.set(c.id, (v) => {
    inp.value = String(v);
    valSpan.textContent = `${Math.round(v * 100)}%`;
  });
}

function buildSwitch(c: CtrlDef, box: HTMLElement) {
  let on = (c.v ?? 0) > 0.5;
  const hdr = document.createElement('div');
  hdr.className = 'ctrl-hdr';
  hdr.textContent = c.l + (c.hw ? ' •HW' : '');

  const sw = document.createElement('button');
  sw.className = 'ctrl-switch';
  const pill = document.createElement('span');
  pill.className = 'switch-thumb';
  const txt = document.createElement('span');
  txt.className = 'switch-txt';
  sw.append(pill, txt);

  const applyVisual = (v: number) => {
    on = v > 0.5;
    sw.classList.toggle('on', on);
    txt.textContent = on ? 'ON' : 'OFF';
  };
  applyVisual(on ? 1 : 0);

  sw.onclick = () => {
    applyVisual(on ? 0 : 1);
    sendCtrlImmediate(c.id, on ? 1.0 : 0.0);
  };

  box.classList.add('ctrl-center');
  box.append(hdr, sw);
  ctrlUpdaters.set(c.id, applyVisual);
}

function buildButton(c: CtrlDef, box: HTMLElement) {
  const btn = document.createElement('button');
  btn.className = 'ctrl-btn';
  const led = document.createElement('span');
  led.className = 'btn-led';
  const lbl = document.createElement('span');
  lbl.textContent = c.l + (c.hw ? ' •HW' : '');
  btn.append(led, lbl);

  btn.onpointerdown = (e) => {
    e.preventDefault();
    btn.classList.add('active');
    if (c.note !== undefined && c.note >= 0) sendKey(true, c.note, 0.9);
    else sendCtrlImmediate(c.id, 1.0);
  };
  btn.onpointerup = btn.onpointerleave = () => {
    if (btn.classList.contains('active')) {
      btn.classList.remove('active');
      if (c.note !== undefined && c.note >= 0) sendKey(false, c.note, 0);
      else sendCtrlImmediate(c.id, 0.0);
    }
  };

  box.classList.add('ctrl-center');
  box.appendChild(btn);
  ctrlUpdaters.set(c.id, (v) => {
    btn.classList.toggle('lit', v >= 0.5);
    btn.classList.toggle('glow', v > 0.05 && v < 0.5);
  });
}

function buildPad(c: CtrlDef, box: HTMLElement) {
  const pad = document.createElement('button');
  pad.className = 'ctrl-pad';
  pad.textContent = c.l + (c.hw ? ' •HW' : '');

  pad.onpointerdown = (e) => {
    e.preventDefault();
    const rect = pad.getBoundingClientRect();
    const normY = 1 - Math.max(0, Math.min(1, (e.clientY - rect.top) / rect.height));
    const vel = 0.35 + normY * 0.65;
    pad.classList.add('active');
    if (c.note !== undefined && c.note >= 0) sendKey(true, c.note, vel);
    else sendCtrlImmediate(c.id, vel);
  };
  pad.onpointerup = pad.onpointerleave = () => {
    if (pad.classList.contains('active')) {
      pad.classList.remove('active');
      if (c.note !== undefined && c.note >= 0) sendKey(false, c.note, 0);
      else sendCtrlImmediate(c.id, 0.0);
    }
  };

  box.classList.add('ctrl-center');
  box.appendChild(pad);
}

function buildEncoder(c: CtrlDef, box: HTMLElement) {
  let angle = 0;
  const hdr = document.createElement('div');
  hdr.className = 'ctrl-hdr';
  hdr.textContent = c.l + (c.hw ? ' •HW' : '');

  const dial = document.createElement('div');
  dial.className = 'enc-dial';
  const notch = document.createElement('div');
  notch.className = 'enc-notch';
  dial.appendChild(notch);

  const step = (delta: number) => {
    angle = (angle + delta * 24) % 360;
    dial.style.transform = `rotate(${angle}deg)`;
    sendEncoderDelta(c.id, delta);
  };

  let accY = 0;
  dial.onpointerdown = (e) => {
    e.preventDefault();
    dial.setPointerCapture(e.pointerId);
    accY = e.clientY;
  };
  dial.onpointermove = (e) => {
    if (!dial.hasPointerCapture(e.pointerId)) return;
    const dy = accY - e.clientY;
    if (Math.abs(dy) >= 14) {
      const steps = Math.trunc(dy / 14);
      accY -= steps * 14;
      step(steps);
    }
  };
  dial.onwheel = (e) => {
    e.preventDefault();
    step(e.deltaY < 0 ? 1 : -1);
  };

  const row = document.createElement('div');
  row.className = 'enc-row';
  const bDec = document.createElement('button'); bDec.className = 'btn-sm'; bDec.textContent = '−';
  const bInc = document.createElement('button'); bInc.className = 'btn-sm'; bInc.textContent = '+';
  bDec.onclick = () => step(-1);
  bInc.onclick = () => step(+1);
  row.append(bDec, bInc);

  box.classList.add('ctrl-center');
  box.append(hdr, dial, row);
}

function buildLed(c: CtrlDef, box: HTMLElement) {
  const hdr = document.createElement('div');
  hdr.className = 'ctrl-hdr';
  hdr.textContent = c.l;
  const lamp = document.createElement('div');
  lamp.className = 'ctrl-led-lamp';
  const apply = (v: number) => lamp.classList.toggle('on', v > 0.5);
  apply(c.v ?? 0);
  box.classList.add('ctrl-center');
  box.append(hdr, lamp);
  ctrlUpdaters.set(c.id, apply);
}

let lastSchemaSig = '';
let activeFwTitle = '';
let activeFwSlot = '';

function updateFwBadge() {
  const name = activeFwTitle || 'P4 Synth';
  fwBadge.textContent = activeFwSlot ? `${name} · ${activeFwSlot}` : name;
}

function renderControls(defs: CtrlDef[], title?: string) {
  if (title) {
    panelTitle.textContent = title;
    activeFwTitle = title;
    updateFwBadge();
  }
  /* Preserve DOM in-place on reconnect when control layout is unchanged (zero flicker / drag loss!) */
  const sig = `${title || ''}|${defs.map((c) => `${c.id}:${c.w || c.t}:${c.l}`).join(',')}`;
  if (sig === lastSchemaSig && ctrlUpdaters.size > 0) {
    for (const c of defs) {
      if (typeof c.v === 'number') applyRemoteCtrl(c.id, c.v);
    }
    return;
  }
  lastSchemaSig = sig;
  controlsEl.innerHTML = '';
  ctrlUpdaters.clear();

  const groups = new Map<string, CtrlDef[]>();
  for (const c of defs) {
    const g = c.g || 'Main';
    if (!groups.has(g)) groups.set(g, []);
    groups.get(g)!.push(c);
  }

  for (const [gName, items] of groups) {
    const sec = document.createElement('div');
    sec.className = 'ctrl-group';
    const hdr = document.createElement('div');
    hdr.className = 'ctrl-group-hdr';
    hdr.textContent = gName;
    sec.appendChild(hdr);

    const grid = document.createElement('div');
    grid.className = 'ctrl-group-grid';

    for (const c of items) {
      const box = document.createElement('div');
      box.className = 'ctrl';
      const w = resolveWidget(c);
      if (w === 'knob') buildKnob(c, box);
      else if (w === 'switch') buildSwitch(c, box);
      else if (w === 'button') buildButton(c, box);
      else if (w === 'pad') buildPad(c, box);
      else if (w === 'encoder') buildEncoder(c, box);
      else if (w === 'led') buildLed(c, box);
      else buildSlider(c, box);
      grid.appendChild(box);
    }
    sec.appendChild(grid);
    controlsEl.appendChild(sec);
  }
}
renderControls(DEFAULT_CONTROLS);

function buildPiano() {
  pianoEl.innerHTML = '';
  octLabel.textContent = `C${baseOctave}`;
  const whiteOffsets = [0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19, 21, 23];
  const blackOffsets: [number, number][] = [
    [1, 0.68], [3, 1.72], [6, 3.68], [8, 4.70], [10, 5.74],
    [13, 7.68], [15, 8.72], [18, 10.68], [20, 11.70], [22, 12.74],
  ];
  const base = (baseOctave + 1) * 12;
  const noteNames = ['C', 'D', 'E', 'F', 'G', 'A', 'B'];

  whiteOffsets.forEach((off, idx) => {
    const note = base + off;
    const k = document.createElement('div');
    k.className = 'key-w';
    k.textContent = noteNames[idx % 7];
    k.onpointerdown = (e) => { e.preventDefault(); k.classList.add('down'); sendKey(true, note, 0.85); };
    k.onpointerup = k.onpointerleave = () => {
      if (k.classList.contains('down')) { k.classList.remove('down'); sendKey(false, note, 0); }
    };
    pianoEl.appendChild(k);
  });

  blackOffsets.forEach(([off, pos]) => {
    const note = base + off;
    const k = document.createElement('div');
    k.className = 'key-b';
    k.style.left = `${(pos / whiteOffsets.length) * 100}%`;
    k.onpointerdown = (e) => { e.preventDefault(); e.stopPropagation(); k.classList.add('down'); sendKey(true, note, 0.9); };
    k.onpointerup = k.onpointerleave = () => {
      if (k.classList.contains('down')) { k.classList.remove('down'); sendKey(false, note, 0); }
    };
    pianoEl.appendChild(k);
  });
}
buildPiano();

document.getElementById('oct-down')!.onclick = () => { baseOctave = Math.max(1, baseOctave - 1); buildPiano(); };
document.getElementById('oct-up')!.onclick = () => { baseOctave = Math.min(6, baseOctave + 1); buildPiano(); };

const qwertyMap: Record<string, number> = {
  z: 0, s: 1, x: 2, d: 3, c: 4, v: 5, g: 6, b: 7, h: 8, n: 9, j: 10, m: 11, ',': 12
};
const heldKeys = new Set<string>();
window.addEventListener('keydown', (e) => {
  if (e.repeat || (e.target as HTMLElement)?.tagName === 'INPUT') return;
  const off = qwertyMap[e.key.toLowerCase()];
  if (off !== undefined) {
    heldKeys.add(e.key.toLowerCase());
    sendKey(true, (baseOctave + 1) * 12 + off, 0.85);
  }
});
window.addEventListener('keyup', (e) => {
  const k = e.key.toLowerCase();
  if (heldKeys.has(k)) {
    heldKeys.delete(k);
    sendKey(false, (baseOctave + 1) * 12 + qwertyMap[k], 0);
  }
});

let lastWsTelem = 0;

function connectWs() {
  const proto = location.protocol === 'https:' ? 'wss:' : 'ws:';
  ws = new WebSocket(`${proto}//${location.host}/ws`);
  ws.binaryType = 'arraybuffer';
  ws.onopen = () => {
    wsDot.classList.add('ok');
    /* Trigger immediate schema + full Virtual Display refresh once WS upgrade is complete (P4_LINK_MSG_PING = 0x07) */
    ws!.send(new Uint8Array([0x07]));
  };
  ws.onclose = () => { wsDot.classList.remove('ok'); setTimeout(connectWs, 1500); };
  ws.onmessage = (ev) => {
    if (typeof ev.data === 'string') {
      try {
        const msg = JSON.parse(ev.data);
        if (msg.type === 'telem') {
          lastWsTelem = Date.now();
          cpuBadge.textContent = `DSP: ${msg.cpu.toFixed(1)}% (pk ${msg.peak.toFixed(1)}%)`;
          xrunBadge.textContent = `xruns: ${msg.xruns}`;
          midiBadge.textContent = msg.midi_ok ? `MIDI: ${msg.midi_dev}` : 'MIDI: none';
          pkL.style.width = `${Math.min(100, msg.pk_l * 100)}%`;
          pkR.style.width = `${Math.min(100, msg.pk_r * 100)}%`;
          const isPhys = msg.disp_phys === 1;
          if (isPhys !== physDisplayActive) {
            physDisplayActive = isPhys;
            if (isPhys) drawPhysicalDisplayBanner();
          }
        } else if (msg.type === 'schema' && Array.isArray(msg.controls)) {
          renderControls(msg.controls, msg.name || 'Control Surface');
        } else if (msg.type === 'ctrl') {
          applyRemoteCtrl(msg.id, msg.v);
        } else if (msg.type === 'leds' && Array.isArray(msg.m)) {
          for (const pair of msg.m) {
            if (Array.isArray(pair) && pair.length >= 2) {
              ctrlUpdaters.get(pair[0])?.(pair[1] / 255);
            }
          }
        }
      } catch { /* ignore */ }
    } else if (ev.data instanceof ArrayBuffer) {
      const dv = new DataView(ev.data);
      const mtype = dv.getUint8(0);
      if (mtype === 0x02) {
        if (physDisplayActive) physDisplayActive = false;
        applyFbRect(dv);
      } else if (mtype === 0x0f && dv.byteLength >= 5) {
        /* Binary CTRL_BATCH: [0x0F][count:u16][res:u16] + count * ([id:u16][val:f32]) */
        const count = dv.getUint16(1, true);
        let off = 5;
        for (let i = 0; i < count && off + 6 <= dv.byteLength; i++) {
          const cid = dv.getUint16(off, true);
          const val = dv.getFloat32(off + 2, true);
          off += 6;
          applyRemoteCtrl(cid, val);
        }
      }
    }
  };
}
connectWs();

/* Fallback /api/status poll if WS telemetry hasn't arrived in the last 2s */
setInterval(async () => {
  if (Date.now() - lastWsTelem < 2000) return;
  try {
    const r = await fetch('/api/status');
    if (!r.ok) return;
    const j = await r.json();
    if (j.has_telem) {
      cpuBadge.textContent = `DSP: ${Number(j.cpu).toFixed(1)}%`;
      xrunBadge.textContent = `xruns: ${j.xruns}`;
      midiBadge.textContent = j.midi && j.midi !== 'none' ? `MIDI: ${j.midi}` : 'MIDI: none';
    }
  } catch { /* ignore */ }
}, 1500);

const wifiDialog = document.getElementById('wifi-dialog') as HTMLDialogElement;
document.getElementById('wifi-btn')!.onclick = () => wifiDialog.showModal();
document.getElementById('wifi-cancel')!.onclick = () => wifiDialog.close();
document.getElementById('wifi-save')!.onclick = async () => {
  const ssid = (document.getElementById('wifi-ssid') as HTMLInputElement).value.trim();
  const pass = (document.getElementById('wifi-pass') as HTMLInputElement).value;
  if (!ssid) return;
  try {
    const res = await fetch('/api/wifi', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ ssid, pass }),
    });
    if (res.ok) midiBadge.textContent = `Wi-Fi saved (${ssid}), rebooting C6...`;
  } catch { /* C6 may reboot before response closes */ }
  wifiDialog.close();
};

/* Fullscreen Virtual Display toggle */
document.getElementById('fs-btn')!.onclick = () => {
  if (document.fullscreenElement) document.exitFullscreen();
  else canvas.requestFullscreen?.();
};

/* Web MIDI Bridge (routes local laptop/phone MIDI controllers -> P4 over WebSocket) */
const webMidiBtn = document.getElementById('webmidi-btn') as HTMLButtonElement;
webMidiBtn.onclick = async () => {
  const nav = navigator as Navigator & { requestMIDIAccess?: () => Promise<any> };
  if (!nav.requestMIDIAccess) {
    webMidiBtn.textContent = 'No WebMIDI';
    return;
  }
  try {
    const access = await nav.requestMIDIAccess();
    let count = 0;
    const ccTimers = new Map<number, number>();
    const ccPending = new Map<number, { ch: number; val: number }>();
    const flushWebMidiCc = (cc: number) => {
      ccTimers.delete(cc);
      const item = ccPending.get(cc);
      if (!item) return;
      ccPending.delete(cc);
      const buf = new ArrayBuffer(9);
      const dv = new DataView(buf);
      dv.setUint8(0, 0x05); dv.setUint8(1, 3); dv.setUint8(2, item.ch);
      dv.setUint16(3, cc, true); dv.setFloat32(5, item.val, true);
      sendBin(new Uint8Array(buf));
    };
    const bindInput = (inp: any) => {
      count++;
      inp.onmidimessage = (m: { data: Uint8Array }) => {
        const [st, d1, d2 = 0] = m.data;
        const cmd = st & 0xf0;
        const ch = st & 0x0f;
        if (cmd === 0x90 && d2 > 0) sendKey(true, d1, d2 / 127);
        else if (cmd === 0x80 || (cmd === 0x90 && d2 === 0)) sendKey(false, d1, 0);
        else if (cmd === 0xb0) {
          ccPending.set(d1, { ch, val: d2 / 127 });
          if (!ccTimers.has(d1)) {
            ccTimers.set(d1, window.setTimeout(() => flushWebMidiCc(d1), 25));
          }
        }
      };
    };
    access.inputs.forEach(bindInput);
    access.onstatechange = () => access.inputs.forEach(bindInput);
    webMidiBtn.textContent = count > 0 ? `WebMIDI (${count})` : 'WebMIDI: 0';
  } catch {
    webMidiBtn.textContent = 'WebMIDI Denied';
  }
};

/* Multi-Slot Synth Launcher (In-Flash Memory) & Full-Page microSD Library */
const mainLayout = document.querySelector('main.layout') as HTMLElement;
const pianoCard = document.querySelector('section.piano-card') as HTMLElement;
const sdPage = document.getElementById('sd-page') as HTMLElement;
const sdPageSub = document.getElementById('sd-page-sub')!;
const sdStatus = document.getElementById('sd-status')!;
const sdSearch = document.getElementById('sd-search') as HTMLInputElement;
const sdViewGridBtn = document.getElementById('sd-view-grid')!;
const sdViewListBtn = document.getElementById('sd-view-list')!;
const sdPager = document.getElementById('sd-pager')!;
const sdPrevPageBtn = document.getElementById('sd-prev-page') as HTMLButtonElement;
const sdNextPageBtn = document.getElementById('sd-next-page') as HTMLButtonElement;
const sdPageInfo = document.getElementById('sd-page-info')!;
const slotsDialog = document.getElementById('slots-dialog') as HTMLDialogElement;
const slotsList = document.getElementById('slots-list')!;
const sdFwList = document.getElementById('sd-fw-list')!;
const otaStatus = document.getElementById('ota-status')!;

const SD_PAGE_SIZE = 10;
let sdPageIdx = 0;
let sdViewMode: 'grid' | 'list' = (localStorage.getItem('p4_sd_view') === 'list') ? 'list' : 'grid';
let sdLastData: { mounted?: boolean; has_sd_slot?: boolean; firmwares?: any[] } | null = null;

function setSdViewMode(mode: 'grid' | 'list') {
  sdViewMode = mode;
  localStorage.setItem('p4_sd_view', mode);
  sdFwList.className = mode === 'grid' ? 'sd-grid' : 'sd-list';
  sdViewGridBtn.classList.toggle('active', mode === 'grid');
  sdViewListBtn.classList.toggle('active', mode === 'list');
}

function showSdPage() {
  if (slotsDialog.open) slotsDialog.close();
  mainLayout.classList.add('hidden');
  pianoCard.classList.add('hidden');
  sdPage.classList.remove('hidden');
  setSdViewMode(sdViewMode);
  refreshSdFirmwares();
}

function hideSdPage() {
  sdPage.classList.add('hidden');
  mainLayout.classList.remove('hidden');
  pianoCard.classList.remove('hidden');
}

function waitForRebootAndReload(label: string) {
  const msg = `${label} — waiting for P4 reboot...`;
  otaStatus.textContent = msg;
  sdStatus.textContent = msg;
  const started = Date.now();
  setTimeout(() => {
    const timer = setInterval(async () => {
      if (Date.now() - started > 20000) {
        clearInterval(timer);
        window.location.reload();
        return;
      }
      try {
        const r = await fetch('/api/status', { cache: 'no-store' });
        if (r.ok) {
          const j = await r.json();
          if (j.has_telem) {
            clearInterval(timer);
            otaStatus.textContent = 'New synth online — refreshing...';
            sdStatus.textContent = 'New synth online — refreshing...';
            setTimeout(() => window.location.reload(), 300);
          }
        }
      } catch { /* C6 / P4 still rebooting */ }
    }, 800);
  }, 3500);
}

async function fetchRunningFwBadge() {
  try {
    const r = await fetch('/api/slots');
    if (!r.ok) return;
    const j = await r.json();
    const run = (j.slots || []).find((s: any) => s.running);
    if (run) {
      activeFwSlot = run.label || '';
      if (!activeFwTitle && run.name) activeFwTitle = run.name;
      updateFwBadge();
    } else if (!activeFwSlot) {
      activeFwSlot = 'sd_slot';
      updateFwBadge();
    }
  } catch { /* ignore */ }
}

fwBadge.addEventListener('click', () => {
  slotsDialog.showModal();
  refreshSlots();
});
fetchRunningFwBadge();

async function refreshSlots() {
  slotsList.textContent = 'Loading slots...';
  try {
    const r = await fetch('/api/slots');
    const j = await r.json();
    const run = (j.slots || []).find((s: any) => s.running);
    if (run) {
      activeFwSlot = run.label || '';
      if (!activeFwTitle && run.name) activeFwTitle = run.name;
      updateFwBadge();
    }
    slotsList.innerHTML = '';
    for (const s of (j.slots || [])) {
      const row = document.createElement('div');
      row.className = 'slot-row' + (s.running ? ' active' : '');
      const meta = document.createElement('div');
      meta.className = 'slot-meta';
      meta.innerHTML = `<b>${s.label}: ${s.name}</b><span>${s.running ? 'RUNNING' : (s.valid ? s.ver || 'Ready' : 'Empty')}</span>`;
      row.appendChild(meta);
      if (s.valid && !s.running) {
        const btn = document.createElement('button');
        btn.className = 'btn-sm';
        btn.textContent = 'Boot';
        btn.onclick = async () => {
          btn.disabled = true; btn.textContent = 'Booting...';
          await fetch('/api/slots/switch', {
            method: 'POST', headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify({ slot: s.idx }),
          });
          waitForRebootAndReload(`Switching P4 to ${s.name}`);
        };
        row.appendChild(btn);
      }
      slotsList.appendChild(row);
    }
  } catch {
    slotsList.textContent = 'Could not fetch slots.';
  }
}

function renderSdFirmwares() {
  const j = sdLastData;
  sdFwList.innerHTML = '';
  if (!j) return;
  if (!j.mounted) {
    sdFwList.innerHTML = '<div class="card muted" style="padding:1rem">No microSD card detected in Slot 0.</div>';
    return;
  }
  const all = j.firmwares || [];
  const q = (sdSearch.value || '').trim().toLowerCase();
  const list = q ? all.filter((fw: any) =>
    String(fw.name || '').toLowerCase().includes(q) || String(fw.file || '').toLowerCase().includes(q)
  ) : all;

  sdPageSub.textContent = `${all.length} firmware${all.length === 1 ? '' : 's'} in /sdcard/firmwares — hidden ping-pong sd_slot (ota_0..ota_2 untouched)`;

  if (!j.has_sd_slot) {
    sdStatus.textContent = 'Hidden sd_slot (ota_3/ota_4) not found — flash updated partition table once over USB.';
  }
  if (list.length === 0) {
    sdPager.classList.add('hidden');
    sdFwList.innerHTML = `<div class="card muted" style="padding:1rem">${q ? 'No matching firmwares.' : 'No ESP32-P4 .bin files in /sdcard/firmwares/ yet. Upload one above!'}</div>`;
    return;
  }

  const totalPages = Math.max(1, Math.ceil(list.length / SD_PAGE_SIZE));
  if (sdPageIdx >= totalPages) sdPageIdx = totalPages - 1;
  if (sdPageIdx < 0) sdPageIdx = 0;
  const start = sdPageIdx * SD_PAGE_SIZE;
  const pageItems = list.slice(start, start + SD_PAGE_SIZE);

  if (totalPages > 1) {
    sdPager.classList.remove('hidden');
    sdPageInfo.textContent = `Page ${sdPageIdx + 1} / ${totalPages} (${start + 1}–${start + pageItems.length} of ${list.length})`;
    sdPrevPageBtn.disabled = sdPageIdx === 0;
    sdNextPageBtn.disabled = sdPageIdx >= totalPages - 1;
  } else {
    sdPager.classList.add('hidden');
  }

  for (const fw of pageItems) {
    const card = document.createElement('div');
    card.className = 'sd-card' + (fw.running ? ' active' : '');
    const kb = Math.round((fw.size || 0) / 1024);
    const pillCls = fw.running ? 'run' : (fw.cached >= 0 ? 'fast' : 'sd');
    const pillTxt = fw.running ? 'Running' : (fw.cached >= 0 ? 'Cached · Instant' : 'SD Slot');

    const head = document.createElement('div');
    head.className = 'sd-card-head';
    head.innerHTML = `<div><div class="sd-card-name">${fw.name}</div><div class="sd-card-file">${fw.file} &middot; ${kb} KB</div></div><span class="sd-pill ${pillCls}">${pillTxt}</span>`;
    card.appendChild(head);

    const foot = document.createElement('div');
    foot.className = 'sd-card-foot';
    const ver = document.createElement('span');
    ver.className = 'muted';
    ver.style.fontSize = '0.7rem';
    ver.textContent = fw.ver || '';
    foot.appendChild(ver);

    const btns = document.createElement('div');
    btns.className = 'sd-card-btns';
    if (!fw.running) {
      const bootBtn = document.createElement('button');
      bootBtn.className = 'btn-primary';
      bootBtn.style.cssText = 'padding:0.3rem 0.65rem;font-size:0.76rem';
      bootBtn.textContent = fw.cached >= 0 ? 'Instant Boot' : 'Load & Boot';
      bootBtn.disabled = !j.has_sd_slot && fw.cached < 0;
      bootBtn.onclick = async () => {
        bootBtn.disabled = true;
        bootBtn.textContent = fw.cached >= 0 ? 'Booting...' : 'Staging...';
        await fetch('/api/sd/boot', {
          method: 'POST', headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ file: fw.file }),
        });
        waitForRebootAndReload(`Loading ${fw.name} from microSD`);
      };
      btns.appendChild(bootBtn);
    }
    const delBtn = document.createElement('button');
    delBtn.className = 'btn-sm btn-danger-sm';
    delBtn.textContent = 'Delete';
    delBtn.title = `Delete ${fw.file} from microSD`;
    delBtn.onclick = async () => {
      if (!window.confirm(`Delete ${fw.file} from /sdcard/firmwares/?`)) return;
      delBtn.disabled = true;
      delBtn.textContent = '...';
      sdStatus.textContent = `Deleting ${fw.file} from microSD...`;
      try {
        const dr = await fetch('/api/sd/delete', {
          method: 'POST', headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ file: fw.file }),
        });
        if (dr.ok) {
          sdStatus.textContent = `Deleted ${fw.file}.`;
          await refreshSdFirmwares();
        } else {
          sdStatus.textContent = `Delete failed: ${await dr.text()}`;
          delBtn.disabled = false;
          delBtn.textContent = 'Delete';
        }
      } catch (e) {
        sdStatus.textContent = `Delete error: ${e}`;
        delBtn.disabled = false;
        delBtn.textContent = 'Delete';
      }
    };
    btns.appendChild(delBtn);
    foot.appendChild(btns);
    card.appendChild(foot);
    sdFwList.appendChild(card);
  }
}

async function refreshSdFirmwares() {
  sdFwList.innerHTML = '<div class="card muted" style="padding:1rem">Scanning /sdcard/firmwares...</div>';
  try {
    const r = await fetch('/api/sd/firmwares', { cache: 'no-store' });
    sdLastData = await r.json();
    renderSdFirmwares();
  } catch {
    sdFwList.innerHTML = '<div class="card muted" style="padding:1rem">Could not scan microSD firmwares.</div>';
  }
}

document.getElementById('slots-btn')!.onclick = () => { slotsDialog.showModal(); refreshSlots(); };
document.getElementById('open-sd-page')!.onclick = () => showSdPage();
document.getElementById('sd-back-btn')!.onclick = () => hideSdPage();
document.getElementById('sd-open-flash')!.onclick = () => { slotsDialog.showModal(); refreshSlots(); };
document.getElementById('sd-refresh')!.onclick = () => refreshSdFirmwares();
sdViewGridBtn.onclick = () => setSdViewMode('grid');
sdViewListBtn.onclick = () => setSdViewMode('list');
sdSearch.oninput = () => { sdPageIdx = 0; renderSdFirmwares(); };
sdPrevPageBtn.onclick = () => { if (sdPageIdx > 0) { sdPageIdx--; renderSdFirmwares(); } };
sdNextPageBtn.onclick = () => { sdPageIdx++; renderSdFirmwares(); };
document.getElementById('sd-upload-btn')!.onclick = async () => {
  const fileInp = document.getElementById('sd-upload-file') as HTMLInputElement;
  const btn = document.getElementById('sd-upload-btn') as HTMLButtonElement;
  const file = fileInp.files?.[0];
  if (!file) { sdStatus.textContent = 'Select a .bin file to upload to microSD.'; return; }
  const safeName = file.name.replace(/[^a-zA-Z0-9._-]/g, '_');
  btn.disabled = true;
  btn.textContent = 'Uploading...';
  sdStatus.textContent = `Uploading ${safeName} (${(file.size / 1024).toFixed(0)} KB) to /sdcard/firmwares/...`;
  try {
    const res = await fetch(`/api/sd/upload?file=${encodeURIComponent(safeName)}`, {
      method: 'POST', body: file,
    });
    if (res.ok) {
      sdStatus.textContent = `Saved ${safeName} to /sdcard/firmwares/!`;
      fileInp.value = '';
      await refreshSdFirmwares();
    } else {
      sdStatus.textContent = `SD upload failed: ${await res.text()}`;
    }
  } catch (e) {
    sdStatus.textContent = `SD upload error: ${e}`;
  } finally {
    btn.disabled = false;
    btn.textContent = 'Upload to SD';
  }
};
document.getElementById('slots-close')!.onclick = () => slotsDialog.close();
document.getElementById('reboot-btn')!.onclick = async () => {
  const btn = document.getElementById('reboot-btn') as HTMLButtonElement;
  btn.disabled = true;
  btn.textContent = 'Rebooting...';
  try {
    await fetch('/api/reboot', { method: 'POST' });
    waitForRebootAndReload('Software resetting P4');
  } catch {
    setTimeout(() => window.location.reload(), 4000);
  }
};
document.getElementById('ota-upload')!.onclick = async () => {
  const fileInp = document.getElementById('ota-file') as HTMLInputElement;
  const slotSel = document.getElementById('ota-slot') as HTMLSelectElement;
  const file = fileInp.files?.[0];
  if (!file) { otaStatus.textContent = 'Select a .bin file first.'; return; }
  otaStatus.textContent = `Flashing ${file.name} (${(file.size / 1024).toFixed(0)} KB) to ota_${slotSel.value}...`;
  try {
    const res = await fetch(`/api/ota/p4?slot=${slotSel.value}&boot=1`, {
      method: 'POST', body: file,
    });
    if (res.ok) {
      waitForRebootAndReload(`Flashed ${file.name}`);
    } else {
      otaStatus.textContent = `Flash failed: ${await res.text()}`;
    }
  } catch (e) {
    otaStatus.textContent = `Error: ${e}`;
  }
};
