// IAVis: IA Real-Time Visualization Library — @iavis/canvas type definitions.

/** The parts of an Emscripten module these helpers touch. */
export interface WasmHeapModule {
  HEAPU32: Uint32Array;
  HEAP32?: Int32Array;
  HEAPF32: Float32Array;
  lengthBytesUTF8?(text: string): number;
  stringToUTF8?(text: string, ptr: number, maxBytes: number): void;
  _malloc?(bytes: number): number;
  _free?(ptr: number): void;
}

export type ModuleFactory<M> = (options?: Record<string, unknown>) => Promise<M>;

export function loadWasmModule<M>(
  key: string,
  factory: ModuleFactory<M> | string,
  options?: Record<string, unknown>
): Promise<M>;

export function waitForStatus(
  getStatus: () => number,
  options?: { intervalMs?: number; timeoutMs?: number; getError?: () => string; signal?: AbortSignal }
): Promise<void>;

export function watchCanvasSize(
  canvas: HTMLCanvasElement,
  onResize: (fbWidth: number, fbHeight: number, cssWidth: number, cssHeight: number, dpr: number) => void,
  options?: { container?: Element; maxDpr?: number }
): () => void;

export interface Modifiers {
  shift: boolean;
  ctrl: boolean;
  alt: boolean;
  meta: boolean;
}

export interface CanvasInputHandlers {
  down?(x: number, y: number, button: number, mods: Modifiers, event: PointerEvent): void;
  move?(x: number, y: number, dx: number, dy: number, mods: Modifiers, event: PointerEvent): void;
  up?(x: number, y: number, event: PointerEvent): void;
  /** Defaults to `up` when omitted. */
  cancel?(event: PointerEvent): void;
  wheel?(x: number, y: number, zoomFactor: number, event: WheelEvent): void;
  dblclick?(x: number, y: number, mods: Modifiers, event: MouseEvent): void;
}

export function attachCanvasInput(
  canvas: HTMLCanvasElement,
  handlers: CanvasInputHandlers,
  options?: { wheelSpeed?: number }
): () => void;

export interface FrameStats {
  fps: number;
  frameMs: number;
}

export function startFrameLoop(
  onFrame: (nowMs: number, dtMs: number) => void,
  options?: { onStats?: (stats: FrameStats) => void; statsIntervalMs?: number; fpsWindowMs?: number }
): () => void;

export interface OverlayRect {
  x: number;
  y: number;
  w: number;
  h: number;
  visible: boolean;
  zoom?: number;
}

export function pinOverlay(el: HTMLElement, rect: OverlayRect | null | undefined, options?: { minWidth?: number; fontPx?: number }): boolean;

export type FieldKind = 'u32' | 'i32' | 'f32' | 'bool32';

type FieldValue<K extends FieldKind> = K extends 'bool32' ? boolean : number;

export interface StructDef<F extends Record<string, FieldKind>> {
  size: number;
  fields: (keyof F)[];
  read(module: WasmHeapModule, ptr: number): { [K in keyof F]: FieldValue<F[K]> };
}

export function defineStruct<F extends Record<string, FieldKind>>(fields: F): StructDef<F>;

export function withCString<T>(
  module: WasmHeapModule,
  text: string,
  fn: (ptr: number) => T,
  options?: { alloc?: (bytes: number) => number; free?: (ptr: number) => void }
): T;
