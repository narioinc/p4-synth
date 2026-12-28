(async function () {
  const canvas = document.getElementById('screen');
  const ctx = canvas.getContext('2d', { alpha: false });
  const btnAudio = document.getElementById('btnAudio');
  const midiSelect = document.getElementById('midiSelect');
  const statusBadge = document.getElementById('statusBadge');

  const Mod = await createP4SynthModule({
    print: (t) => console.log('[P4]', t),
    printErr: (t) => console.warn('[P4]', t),
  });

  const renderAudio = Mod.cwrap('p4_wasm_render_audio', null, ['number', 'number', 'number']);
  const getFbW      = Mod.cwrap('p4_wasm_get_fb_width', 'number', []);
  const getFbH      = Mod.cwrap('p4_wasm_get_fb_height', 'number', []);
  const getFbRgba   = Mod.cwrap('p4_wasm_get_fb_rgba', 'number', []);
  const sendTouch   = Mod.cwrap('p4_wasm_touch_event', null, ['number', 'number', 'number']);
  const sendMidiRx  = Mod.cwrap('p4_wasm_midi_rx', null, ['number', 'number', 'number']);
  const setMidiDev  = Mod.cwrap('p4_wasm_midi_set_device', null, ['number', 'number', 'number', 'string']);

  statusBadge.textContent = 'WASM Ready — Click Start Audio';

  // ---- 1. Canvas 60 FPS Framebuffer Blit ----
  let imgData = null;
  function paintFrame() {
    const w = getFbW();
    const h = getFbH();
    const ptr = getFbRgba();
    if (w > 0 && h > 0 && ptr) {
      if (canvas.width !== w || canvas.height !== h) {
        canvas.width = w;
        canvas.height = h;
        imgData = null;
      }
      if (!imgData) imgData = ctx.createImageData(w, h);
      const bytes = w * h * 4;
      imgData.data.set(Mod.HEAPU8.subarray(ptr, ptr + bytes));
      ctx.putImageData(imgData, 0, 0);
    }
    requestAnimationFrame(paintFrame);
  }
  requestAnimationFrame(paintFrame);

  // ---- 2. Pointer / Touch Input -> p4_touch ----
  let pointerDown = false;
  function mapCoords(e) {
    const r = canvas.getBoundingClientRect();
    const x = Math.round(((e.clientX - r.left) / r.width) * canvas.width);
    const y = Math.round(((e.clientY - r.top) / r.height) * canvas.height);
    return [Math.max(0, Math.min(canvas.width - 1, x)), Math.max(0, Math.min(canvas.height - 1, y))];
  }
  canvas.addEventListener('pointerdown', (e) => {
    canvas.setPointerCapture(e.pointerId);
    pointerDown = true;
    const [x, y] = mapCoords(e);
    sendTouch(0, x, y); // P4_TOUCH_DOWN
  });
  canvas.addEventListener('pointermove', (e) => {
    if (!pointerDown) return;
    const [x, y] = mapCoords(e);
    sendTouch(1, x, y); // P4_TOUCH_MOVE
  });
  canvas.addEventListener('pointerup', (e) => {
    if (!pointerDown) return;
    pointerDown = false;
    const [x, y] = mapCoords(e);
    sendTouch(2, x, y); // P4_TOUCH_UP
  });
  canvas.addEventListener('pointercancel', () => { pointerDown = false; sendTouch(5, 0, 0); });

  // ---- 3. Web Audio 48 kHz Stereo Output (auto-unlocks on first click/tap/key anywhere) ----
  let audioCtx = null;
  let audioMuted = false;
  const BLOCK = 512;
  const ptrL = Mod._malloc(BLOCK * 4);
  const ptrR = Mod._malloc(BLOCK * 4);

  async function ensureAudioStarted() {
    if (!audioCtx) {
      audioCtx = new (window.AudioContext || window.webkitAudioContext)({ sampleRate: 48000 });
      const node = audioCtx.createScriptProcessor(BLOCK, 0, 2);
      node.onaudioprocess = (ev) => {
        const outL = ev.outputBuffer.getChannelData(0);
        const outR = ev.outputBuffer.getChannelData(1);
        if (audioMuted || audioCtx.state !== 'running') { outL.fill(0); outR.fill(0); return; }
        renderAudio(ptrL, ptrR, BLOCK);
        outL.set(Mod.HEAPF32.subarray(ptrL >> 2, (ptrL >> 2) + BLOCK));
        outR.set(Mod.HEAPF32.subarray(ptrR >> 2, (ptrR >> 2) + BLOCK));
      };
      node.connect(audioCtx.destination);
    }
    if (audioCtx.state === 'suspended') {
      try { await audioCtx.resume(); } catch {}
    }
    if (audioCtx.state === 'running' && !audioMuted) {
      btnAudio.textContent = 'Mute Audio';
      btnAudio.className = 'active';
      statusBadge.textContent = `Audio Running @ ${audioCtx.sampleRate} Hz`;
    } else if (!audioMuted) {
      statusBadge.textContent = 'Click anywhere or press any key to enable audio';
    }
  }

  // Try starting immediately (works if browser allows autoplay); otherwise unlock on first gesture anywhere
  ensureAudioStarted();
  const unlockOnce = () => {
    if (!audioMuted) ensureAudioStarted();
    if (audioCtx && audioCtx.state === 'running') {
      window.removeEventListener('pointerdown', unlockOnce, true);
      window.removeEventListener('keydown', unlockOnce, true);
    }
  };
  window.addEventListener('pointerdown', unlockOnce, true);
  window.addEventListener('keydown', unlockOnce, true);

  btnAudio.addEventListener('click', async () => {
    if (!audioCtx || audioCtx.state !== 'running') {
      audioMuted = false;
      await ensureAudioStarted();
    } else {
      audioMuted = !audioMuted;
      btnAudio.textContent = audioMuted ? 'Unmute Audio' : 'Mute Audio';
      btnAudio.className = audioMuted ? 'primary' : 'active';
    }
  });

  // ---- 4. Web MIDI API (M-VAVE SMC-PAD, Akai MPK/MPD, Generic USB-MIDI) ----
  let midiAccess = null;
  let activeInput = null;
  function attachMidiInput(input) {
    if (activeInput) activeInput.onmidimessage = null;
    activeInput = input;
    if (!input) {
      setMidiDev(0, 0, 0, '');
      return;
    }
    const name = input.name || 'Web MIDI';
    let vid = 0, pid = 0;
    if (/SMC-PAD|SINCO/i.test(name)) { vid = 0x4353; pid = 0x4B4D; }
    else if (/MPK mini/i.test(name)) { vid = 0x09E8; pid = 0x005D; }
    setMidiDev(1, vid, pid, name);
    input.onmidimessage = (msg) => {
      const [st, d1 = 0, d2 = 0] = msg.data;
      sendMidiRx(st, d1, d2);
    };
  }

  function refreshMidiList() {
    midiSelect.innerHTML = '';
    const inputs = midiAccess ? Array.from(midiAccess.inputs.values()) : [];
    if (inputs.length === 0) {
      midiSelect.innerHTML = '<option value="">Web MIDI: No device</option>';
      attachMidiInput(null);
      return;
    }
    inputs.forEach((inp, i) => {
      const opt = document.createElement('option');
      opt.value = inp.id;
      opt.textContent = `MIDI: ${inp.name}`;
      midiSelect.appendChild(opt);
      if (i === 0 && !activeInput) attachMidiInput(inp);
    });
  }

  if (navigator.requestMIDIAccess) {
    try {
      midiAccess = await navigator.requestMIDIAccess({ sysex: false });
      refreshMidiList();
      midiAccess.onstatechange = refreshMidiList;
      midiSelect.addEventListener('change', () => {
        attachMidiInput(midiAccess.inputs.get(midiSelect.value) || null);
      });
    } catch {
      midiSelect.innerHTML = '<option value="">Web MIDI: Permission denied</option>';
    }
  } else {
    midiSelect.innerHTML = '<option value="">Web MIDI: Use Chrome/Edge</option>';
  }

  // ---- 5. Computer Keyboard 4x4 Drum Pads (Notes 36..51) ----
  const KEY_TO_NOTE = {
    z: 36, x: 37, c: 38, v: 39,
    a: 40, s: 41, d: 42, f: 43,
    q: 44, w: 45, e: 46, r: 47,
    '1': 48, '2': 49, '3': 50, '4': 51,
  };
  window.addEventListener('keydown', (e) => {
    if (e.repeat) return;
    const note = KEY_TO_NOTE[e.key.toLowerCase()];
    if (note !== undefined) sendMidiRx(0x99, note, 112);
  });
  window.addEventListener('keyup', (e) => {
    const note = KEY_TO_NOTE[e.key.toLowerCase()];
    if (note !== undefined) sendMidiRx(0x89, note, 0);
  });
})();
