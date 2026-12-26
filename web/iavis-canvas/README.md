# @iavis/canvas

Browser glue for IAVis canvases compiled to WASM with Emscripten. It's a framework-free ES module with no dependencies; the types are in `index.d.ts`.

| Export | What it does |
| --- | --- |
| `loadWasmModule(key, factory, options)` | Loads a `MODULARIZE` module once per key and shares it, so React StrictMode double mounts and HMR reuse one instance. A failed load is forgotten so the next call retries. |
| `waitForStatus(getStatus, opts)` | Resolves when `getStatus()` returns 1 and rejects on a negative status or a timeout. For example, set the status in the callback of `Canvas2D::create_async()`. |
| `watchCanvasSize(canvas, onResize, opts)` | Keeps the framebuffer at CSS size × DPR (capped at 2 by default) and reports every change. |
| `attachCanvasInput(canvas, handlers, opts)` | Forwards pointer down/move/up/cancel, wheel zoom and double-click in canvas-local CSS pixels, with modifier keys and pointer capture. |
| `startFrameLoop(onFrame, opts)` | A `requestAnimationFrame` loop with smoothed FPS and frame cost. |
| `pinOverlay(el, rect, opts)` | Pins a DOM element (an inline editor, for example) over a screen rectangle the engine computed. |
| `defineStruct(fields)` | Reads a C struct of 4-byte fields from the WASM heap by name rather than by hand-counted offsets. |
| `withCString(module, text, fn)` | Passes a temporary UTF-8 C string to a WASM call. |

The WebGPU Canvas2D sample (`examples/webgpu-canvas2d`) uses it straight from a `<script type="module">`. The build copies `index.js` next to the sample as `iavis-canvas.js`.

From a bundled app, depend on it by path:

```json
"dependencies": { "@iavis/canvas": "file:../IAVis/web/iavis-canvas" }
```
