// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

// Browser glue for IAVis canvases compiled to WASM. Framework-free ES module; types in index.d.ts.

const moduleCache = new Map();

/**
 * Loads an Emscripten MODULARIZE module once per key and shares it. A failed load is forgotten,
 * so the next call retries. `factory` is the module's default export, or a URL to import it from.
 */
export function loadWasmModule(key, factory, options = {}) {
  let pending = moduleCache.get(key);
  if (!pending) {
    pending = (async () => {
      const create = typeof factory === 'string' ? (await import(/* @vite-ignore */ factory)).default : factory;
      return create(options);
    })();
    moduleCache.set(key, pending);
    pending.catch(() => moduleCache.delete(key));
  }
  return pending;
}

/**
 * Polls `getStatus()` until it returns 1 (ready); rejects on a negative status (with
 * `getError()`'s message if given) or after `timeoutMs`. For example, set the status in the
 * callback of Canvas2D::create_async().
 */
export function waitForStatus(getStatus, { intervalMs = 16, timeoutMs = 5000, getError, signal } = {}) {
  return new Promise((resolve, reject) => {
    const start = performance.now();
    const poll = () => {
      if (signal?.aborted) return reject(new DOMException('aborted', 'AbortError'));
      const st = getStatus();
      if (st === 1) return resolve();
      if (st < 0) return reject(new Error((getError && getError()) || 'WebGPU initialization failed'));
      if (performance.now() - start > timeoutMs) return reject(new Error('Timed out waiting for the WebGPU device'));
      setTimeout(poll, intervalMs);
    };
    poll();
  });
}

/**
 * Keeps `canvas`'s framebuffer matched to the CSS size of `container` (default: the canvas)
 * times the device pixel ratio, capped at `maxDpr`. Calls onResize(fbW, fbH, cssW, cssH, dpr)
 * once now and on every change. Returns a function that stops watching.
 */
export function watchCanvasSize(canvas, onResize, { container = canvas, maxDpr = 2 } = {}) {
  const apply = (cssW, cssH) => {
    const dpr = Math.min(window.devicePixelRatio || 1, maxDpr);
    const w = Math.max(1, cssW);
    const h = Math.max(1, cssH);
    const fbW = Math.max(1, Math.round(w * dpr));
    const fbH = Math.max(1, Math.round(h * dpr));
    if (canvas.width !== fbW || canvas.height !== fbH) {
      canvas.width = fbW;
      canvas.height = fbH;
    }
    onResize(fbW, fbH, w, h, dpr);
  };
  const rect = container.getBoundingClientRect();
  apply(rect.width, rect.height);
  const obs = new ResizeObserver((entries) => {
    if (entries.length === 0) return;
    const cr = entries[0].contentRect;
    apply(cr.width, cr.height);
  });
  obs.observe(container);
  return () => obs.disconnect();
}

/**
 * Forwards pointer and wheel input on `canvas` in canvas-local CSS pixels. Pointer capture keeps
 * a drag going outside the canvas. Wheel is non-passive (the page doesn't scroll) and reports a
 * zoom factor: exp(-deltaY * wheelSpeed). Every handler is optional, and only the events that have
 * one are listened to (pointer events if any of down / move / up / cancel is given). Returns a
 * detach function.
 */
export function attachCanvasInput(canvas, handlers, { wheelSpeed = 0.0015 } = {}) {
  const local = (e) => {
    const r = canvas.getBoundingClientRect();
    return { x: e.clientX - r.left, y: e.clientY - r.top };
  };
  const mods = (e) => ({ shift: e.shiftKey, ctrl: e.ctrlKey, alt: e.altKey, meta: e.metaKey });
  const on = [];
  const add = (type, fn, opts) => {
    canvas.addEventListener(type, fn, opts);
    on.push([type, fn, opts]);
  };

  const pointer = handlers.down || handlers.move || handlers.up || handlers.cancel;
  if (pointer) {
    add('pointerdown', (e) => {
      canvas.setPointerCapture?.(e.pointerId);
      const p = local(e);
      handlers.down?.(p.x, p.y, e.button, mods(e), e);
    });
    add('pointermove', (e) => {
      const p = local(e);
      handlers.move?.(p.x, p.y, e.movementX, e.movementY, mods(e), e);
    });
    const up = (e) => {
      const p = local(e);
      handlers.up?.(p.x, p.y, e);
    };
    add('pointerup', up);
    add('pointercancel', (e) => (handlers.cancel ? handlers.cancel(e) : up(e)));
  }
  if (handlers.wheel) {
    add(
      'wheel',
      (e) => {
        e.preventDefault();
        const p = local(e);
        handlers.wheel(p.x, p.y, Math.exp(-e.deltaY * wheelSpeed), e);
      },
      { passive: false }
    );
  }
  if (handlers.dblclick) {
    add('dblclick', (e) => {
      const p = local(e);
      handlers.dblclick(p.x, p.y, mods(e), e);
    });
  }
  return () => on.forEach(([type, fn, opts]) => canvas.removeEventListener(type, fn, opts));
}

