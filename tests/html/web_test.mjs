import assert from 'node:assert/strict';
import { GraphicsRenderer, HookRendererToSurface, InitializeInstance } from '../../web/dist/index.js';

const memory = new ArrayBuffer(4096);
const native = globalThis.Module = {
  HEAPF32: new Float32Array(memory), HEAPF64: new Float64Array(memory), HEAPU8: new Uint8Array(memory),
  _malloc: () => 1024, _free: () => {}, _web_create: () => 1, _web_destroy: () => {},
  _web_startup: () => {}, _web_render: () => { native.HEAPF32.set([1, 1, 1, 1], 4); native.frameSize = 4; },
  _web_frame_data: () => 16, _web_frame_size: () => native.frameSize, frameSize: 4,
  _web_draw_line: (_, x1, y1, x2, y2, r, g, b, a, width) => { native.HEAPF32.set([x1, y1, x2, y2, r, g, b, a, width], 4 + native.frameSize); native.frameSize += 9; },
  _web_font_parse: () => 2, _web_font_destroy: () => {}, _web_draw_text: () => { native.textDraws++; native._web_draw_line(1, 10, 11, 12, 13, 0, 0, 0, 1, 1); }, textDraws: 0,
  _web_new_document: () => {}, _web_open_document: (_, p, count) => { native.opened = Array.from(native.HEAPF64.subarray(p / 8, p / 8 + count * 4)); },
  _web_close_document: () => {}, _web_line_count: () => 0
};
const calls = [];
const context = new Proxy({}, { get: (_, key) => (...args) => calls.push([key, ...args]), set: () => true });
const renderer = new GraphicsRenderer(800, 600);
HookRendererToSurface(renderer, context, '2d');
const previousBackend = renderer.backend;
assert.throws(() => HookRendererToSurface(renderer, {createShader: () => null}, 'gl2'), /shader/);
assert.equal(renderer.backend, previousBackend);
const events = [];
renderer.on('initialized', () => events.push('initialized'));
renderer.on('beforeRender', () => events.push('before'));
renderer.on('afterRender', () => events.push('after'));
InitializeInstance(renderer);
assert.deepEqual(events, ['initialized', 'before', 'after']);
renderer.openDocument([{x1: 1, y1: 2, x2: 3, y2: 4}]);
assert.deepEqual(native.opened, [1, 2, 3, 4]);
const font = renderer.createFont('font source');
const remove = renderer.addOverlay(draw => { draw.line({x1: 1, y1: 2, x2: 3, y2: 4, color: [0, 0, 0, 1], width: 1}); draw.text(font, 'Hi', 0, 10, 1, [0, 0, 0, 1], 1); draw.line({x1: 20, y1: 21, x2: 22, y2: 23, color: [0, 0, 0, 1], width: 1}); });
renderer.render();
assert.equal(native.textDraws, 1);
assert.deepEqual(calls.filter(call => call[0] === 'lineTo').slice(-3).map(call => call.slice(1)), [[3, 4], [12, 13], [22, 23]]);
remove(); font.dispose(); renderer.dispose();
assert.throws(() => HookRendererToSurface(renderer, context, '2d'), /disposed/);
console.log('Web initialization, events, document and overlay tests passed');