/**
 * requestAnimationFrame loop. onFrame(nowMs, dtMs) returns nothing; the loop measures how long it
 * took. Every `statsIntervalMs` it calls onStats({ fps, frameMs }) with a smoothed frame rate and
 * a smoothed onFrame cost. Returns a stop function.
 */
export function startFrameLoop(onFrame, { onStats, statsIntervalMs = 85, fpsWindowMs = 250 } = {}) {
  let raf = 0;
  let stopped = false;
  let last = performance.now();
  let accum = 0;
  let frames = 0;
  let fps = 60;
  let frameMs = 16.6;
  let lastStats = 0;
  const tick = (now) => {
    if (stopped) return;
    const dt = Math.max(0.001, now - last);
    last = now;
    const t0 = performance.now();
    onFrame(now, dt);
    frameMs = frameMs * 0.88 + (performance.now() - t0) * 0.12;
    accum += dt;
    frames += 1;
    if (accum >= fpsWindowMs) {
      fps = (frames * 1000) / accum;
      accum = 0;
      frames = 0;
    }
    if (onStats && now - lastStats >= statsIntervalMs) {
      lastStats = now;
      onStats({ fps, frameMs });
    }
    raf = requestAnimationFrame(tick);
  };
  raf = requestAnimationFrame(tick);
  return () => {
    stopped = true;
    cancelAnimationFrame(raf);
  };
}

/**
 * Pins a DOM element over a screen rectangle the engine computed ({ x, y, w, h, visible, zoom? }),
 * in CSS pixels relative to the canvas. Hides it when not visible or narrower than `minWidth`.
 * With `fontPx`, scales the font by rect.zoom.
 */
export function pinOverlay(el, rect, { minWidth = 0, fontPx } = {}) {
  if (!rect || !rect.visible || rect.w < minWidth) {
    el.style.display = 'none';
    return false;
  }
  el.style.display = '';
  el.style.transform = `translate3d(${rect.x.toFixed(2)}px, ${rect.y.toFixed(2)}px, 0)`;
  el.style.width = `${rect.w.toFixed(2)}px`;
  el.style.height = `${rect.h.toFixed(2)}px`;
  if (fontPx !== undefined && rect.zoom !== undefined) {
    el.style.fontSize = `${Math.max(8, fontPx * rect.zoom).toFixed(2)}px`;
  }
  return true;
}

const FIELD_SIZE = { u32: 4, i32: 4, f32: 4, bool32: 4 };

/**
 * Describes a C struct of 4-byte fields in declaration order, e.g.
 *   const Rect = defineStruct({ x: 'f32', y: 'f32', nodeId: 'u32', visible: 'bool32' });
 * Rect.read(module, ptr) returns a plain object; Rect.size is the byte size. Pair it with a C++
 * static_assert on the offsets so both sides break together.
 */
export function defineStruct(fields) {
  const entries = Object.entries(fields);
  for (const [name, kind] of entries) {
    if (!(kind in FIELD_SIZE)) throw new Error(`defineStruct: unknown field type '${kind}' for '${name}'`);
  }
  return {
    size: entries.length * 4,
    fields: entries.map(([name]) => name),
    read(module, ptr) {
      const base = ptr >>> 2;
      const out = {};
      entries.forEach(([name, kind], i) => {
        if (kind === 'f32') out[name] = module.HEAPF32[base + i];
        else if (kind === 'i32') out[name] = module.HEAP32[base + i];
        else if (kind === 'bool32') out[name] = module.HEAPU32[base + i] !== 0;
        else out[name] = module.HEAPU32[base + i];
      });
      return out;
    },
  };
}

/**
 * Copies `text` into WASM memory as a NUL-terminated UTF-8 string, calls fn(ptr), frees it and
 * returns fn's result. `alloc` / `free` default to the module's exported _malloc / _free.
 */
export function withCString(module, text, fn, { alloc = module._malloc, free = module._free } = {}) {
  const bytes = module.lengthBytesUTF8(text) + 1;
  const ptr = alloc(bytes);
  try {
    module.stringToUTF8(text, ptr, bytes);
    return fn(ptr);
  } finally {
    free(ptr);
  }
}
